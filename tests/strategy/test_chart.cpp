// Preflop charts you supply (accuracy plan, part 1): the poker-chart 1 format, hand shorthand
// and the validator, which reports every error by line and refuses a chart with any.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "core/strategy/chart.h"

using namespace poker;
using Catch::Matchers::ContainsSubstring;

namespace {

std::string sampleText() {
    std::ifstream in(std::string(POKER_DATA_DIR) + "/charts_sample/sample_6max_100.chart", std::ios::binary);
    REQUIRE(in);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

const std::string kHeader = "format poker-chart 1\nname t\nsource Test\nplayers 6\nstack 100\n";  // lines 1-5

std::vector<ChartError> errorsOf(const std::string& text) {
    const ChartLoad load = parseChart(text);
    CHECK_FALSE(load.chart.has_value());  // a chart with errors is refused
    return load.errors;
}

std::size_t count(const RangeParse& r) { return r.classes.size(); }

}  // namespace

TEST_CASE("hand shorthand expands to hand classes", "[chart]") {
    CHECK(count(parseRangeText("22+")) == 13);
    CHECK(count(parseRangeText("77+")) == 8);
    CHECK(count(parseRangeText("A2s+")) == 12);
    CHECK(count(parseRangeText("K9o+")) == 4);  // K9o KTo KJo KQo
    CHECK(count(parseRangeText("KTo-K8o")) == 3);
    CHECK(count(parseRangeText("QQ-99")) == 4);
    CHECK(count(parseRangeText("AK")) == 2);  // both suited and offsuit
    const RangeParse mixed = parseRangeText("AKs:0.5, QQ ,JTs:0.25");
    CHECK(mixed.error.empty());
    CHECK(mixed.classes == std::map<std::string, double>{{"AKs", 0.5}, {"QQ", 1.0}, {"JTs", 0.25}});
    CHECK(parseRangeText("KAs").error == "'KAs' is not a hand like AKs, AKo, AK, 77, 22+, A2s+ or KTo-K8o");
    CHECK(parseRangeText("AKx").error == "'AKx' is not a hand like AKs, AKo, AK, 77, 22+, A2s+ or KTo-K8o");
    CHECK(parseRangeText("AKs:1.5").error == "the frequency in 'AKs:1.5' must be from 0 to 1");
    CHECK(parseRangeText("AKs,,QQ").error == "an empty item between commas");
    CHECK(parseRangeText("AKs,AK").error == "AKs is listed twice");
    CHECK(parseRangeText("KTo-Q8o").error == "both ends of 'KTo-Q8o' must share the first card, like KTo-K8o");
    CHECK(parseRangeText("KTs-K8o").error == "both ends of 'KTs-K8o' must be the same kind of hand");
}

TEST_CASE("the sample chart loads, with spot keys in the strategy table's form", "[chart]") {
    const ChartLoad load = parseChart(sampleText());
    INFO(formatChartErrors("sample", load.errors));
    REQUIRE(load.chart);
    const Chart& c = *load.chart;
    CHECK(c.name == "sample_6max_100");
    CHECK(c.source == "Sample chart (invented for tests)");
    CHECK_FALSE(c.solver);
    CHECK(c.players == 6);
    CHECK(c.stackBB == 100.0);
    REQUIRE(c.situations.size() == 3);
    CHECK(c.situations[0].historyKey == "-");
    CHECK(c.situations[1].historyKey == "UTG:open:2.5bb");
    CHECK(c.situations[1].hero == Position::BB);
    CHECK(c.situations[2].historyKey == "UTG:open:2.5bb BTN:3bet:8bb");
    // A5s raises half the time and folds the rest; 72o only folds.
    const ChartSituation& open = c.situations[0];
    REQUIRE(open.actions.size() == 2);
    CHECK(open.actions[0] == ChartAction{"raise", 2.5});
    CHECK(open.hands.at("A5s") == std::map<std::size_t, double>{{0, 0.5}, {1, 0.5}});
    CHECK(open.hands.at("72o") == std::map<std::size_t, double>{{1, 1.0}});
    CHECK(open.hands.size() == 169);
}

TEST_CASE("the validator reports every error by line and refuses the chart", "[chart]") {
    const auto errors = errorsOf(kHeader +
                                 "situation UTG open\n"          // 6
                                 "raise 2.5 AA,KK,QQ:0.7\n"      // 7
                                 "call QQ:0.5\n"                 // 8: QQ adds up to 1.2
                                 "check AKs\n"                   // 9
                                 "raise 1 AKs\n"                 // 10: not above the 1 bb faced
                                 "fold rest\n"                   // 11
                                 "situation XX open\n"           // 12
                                 "situation UTG+1 open\n"         // 13: no UTG+1 at 6 players
                                 "situation UTG open\n"          // 14: duplicate
                                 "situation BB vs-open BTN 2.5\n"  // 15: fine, but...
                                 "raise 9 AA\n"                  // 16
                                 "call KK-22\n");                // 17: ...the situation leaves classes out
    REQUIRE(errors.size() >= 7);
    const auto has = [&](int line, const std::string& text) {
        for (const ChartError& e : errors) {
            if (e.line == line && e.message.find(text) != std::string::npos) return true;
        }
        return false;
    };
    INFO(formatChartErrors("t.chart", errors));
    CHECK(has(8, "QQ now adds up to 1.2, more than 1"));
    CHECK(has(9, "check is not possible"));
    CHECK(has(10, "a raise to 1 bb must be above the 1 bb faced"));
    CHECK(has(12, "unknown position 'XX'"));
    CHECK(has(13, "UTG+1 does not exist with 6 players"));
    CHECK(has(14, "this situation is already given at line 6"));
    CHECK(has(15, "this situation leaves 156 hand classes without an action"));
    // Errors come out sorted by line, and print as file:line: message.
    for (std::size_t i = 1; i < errors.size(); ++i) CHECK(errors[i - 1].line <= errors[i].line);
    CHECK_THAT(formatChartErrors("t.chart", errors), ContainsSubstring("t.chart:9: check is not possible"));
}

TEST_CASE("situations must make sense at the table", "[chart]") {
    const auto first = [&](const std::string& body) {
        const auto e = errorsOf(kHeader + body);
        for (const ChartError& x : e) {
            if (x.line > 0) return x.message;  // the first error on a line (file-level ones have line 0)
        }
        FAIL("no line error");
        return std::string();
    };
    CHECK(first("situation BB open\nfold rest\n") == "the big blind cannot open: everyone has folded to it");
    CHECK(first("situation UTG vs-open BTN 2.5\nfold rest\n") == "BTN acts after UTG: it cannot have opened before UTG acted");
    CHECK(first("situation BTN vs-3bet UTG 2.5 8\nfold rest\n") == "UTG acts before BTN: it cannot 3-bet BTN's open");
    CHECK(first("situation BB vs-open UTG 0.5\nfold rest\n") == "size '0.5' must be a number of big blinds above 1");
    CHECK(first("situation BB vs-open UTG 100\nfold rest\n") == "size '100' is the whole stack or more: write allin");
    CHECK(first("situation UTG vs-3bet BTN 2.5 2\nfold rest\n") == "size '2' must be a number of big blinds above 2.5");
    CHECK(first("situation BB vs-open UTG allin\nallin AA\nfold rest\n") == "facing an all-in, going all-in is a call; write call");
    CHECK(first("situation BB vs-open UTG allin\nraise 30 AA\nfold rest\n") == "facing an all-in there is no raise; use call or fold");
    CHECK(first("situation UTG vs-open\n") == "'vs-open' takes a position and 1 size");
    CHECK(first("situation UTG limp\n") == "unknown situation 'limp' (open, vs-open, vs-3bet, vs-4bet)");
    CHECK(first("raise 2.5 AA\n") == "an action line must follow a 'situation' line");
    CHECK(first("situation UTG open\nraise 2.5 AA\nraise 2.5 AA\nfold rest\n") == "AA is given twice for this action");
    // A valid vs-4bet, and an all-in open size.
    CHECK(parseChart(kHeader + "situation BTN vs-4bet UTG 2.5 8 20\ncall AA\nfold rest\n").chart->situations[0].historyKey ==
          "UTG:open:2.5bb BTN:3bet:8bb UTG:4bet:20bb");
    CHECK(parseChart(kHeader + "situation BB vs-open SB allin\ncall 22+\nfold rest\n").chart->situations[0].historyKey == "SB:allin");
}

TEST_CASE("the header is checked, and a sample is never solver", "[chart]") {
    const auto errors = errorsOf("format poker-chart 1\nplayers 12\nkind maybe\n");
    const auto has = [&](const std::string& text) {
        for (const ChartError& e : errors) {
            if (e.message.find(text) != std::string::npos) return true;
        }
        return false;
    };
    CHECK(has("players must be 2 to 9"));
    CHECK(has("kind is 'imported' or 'solver'"));
    CHECK(has("the header has no 'name'"));
    CHECK(has("the header has no 'source'"));
    CHECK(has("the header has no 'stack'"));
    const auto noFormat = errorsOf("name x\n");
    CHECK(std::any_of(noFormat.begin(), noFormat.end(), [](const ChartError& e) {
        return e.line == 1 && e.message == "the first line must be 'format poker-chart 1'";
    }));
    CHECK(errorsOf("format poker-chart 1\nname sample_x\nsource S\nkind solver\nplayers 2\nstack 10\n"
                   "situation BTN open\nfold rest\n")
              .front()
              .message == "a chart named 'sample_x' cannot be kind solver");
    // Imported unless the file says solver.
    CHECK_FALSE(parseChart(kHeader + "situation UTG open\nfold rest\n").chart->solver);
    CHECK(parseChart("format poker-chart 1\nname mine\nsource S\nkind solver\nplayers 2\nstack 10\nsituation BTN open\nfold rest\n").chart->solver);
}

// ---------------------------------------------------------------------------------------------
// Lookup and labels.

namespace {

std::array<Card, 2> cards(const char* text) {
    const auto c = parseCards(text);
    REQUIRE(c);
    return {(*c)[0], (*c)[1]};
}

Chart chartFrom(const std::string& text) {
    const ChartLoad load = parseChart(text);
    INFO(formatChartErrors("chart", load.errors));
    REQUIRE(load.chart);
    return *load.chart;
}

std::string headsUp(const std::string& name, double stack, const std::string& body) {
    char s[32];
    std::snprintf(s, sizeof s, "%g", stack);
    return "format poker-chart 1\nname " + name + "\nsource Mine " + s + "\nplayers 2\nstack " + s + "\n" + body;
}

}  // namespace

TEST_CASE("a chart answers as an imported strategy table with your label", "[chart]") {
    const auto table = chartTable(chartFrom(sampleText()));
    CHECK(table->info().source == StrategySource::Imported);
    CHECK(table->info().label == "Sample chart (invented for tests)");
    const auto open = [&](const char* hand) { return table->lookup({6, Position::UTG, 100.0, "-", cards(hand), {}}); };
    const auto aq = open("AhQd");
    REQUIRE(aq);
    CHECK(aq->source == StrategySource::Imported);
    CHECK(aq->label == "Sample chart (invented for tests)");
    CHECK(aq->actions == std::vector<ActionFrequency>{{StrategyAction::Raise, 2.5, 1.0}});
    CHECK(open("As5s")->actions == std::vector<ActionFrequency>{{StrategyAction::Raise, 2.5, 0.5}, {StrategyAction::Fold, std::nullopt, 0.5}});
    CHECK(open("7c2d")->actions == std::vector<ActionFrequency>{{StrategyAction::Fold, std::nullopt, 1.0}});
    // Facing a 3bb open (nearest the chart's 2.5bb), the big blind's line.
    const auto bb = table->lookup({6, Position::BB, 100.0, "", cards("JhJd"), {{"UTG", HistoryStep::Kind::Raise, 1, 3.0}}});
    REQUIRE(bb);
    CHECK(bb->spot.history == "UTG:open:2.5bb");
    CHECK(bb->actions == std::vector<ActionFrequency>{{StrategyAction::Call, std::nullopt, 1.0}});
    // Below the chart's stack it does not answer.
    CHECK_FALSE(table->lookup({6, Position::UTG, 60.0, "-", cards("AhQd"), {}}));
}

TEST_CASE("an imported chart is never solver unless the file says so", "[chart]") {
    CHECK(chartTable(chartFrom(headsUp("a", 10, "situation BTN open\nfold rest\n")))->info().source == StrategySource::Imported);
    CHECK(chartTable(chartFrom("format poker-chart 1\nname b\nsource S\nkind solver\nplayers 2\nstack 10\nsituation BTN open\nfold rest\n"))
              ->info()
              .source == StrategySource::Solver);
    // An imported table always carries a label.
    CHECK_THROWS_WITH(parseTextStrategyTable("format poker-strategy 2\nname x\nversion 1\nsource imported\nbuckets 0+\nspot 2 BTN 0+ -\n* fold:1\n", "t"),
                      "t:6: an imported table needs a 'label' naming its source");
    // Names the app uses for its own tables are reserved.
    CHECK_FALSE(parseChart(headsUp("my_placeholder", 10, "situation BTN open\nfold rest\n")).chart);
}

TEST_CASE("charts: the nearest stack at or below, and no two charts give the same situation", "[chart]") {
    ChartSet set;
    REQUIRE_FALSE(set.add(chartFrom(headsUp("short", 20, "situation BTN open\nallin 22+\nfold rest\n"))));
    REQUIRE_FALSE(set.add(chartFrom(headsUp("deep", 100, "situation BTN open\nraise 2.5 22+\nfold rest\n"))));
    REQUIRE_FALSE(set.add(chartFrom(headsUp("deep_bb", 100, "situation BB vs-open BTN 2.5\ncall 22+\nfold rest\n"))));
    const auto action = [&](double stack, Position p, std::vector<HistoryStep> steps = {}) -> std::string {
        const auto r = set.lookup({2, p, stack, "", cards("7h7d"), std::move(steps)});
        return r ? std::string(toString(r->actions[0].action)) + " " + r->tableName : "none";
    };
    CHECK(action(10, Position::BTN) == "none");  // below the smallest chart
    CHECK(action(20, Position::BTN) == "allin short");
    CHECK(action(60, Position::BTN) == "allin short");
    CHECK(action(100, Position::BTN) == "raise deep");
    CHECK(action(250, Position::BTN) == "raise deep");
    CHECK(action(100, Position::BB, {{"BTN", HistoryStep::Kind::Raise, 1, 2.5}}) == "call deep_bb");  // the second 100 bb chart
    CHECK(set.add(chartFrom(headsUp("deep", 50, "situation BTN open\nfold rest\n"))) ==
          std::optional<std::string>("a chart named 'deep' is already loaded"));
    CHECK(set.add(chartFrom(headsUp("again", 100, "situation BTN open\nfold rest\n"))) ==
          std::optional<std::string>("line 6: this situation is already given by chart 'deep' (same players and stack)"));
    CHECK(set.lookup({6, Position::BTN, 100.0, "-", cards("7h7d"), {}}) == std::nullopt);  // other table sizes: nothing
}

// ---------------------------------------------------------------------------------------------
// Pio/Monker-style range files.

namespace {

std::optional<std::string> sampleFile(const std::string& name) {
    std::ifstream in(std::string(POKER_DATA_DIR) + "/charts_sample/" + name, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

}  // namespace

TEST_CASE("range text: combos are averaged into their class", "[chart][pio]") {
    const RangeParse r = parseRangeText("AhKh:0.5,AsKs,QQ\n# a comment line\nJTs:0.25");
    REQUIRE(r.error.empty());
    CHECK(r.classes.at("AKs") == (0.5 + 1.0) / 4);  // two of four suited combos
    CHECK(r.classes.at("QQ") == 1.0);
    CHECK(r.classes.at("JTs") == 0.25);
    CHECK(parseRangeText("AhKd,KdAh").error == "KdAh is listed twice");
    CHECK(parseRangeText("AKs,AhKh").error == "AKs is given both as a class and as single combos");
    CHECK(parseRangeText("AhAh").error == "'AhAh' is not a hand like AKs, AKo, AK, 77, 22+, A2s+ or KTo-K8o");
}

TEST_CASE("a chart can read its hands from a Pio-style range file", "[chart][pio]") {
    const ChartLoad load = parseChart(*sampleFile("sample_pio_6max_100.chart"), sampleFile);
    INFO(formatChartErrors("pio", load.errors));
    REQUIRE(load.chart);
    const ChartSituation& s = load.chart->situations.at(0);
    CHECK(s.hands.at("AA") == std::map<std::size_t, double>{{0, 1.0}});
    CHECK(s.hands.at("99") == std::map<std::size_t, double>{{0, 0.5}, {1, 0.5}});
    // Three of the twelve AQo combos are listed (1, 1 and 0.5): 2.5 / 12 of the class raises.
    CHECK(std::abs(s.hands.at("AQo").at(0) - 2.5 / 12) < 1e-12);
    CHECK(s.hands.at("72o") == std::map<std::size_t, double>{{1, 1.0}});

    const std::string header = "format poker-chart 1\nname p\nsource P\nplayers 6\nstack 100\nsituation UTG open\n";  // 1-6
    const auto firstError = [&](const std::string& line, const ReadRangeFile& read) {
        const ChartLoad l = parseChart(header + line + "fold rest\n", read);
        REQUIRE_FALSE(l.errors.empty());
        return l.errors.front();
    };
    CHECK(firstError("raise 2.5 from ../secret.txt\n", sampleFile) ==
          ChartError{7, "'from' takes a file name in the chart's folder, like utg_open.txt"});
    CHECK(firstError("raise 2.5 from missing.txt\n", sampleFile) == ChartError{7, "cannot read the range file 'missing.txt'"});
    CHECK(firstError("raise 2.5 from bad.txt\n", [](const std::string&) { return std::optional<std::string>("AKs,ZZ"); }) ==
          ChartError{7, "bad.txt: 'ZZ' is not a hand like AKs, AKo, AK, 77, 22+, A2s+ or KTo-K8o"});
    CHECK(firstError("raise 2.5 from x.txt\n", {}) == ChartError{7, "range files cannot be read here"});
}

TEST_CASE("tiny and repeating frequencies convert to the strategy table", "[chart][pio]") {
    // 1/12 of a class, and 0.00001: both must survive the conversion (no exponents, sums within tolerance).
    const Chart c = chartFrom("format poker-chart 1\nname tiny\nsource T\nplayers 2\nstack 10\nsituation BTN open\n"
                              "raise 2.5 AhQd,QQ:0.00001\nfold rest\n");
    const auto table = chartTable(c);
    const auto aq = table->lookup({2, Position::BTN, 10.0, "-", cards("AsQc"), {}});
    REQUIRE(aq);
    CHECK(std::abs(aq->actions[0].frequency - 1.0 / 12) < 1e-8);
    const auto qq = table->lookup({2, Position::BTN, 10.0, "-", cards("QsQc"), {}});
    REQUIRE(qq);
    CHECK(std::abs(qq->actions[0].frequency - 0.00001) < 1e-8);
}
