#include "app/logic/advice_runner.h"

#include <chrono>
#include <exception>
#include <utility>

#include "core/random.h"

namespace poker::app {

std::shared_ptr<const AdviceData> loadAdviceData(
    const std::function<std::optional<std::string>(const std::string&)>& read) {
    auto data = std::make_shared<AdviceData>();
    const auto load = [&](const std::string& path, auto&& parse) {
        const auto text = read(path);
        if (!text) {
            data->errors.push_back(path + ": file not found");
            return;
        }
        try {
            parse(*text, path);
        } catch (const std::exception& e) {
            data->errors.push_back(e.what());
        }
    };
    // The heads-up approximate table (M11) answers only heads-up spots up to kHeadsUpApproximateMaxBB;
    // the placeholder chart answers everything else (decision of December 2026, from the pilot report).
    std::unique_ptr<StrategyTable> placeholder, headsUp;
    load("strategy/preflop_placeholder.strategy",
         [&](const std::string& t, const std::string& n) { placeholder = parseTextStrategyTable(t, n); });
    load("strategy/hu_preflop_approximate.strategy",
         [&](const std::string& t, const std::string& n) { headsUp = parseTextStrategyTable(t, n); });
    data->strategy = combineHeadsUp(std::move(placeholder), std::move(headsUp), kHeadsUpApproximateMaxBB);
    load("review/review_settings.txt",
         [&](const std::string& t, const std::string& n) { data->review = ReviewSettings::parse(t, n); });
    load("ranges/preflop_order.txt", [&](const std::string& t, const std::string& n) { data->order = PreflopOrder::parse(t, n); });
    load("ranges/preflop_widths_placeholder.txt",
         [&](const std::string& t, const std::string& n) { data->widths = PreflopWidths::parse(t, n); });
    load("opponent/priors_placeholder.txt",
         [&](const std::string& t, const std::string& n) { data->priors = OpponentPriors::parse(t, n); });
    load("ranges/postflop_actions_placeholder.txt",
         [&](const std::string& t, const std::string& n) { data->postflop = PostflopActionModel::parse(t, n); });
    return data;
}

AdviceResult computeAdvice(const AdviceData& data, const AdviceJob& job) {
    AdviceResult result;
    result.generation = job.generation;
    const auto start = std::chrono::steady_clock::now();
    try {
        AdviceInput input;
        input.table = job.table;
        input.events = job.events;
        input.strategy = data.strategy.get();
        input.preflopOrder = data.order ? &*data.order : nullptr;
        input.preflopWidths = data.widths ? &*data.widths : nullptr;
        input.postflopModel = data.postflop ? &*data.postflop : nullptr;
        input.stats = job.stats;
        Rng rng(job.seed);
        result.advice = advise(input, rng);
    } catch (const std::exception& e) {
        result.error = e.what();
    }
    result.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return result;
}

std::uint64_t adviceSeed(std::int64_t handId, std::size_t eventCount) {
    // splitmix64 of the two numbers.
    std::uint64_t z = static_cast<std::uint64_t>(handId) * 0x9E3779B97F4A7C15ULL + eventCount + 0x632BE59BD9B4E019ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

AdviceRunner::AdviceRunner(std::shared_ptr<const AdviceData> data, Callback onResult)
    : data_(std::move(data)), onResult_(std::move(onResult)), thread_([this] { run(); }) {}

AdviceRunner::~AdviceRunner() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    thread_.join();
}

void AdviceRunner::submit(AdviceJob job) {
    {
        std::lock_guard lock(mutex_);
        pending_ = std::move(job);
    }
    wake_.notify_one();
}

std::uint64_t AdviceRunner::computed() const {
    std::lock_guard lock(mutex_);
    return computed_;
}

void AdviceRunner::run() {
    while (true) {
        AdviceJob job;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] { return stop_ || pending_.has_value(); });
            if (stop_) return;
            job = std::move(*pending_);
            pending_.reset();
        }
        AdviceResult result = computeAdvice(*data_, job);
        {
            std::lock_guard lock(mutex_);
            ++computed_;
        }
        onResult_(std::move(result));
    }
}

}  // namespace poker::app
