// Charts you supply, in the app: loading the charts folder (bad files refused with their
// errors), your chart answering first, and the labels the advice shows.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <random>
#include <fstream>
#include <sstream>

#include "app/logic/app_model.h"

using namespace poker;
using namespace poker::app;
using Catch::Matchers::StartsWith;

namespace {

std::optional<std::string> readData(const std::string& path) {
    std::ifstream in(std::string(POKER_DATA_DIR) + "/" + path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

struct ChartsDir {
    std::filesystem::path path;
    ChartsDir() {
        // Unique per process and per folder: the tests run in parallel processes.
        std::random_device random;
        path = std::filesystem::temp_directory_path() /
               ("poker_charts_test_" + std::to_string(random()) + "_" + std::to_string(random()));
        std::filesystem::create_directories(path);
    }
    ~ChartsDir() { std::filesystem::remove_all(path); }
    void write(const std::string& name, const std::string& text) const { std::ofstream(path / name, std::ios::binary) << text; }
};

Advice adviseWith(const AdviceData& data, const TableState& table, std::vector<Event> events) {
    const AdviceResult r = computeAdvice(data, {0, table, std::move(events), 1, {}});
    REQUIRE(r.advice);
    return *r.advice;
}

TableState table(int seats, Chips stack, int hero, int button) {
    TableState t;
    t.config.stakes = {1, 2, 0, 0};
    t.config.seatCount = seats;
    t.config.heroSeat = hero;
    t.button = button;
    for (int i = 0; i < seats; ++i) t.seats[static_cast<std::size_t>(i)] = {"P" + std::to_string(i + 1), stack, SeatStatus::Active, false};
    return t;
}

Card card(const char* c) { return *parseCard(c); }

}  // namespace

TEST_CASE("the charts folder: good charts load, bad ones are refused with their errors", "[charts][app]") {
    ChartsDir dir;
    dir.write("sample.chart", *readData("charts_sample/sample_6max_100.chart"));
    dir.write("bad.chart", "format poker-chart 1\nname bad\nsource Bad\nplayers 6\nstack 100\nsituation UTG open\nraise 2.5 AA:1.5\nfold rest\n");
    dir.write("notes.txt", "not a chart");
    const auto data = loadAdviceData(readData, dir.path);
    CHECK(data->charts == std::vector<std::string>{"sample_6max_100 (Sample chart (invented for tests))"});
    REQUIRE(data->errors.size() == 1);
    CHECK(data->errors[0] == "charts/bad.chart was not loaded (1 errors): line 7: the frequency in 'AA:1.5' must be from 0 to 1");
    // Without a folder (tests, demos), no charts are read.
    CHECK(loadAdviceData(readData)->charts.empty());
}

TEST_CASE("your chart answers first, labelled with your source, Medium confidence", "[charts][app]") {
    ChartsDir dir;
    dir.write("sample.chart", *readData("charts_sample/sample_6max_100.chart"));
    const auto data = loadAdviceData(readData, dir.path);
    // 6-max, 100 bb, hero UTG (seat 4 with the button on seat 1) with A♥ Q♦: the sample raises.
    const TableState t = table(6, 200, 3, 0);
    const Advice a = adviseWith(*data, t, {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("Ah"), card("Qd")}});
    CHECK(a.strategySource == StrategySource::Imported);
    CHECK(a.strategyTable == "sample_6max_100");
    CHECK(a.reason == "Imported chart (Sample chart (invented for tests)): raise to 5 (2.5 BB) with AQo from UTG (always).");
    CHECK(a.confidence == Confidence::Medium);
    CHECK(std::find(a.confidenceNotes.begin(), a.confidenceNotes.end(), "imported chart, not checked by the app") != a.confidenceNotes.end());
    // The equity shown beside it used placeholder ranges: that is still flagged and noted, but it
    // did not decide the action, so the chart's confidence stands.
    CHECK(a.placeholder);
    CHECK(std::find(a.confidenceNotes.begin(), a.confidenceNotes.end(),
                    "opponent ranges use placeholder data (the equity shown; not the action)") != a.confidenceNotes.end());
    // A spot your chart lacks falls back as before: the cutoff's open comes from the placeholder chart.
    const TableState co = table(6, 200, 5, 0);
    const Advice b = adviseWith(*data, co, {PostBlind{1, 1}, PostBlind{2, 2}, Fold{3}, Fold{4}, DealHero{card("Ah"), card("Qd")}});
    CHECK(b.strategySource != StrategySource::Imported);
}

TEST_CASE("your chart wins over the heads-up approximate table", "[charts][app]") {
    ChartsDir dir;
    // A heads-up 8 bb chart that (for the test) folds everything from the button.
    dir.write("hu.chart", "format poker-chart 1\nname hu8\nsource Test HU\nplayers 2\nstack 8\nsituation BTN open\nfold rest\n");
    const auto withChart = loadAdviceData(readData, dir.path);
    const auto without = loadAdviceData(readData);
    const TableState t = table(2, 16, 0, 0);  // 8 bb, hero on the button
    const std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, DealHero{card("Ah"), card("Ad")}};
    const Advice mine = adviseWith(*withChart, t, events);
    CHECK(mine.strategySource == StrategySource::Imported);
    CHECK(mine.action == AdviceAction::Fold);
    CHECK(adviseWith(*without, t, events).strategySource == StrategySource::Approximate);
    // The big blind's spots are not in that chart: the approximate table still answers them.
    const TableState bb = table(2, 16, 1, 0);
    CHECK(adviseWith(*withChart, bb, {PostBlind{0, 1}, PostBlind{1, 2}, AllIn{0}, DealHero{card("Ah"), card("Ad")}}).strategySource ==
          StrategySource::Approximate);
}

TEST_CASE("the app labels advice from your chart", "[charts][app]") {
    ChartsDir dir;
    dir.write("sample.chart", *readData("charts_sample/sample_6max_100.chart"));
    AppModel m{storage::Database::open(":memory:"), loadAdviceData(readData, dir.path), nullptr};
    TableState t = table(6, 200, 3, 0);
    t.seats[3].name = "You";
    REQUIRE_FALSE(m.startTable(t, 1000));
    for (const char ch : std::string("ahqd")) m.press({KeyPress::Kind::Text, ch});
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    const AdviceView v = m.view().advice;
    CHECK(v.placeholderNote == "Imported chart, not checked by the app. The equity shown uses placeholder opponent ranges.");
    CHECK_THAT(v.reason, StartsWith("Imported chart (Sample chart (invented for tests)): raise to 5"));
    CHECK(v.confidence == "Confidence: medium");
}

TEST_CASE("a chart with a Pio-style range file loads from the charts folder", "[charts][app][pio]") {
    ChartsDir dir;
    dir.write("pio.chart", *readData("charts_sample/sample_pio_6max_100.chart"));
    dir.write("sample_pio_open_utg.txt", *readData("charts_sample/sample_pio_open_utg.txt"));
    const auto data = loadAdviceData(readData, dir.path);
    INFO((data->errors.empty() ? "" : data->errors[0]));
    REQUIRE(data->charts.size() == 1);
    const Advice a = adviseWith(*data, table(6, 200, 3, 0), {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("Qh"), card("Qd")}});
    CHECK(a.strategySource == StrategySource::Imported);
    CHECK(a.action == AdviceAction::Raise);
    // Without its range file, the chart is refused.
    ChartsDir alone;
    alone.write("pio.chart", *readData("charts_sample/sample_pio_6max_100.chart"));
    const auto missing = loadAdviceData(readData, alone.path);
    CHECK(missing->charts.empty());
    REQUIRE(missing->errors.size() == 1);
    CHECK_THAT(missing->errors[0], Catch::Matchers::ContainsSubstring("cannot read the range file 'sample_pio_open_utg.txt'"));
}

TEST_CASE("only non-placeholder tables keep their own confidence when placeholder ranges feed the equity", "[charts][app]") {
    const auto base = loadAdviceData(readData);
    // 6-max, 100 bb, hero UTG: players still to act are estimated with the placeholder widths.
    const TableState t = table(6, 200, 3, 0);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("Ah"), card("Qd")}};
    const auto adviceFrom = [&](const std::string& source, const std::string& name) {
        AdviceData d;
        d.order = base->order;
        d.widths = base->widths;
        d.postflop = base->postflop;
        d.priors = base->priors;
        d.strategy = parseTextStrategyTable((source == "placeholder" ? "# PLACEHOLDER: test\n" : "") +
                                                std::string("format poker-strategy 2\nname ") + name + "\nversion 1\nsource " + source +
                                                "\nlabel Test\nbuckets 0+\nspot 6 UTG 0+ -\n* raise:2.5bb:1\n",
                                            name);
        return adviseWith(d, t, events);
    };
    const Advice placeholder = adviceFrom("placeholder", "t_placeholder");
    const Advice imported = adviceFrom("imported", "t_imported");
    const Advice approximate = adviceFrom("approximate", "t_approximate");
    const Advice solver = adviceFrom("solver", "t_solver");
    for (const Advice* a : {&placeholder, &imported, &approximate, &solver}) {
        REQUIRE(a->basis == AdviceBasis::StrategyTable);
        CHECK(a->placeholder);  // the placeholder ranges are flagged in every case
    }
    CHECK(placeholder.confidence == Confidence::Low);
    CHECK(imported.confidence == Confidence::Medium);
    CHECK(approximate.confidence == Confidence::Medium);
    CHECK(solver.confidence == Confidence::High);
}
