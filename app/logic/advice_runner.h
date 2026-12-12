#pragma once

// Computes advice on one background thread so the window never waits for it.
//
// submit() only stores the job and returns at once. The worker always takes the newest job: a
// job replaced before the worker reached it is skipped, and a result for an old generation is
// thrown away by the caller (AppModel), so a burst of events costs at most one computation
// beyond the latest. advise() is not interrupted mid-way; the slowest spot measured (9 players,
// heuristic ranges) takes about 0.2 s.

#include "app/logic/review_settings.h"
#include <filesystem>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/advice/advice.h"
#include "core/opponent/priors.h"
#include "core/ranges/range_data.h"
#include "core/state/events.h"
#include "core/state/table_state.h"
#include "core/strategy/strategy_table.h"

namespace poker::app {

// The data files advice reads, loaded once and then only read (shared by threads).
// Largest effective stack, in big blinds, at which the heads-up approximate table is used.
constexpr double kHeadsUpApproximateMaxBB = 10.0;

struct AdviceData {
    std::optional<ReviewSettings> review;  // Study review verdict settings (M10a)
    std::unique_ptr<StrategyTable> strategy;
    std::optional<PreflopOrder> order;
    std::optional<PreflopWidths> widths;
    std::optional<PostflopActionModel> postflop;
    std::optional<OpponentPriors> priors;
    std::vector<std::string> errors;  // files that failed to load, with the reason
    std::vector<std::string> charts;  // your charts that loaded: "name (source label)"
};

// Loads the shipped data files through `read`, which returns a file's text by its path under
// data/ (for example "ranges/preflop_order.txt"), or nullopt if it is missing. A file that is
// missing or broken is listed in `errors` and left out; advice then works without it.
// `chartsDir`, when given, is the folder of charts you supplied (docs/charts.md): every *.chart
// file in it is checked and loaded; a file with errors is skipped and its errors are listed in
// `errors`. Your charts answer first, then the heads-up approximate table, then the placeholder.
std::shared_ptr<const AdviceData> loadAdviceData(
    const std::function<std::optional<std::string>(const std::string&)>& read,
    const std::optional<std::filesystem::path>& chartsDir = std::nullopt);

struct AdviceJob {
    std::uint64_t generation = 0;
    TableState table;
    std::vector<Event> events;
    std::uint64_t seed = 0;
    OpponentStats stats;
};

struct AdviceResult {
    std::uint64_t generation = 0;
    std::optional<Advice> advice;
    std::string error;  // set if advise() threw
    double milliseconds = 0.0;
};

// Computes one job on the calling thread, exactly as the runner does.
AdviceResult computeAdvice(const AdviceData& data, const AdviceJob& job);

// Reproducible seed for a spot: the same hand and event count always give the same advice.
std::uint64_t adviceSeed(std::int64_t handId, std::size_t eventCount);

class AdviceRunner {
public:
    using Callback = std::function<void(AdviceResult)>;

    // `onResult` runs on the worker thread.
    AdviceRunner(std::shared_ptr<const AdviceData> data, Callback onResult);
    ~AdviceRunner();
    AdviceRunner(const AdviceRunner&) = delete;
    AdviceRunner& operator=(const AdviceRunner&) = delete;

    void submit(AdviceJob job);
    // Jobs actually computed so far (skipped ones are not counted).
    std::uint64_t computed() const;

private:
    void run();

    std::shared_ptr<const AdviceData> data_;
    Callback onResult_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<AdviceJob> pending_;
    bool stop_ = false;
    std::uint64_t computed_ = 0;
    std::thread thread_;  // last, so it starts after everything else is set up
};

}  // namespace poker::app
