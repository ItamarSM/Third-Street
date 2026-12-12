#include "app/logic/advice_runner.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <exception>
#include <utility>

#include "core/random.h"
#include "core/strategy/chart.h"

namespace poker::app {

namespace {

// Your charts (docs/charts.md), in file-name order. A file with any error is refused whole.
std::unique_ptr<ChartSet> loadCharts(const std::filesystem::path& dir, AdviceData& data) {
    auto set = std::make_unique<ChartSet>();
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return set;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".chart") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const auto& path : files) {
        const std::string name = path.filename().string();
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            data.errors.push_back("charts/" + name + ": cannot open the file");
            continue;
        }
        std::ostringstream text;
        text << in.rdbuf();
        const ChartLoad load = parseChart(text.str(), [&](const std::string& file) -> std::optional<std::string> {
            std::ifstream range(dir / file, std::ios::binary);  // a plain name in the charts folder (checked by the parser)
            if (!range) return std::nullopt;
            std::ostringstream content;
            content << range.rdbuf();
            return content.str();
        });
        if (!load.chart) {
            std::string message = "charts/" + name + " was not loaded (" + std::to_string(load.errors.size()) + " errors): ";
            for (std::size_t i = 0; i < load.errors.size() && i < 3; ++i) {
                const ChartError& e = load.errors[i];
                message += (i ? "; " : "") + (e.line > 0 ? "line " + std::to_string(e.line) + ": " : std::string()) + e.message;
            }
            if (load.errors.size() > 3) message += "; run chart_check for the rest";
            data.errors.push_back(message);
            continue;
        }
        if (const auto why = set->add(*load.chart)) {
            data.errors.push_back("charts/" + name + " was not loaded: " + *why);
            continue;
        }
        data.charts.push_back(load.chart->name + " (" + load.chart->source + ")");
    }
    return set;
}

}  // namespace

std::shared_ptr<const AdviceData> loadAdviceData(
    const std::function<std::optional<std::string>(const std::string&)>& read,
    const std::optional<std::filesystem::path>& chartsDir) {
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
    // Your charts answer first, wherever they have the spot (decision of December 2026).
    if (chartsDir) {
        std::unique_ptr<ChartSet> charts = loadCharts(*chartsDir, *data);
        if (!charts->empty()) data->strategy = combineFirst(std::move(charts), std::move(data->strategy));
    }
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
