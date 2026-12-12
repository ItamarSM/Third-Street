// The accuracy benchmark (docs/accuracy_plan.md, part 6): the spot file, its generators, the
// checks behind every hand-written reference answer, and the regression baseline.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>

#include "app/logic/benchmark.h"
#include "class_equity.h"
#include "core/cards/card_set.h"
#include "core/equity/hand_evaluator.h"
#include "core/state/replay.h"
#include "core/strategy/hand_class.h"

using namespace poker;
using namespace poker::app;
using Catch::Matchers::ContainsSubstring;

namespace {

std::optional<std::string> readData(const std::string& path) {
    std::ifstream in(std::string(POKER_DATA_DIR) + "/" + path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

std::shared_ptr<const AdviceData> data() {
    static const auto loaded = loadAdviceData(readData);
    return loaded;
}

const BenchmarkSet& v1() {
    static const BenchmarkSet set = parseBenchmark(*readData("benchmark/spots_v1.txt"), "spots_v1.txt", readData);
    return set;
}

const BenchmarkSpot& spot(const std::string& id) {
    const auto& spots = v1().spots;
    const auto it = std::find_if(spots.begin(), spots.end(), [&](const BenchmarkSpot& s) { return s.id == id; });
    REQUIRE(it != spots.end());
    return *it;
}

std::set<ActionGroup> accepted(const BenchmarkSpot& s) {
    std::set<ActionGroup> out;
    for (const auto& [g, f] : s.answer) {
        if (f > 0.0) out.insert(g);
    }
    return out;
}

const std::string kHeader = "format poker-benchmark 1\nsource s test\n";

BenchmarkSet parse(const std::string& text) { return parseBenchmark(text, "t.txt", readData); }

}  // namespace

TEST_CASE("benchmark files are checked when loading", "[accuracy]") {
    const std::string table = "table 2 1 2 1 2 200 200\n";
    const std::string good = "spot a\ncategory c\nsource s\n" + table + "events post 1 1; post 2 2; allin 1; hero Ah Ad\nanswer checkcall\nend\n";
    CHECK(parse(kHeader + good).spots.size() == 1);
    CHECK_THROWS_WITH(parse("spot a\n"), "t.txt:1: expected 'format poker-benchmark 1'");
    CHECK_THROWS_WITH(parse(kHeader + good + good), "t.txt:10: spot 'a' is given twice");
    CHECK_THROWS_WITH(parse(kHeader + "spot a\ncategory c\nsource x\n" + table + "events post 1 1; post 2 2; hero Ah Ad\nanswer fold\nend\n"),
                      "t.txt:9: spot 'a' names an unknown source 'x'");
    CHECK_THROWS_WITH(parse(kHeader + "spot a\ncategory c\nsource s\n" + table + "events post 1 1; post 2 2; allin 1; hero Ah Ad\nanswer shove\nend\n"),
                      ContainsSubstring("answer groups are fold, checkcall and betraise"));
    // Hero must be the one to act, with cards.
    CHECK_THROWS_WITH(parse(kHeader + "spot a\ncategory c\nsource s\n" + table + "events post 1 1; post 2 2; hero Ah Ad\nanswer fold\nend\n"),
                      "t.txt:9: spot 'a': hero is not to act");
    CHECK_THROWS_WITH(parse(kHeader + "spot a\ncategory c\nsource s\n" + table + "events post 1 1; post 2 2; allin 1\nanswer fold\nend\n"),
                      "t.txt:9: spot 'a': hero's cards are not given");
    CHECK_THROWS_WITH(parse(kHeader + "spot a\ncategory c\nsource s\n" + table + "events post 1 1; jump 2\n"),
                      ContainsSubstring("'jump 2': Unknown command"));
    CHECK_THROWS_WITH(parse(kHeader + "spot a\ncategory c\n"), "t.txt:4: spot 'a' has no 'end'");
}

TEST_CASE("the push/fold generators follow the published chart, leaving out close calls", "[accuracy]") {
    // AA always calls and pushes. 72o calls up to 2.6 bb: within 0.5 bb of 3, so no spot at 3 bb;
    // a fold at 5 bb.
    CHECK(accepted(spot("hucall-8bb-AA")) == std::set{ActionGroup::CheckCall});
    CHECK(accepted(spot("hupush-8bb-AA")) == std::set{ActionGroup::BetRaise});
    CHECK(accepted(spot("hucall-5bb-72o")) == std::set{ActionGroup::Fold});
    CHECK(std::none_of(v1().spots.begin(), v1().spots.end(), [](const BenchmarkSpot& s) { return s.id == "hucall-3bb-72o"; }));
    CHECK(accepted(spot("hupush-3bb-72o")) == std::set{ActionGroup::Fold});   // push up to 1.6 bb
    CHECK(accepted(spot("hupush-5bb-K2o")) == std::set{ActionGroup::BetRaise});  // push up to 11.6 bb
    // T3s pushes up to 7.7 bb: within 0.5 bb of 8, so it is not a spot at 8 bb.
    const auto& spots = v1().spots;
    CHECK(std::none_of(spots.begin(), spots.end(), [](const BenchmarkSpot& s) { return s.id == "hupush-8bb-T3s"; }));
    // 63s pushes in two ranges (up to 2.3, and 5.1 to 7.1): fold at 4, push at 6.
    CHECK(accepted(spot("hupush-4bb-63s")) == std::set{ActionGroup::Fold});
    CHECK(accepted(spot("hupush-6bb-63s")) == std::set{ActionGroup::BetRaise});
    // The spot: blinds 1/2, stacks of 2 x S chips, the big blind facing the small blind's all-in.
    const BenchmarkSpot& s = spot("hucall-8bb-AA");
    CHECK(s.table.seats[0].stack == 16);
    CHECK(s.source == "pushfold_hr");
    CHECK(s.group == "8 bb");
    CHECK(v1().spots.size() == 1799);
}

TEST_CASE("every dominance answer holds: unique nuts, or a free check", "[accuracy]") {
    int checked = 0;
    for (const BenchmarkSpot& s : v1().spots) {
        if (s.source != "dominance") continue;
        INFO(s.id);
        const ReplayResult r = replay(s.table, s.events);
        const HandState& st = r.state;
        const int hero = s.table.config.heroSeat;
        const Chips toCall = st.amountToCall(hero);
        const std::set<ActionGroup> answer = accepted(s);
        if (toCall == 0 && answer == std::set{ActionGroup::CheckCall, ActionGroup::BetRaise}) {
            CHECK(st.legalActions().check);  // folding gives up a free hand: weakly dominated by checking
            ++checked;
            continue;
        }
        // Otherwise hero must hold the unique nuts on a complete board: better than every hand
        // any opponent could hold.
        REQUIRE(st.board.size() == 5);
        const CardSet board(st.board);
        const CardSet heroCards{(*st.heroCards)[0], (*st.heroCards)[1]};
        const HandRank mine = evaluate(board | heroCards);
        const std::vector<Card> rest = (CardSet::all() - board - heroCards).toVector();
        for (std::size_t a = 0; a < rest.size(); ++a) {
            for (std::size_t b = a + 1; b < rest.size(); ++b) {
                REQUIRE(evaluate(board | CardSet{rest[a], rest[b]}) < mine);
            }
        }
        CHECK(answer.count(ActionGroup::Fold) == 0);
        if (toCall == 0) {
            // Checked to hero, who is last to act: everyone else still in has acted on this street.
            for (int i = 0; i < st.config.seatCount; ++i) {
                const SeatState& seat = st.seat(i);
                if (i == hero || !seat.dealtIn || seat.folded || seat.allIn) continue;
                CHECK(seat.hasActed);
            }
            CHECK(answer == std::set{ActionGroup::BetRaise});
        }
        ++checked;
    }
    CHECK(checked == 10);
}

TEST_CASE("every equity-bound answer holds", "[accuracy]") {
    const auto equity = preflop::parseClassEquity(*readData("equity/hu_class_equity.txt"));
    const auto& names = allHandClasses();
    int checked = 0;
    for (const BenchmarkSpot& s : v1().spots) {
        if (s.source != "equity_bound") continue;
        INFO(s.id);
        const HandState st = replay(s.table, s.events).state;
        const int hero = s.table.config.heroSeat;
        int opponents = 0;
        for (int i = 0; i < st.config.seatCount; ++i) opponents += i != hero && st.seat(i).dealtIn && !st.seat(i).folded ? 1 : 0;
        REQUIRE(opponents == 1);
        const Chips call = std::min(st.amountToCall(hero), st.seat(hero).stack);
        const double needed = static_cast<double>(call) / static_cast<double>(st.pot() + call);
        const std::string cls = handClass((*st.heroCards)[0], (*st.heroCards)[1]);
        const int i = static_cast<int>(std::find(names.begin(), names.end(), cls) - names.begin());
        // Against its own class hero has exactly half (a mirror matchup, equal for every combo by
        // suit symmetry), which must already be enough; against every other class the exact class
        // average must clear the price by 10 points, more than any single combo can differ.
        CHECK(equity[static_cast<std::size_t>(i * preflop::kClasses + i)] == 0.5);
        CHECK(0.5 > needed);
        double lowest = 1.0;
        for (int j = 0; j < preflop::kClasses; ++j) {
            if (j != i) lowest = std::min(lowest, equity[static_cast<std::size_t>(i * preflop::kClasses + j)]);
        }
        CHECK(lowest >= needed + 0.10);
        CHECK(accepted(s) == std::set{ActionGroup::CheckCall});
        ++checked;
    }
    CHECK(checked == 3);
}

TEST_CASE("benchmark agreement does not fall below the baseline", "[accuracy]") {
    // Measured by tools/accuracy_bench --write-baseline; the quick subset is deterministic (fixed
    // seeds), so any drop is a real change in the advice. Agreement is over comparable spots, so
    // the rate is compared; the category's total (comparable plus not comparable) is fixed.
    struct Line {
        int spots, agreed, excluded;
    };
    const std::string baseline = *readData("benchmark/baseline_v1.txt");
    std::map<std::string, Line> expected;
    std::istringstream in(baseline);
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string kind, category;
        int spots = 0, agreed = 0, top = 0, excluded = 0;
        if (words >> kind >> category >> spots >> agreed >> top >> excluded && kind == "quick" &&
            category.find(":not-comparable") == std::string::npos) {
            expected[category] = {spots, agreed, excluded};
        }
    }
    REQUIRE(expected.size() == 4);
    const BenchmarkResult r = runQuickBenchmark(v1(), *data(), *data()->review);
    int seen = 0;
    for (const CategoryResult& c : r.categories) {
        if (c.notComparable) continue;
        ++seen;
        INFO(c.category << ": " << c.agreed << " of " << c.spots << ", " << c.excluded << " not comparable");
        REQUIRE(expected.count(c.category));
        const Line& e = expected[c.category];
        CHECK(c.spots + c.excluded == e.spots + e.excluded);
        CHECK(static_cast<double>(c.agreed) / c.spots >= static_cast<double>(e.agreed) / e.spots - 1e-12);
    }
    CHECK(seen == 4);
}

TEST_CASE("a limp against the push/fold chart is not comparable, not a disagreement", "[accuracy]") {
    const BenchmarkSpot& s = spot("hupush-5bb-AA");
    CHECK(s.notComparable == std::set{ActionGroup::CheckCall});
    CHECK(spot("hucall-5bb-AA").notComparable.empty());
    // A spot whose reference has no limp, and an app answer that is a limp.
    const std::string text = kHeader +
        "spot a\ncategory c\nsource s\ntable 2 1 2 1 1 200 200\nevents post 1 1; post 2 2; hero 7c 2d\n"
        "answer fold\nnotcomparable checkcall\nend\n";
    const BenchmarkSet set = parse(text);
    const BenchmarkResult r = runBenchmark(set, *data(), *data()->review);
    REQUIRE(r.spots.size() == 1);
    if (r.spots[0].ours == ActionGroup::CheckCall) {
        CHECK_FALSE(r.spots[0].comparable);
        CHECK(r.spotsTotal == 0);
        CHECK(r.excludedTotal == 1);
    } else {
        CHECK(r.spots[0].comparable);
        CHECK(r.spotsTotal == 1);
    }
}

TEST_CASE("an all-in read with the width for any raise says so in the advice", "[accuracy]") {
    // Heads-up, 12 bb: no strategy table answers (the heads-up table is used at 10 bb or less), so
    // the small blind's range comes from the placeholder widths, which have no size or depth.
    const std::string table = "table 2 1 2 1 2 24 24\n";
    const auto adviceFor = [&](const std::string& events) {
        const BenchmarkSet set = parse(kHeader + "spot a\ncategory c\nsource s\n" + table + "events " + events +
                                       "\nanswer fold\nend\n");
        const BenchmarkSpot& s = set.spots.at(0);
        const AdviceResult r = computeAdvice(*data(), {0, s.table, s.events, 1, {}});
        REQUIRE(r.advice);
        return *r.advice;
    };
    const std::string note =
        "an opponent's all-in was read as any raise: its size and the stack depth are not modelled (placeholder widths)";
    const Advice shove = adviceFor("post 1 1; post 2 2; allin 1; hero Kh 7d");
    CHECK(std::find(shove.confidenceNotes.begin(), shove.confidenceNotes.end(), note) != shove.confidenceNotes.end());
    const Advice open = adviceFor("post 1 1; post 2 2; raise 1 5; hero Kh 7d");
    CHECK(std::find(open.confidenceNotes.begin(), open.confidenceNotes.end(), note) == open.confidenceNotes.end());
    // At 10 bb the heads-up table answers the shove, so the widths are not used.
    const auto tenBB = parse(kHeader + "spot a\ncategory c\nsource s\ntable 2 1 2 1 2 20 20\nevents post 1 1; post 2 2; allin 1; hero Kh 7d\nanswer fold\nend\n");
    const AdviceResult ten = computeAdvice(*data(), {0, tenBB.spots[0].table, tenBB.spots[0].events, 1, {}});
    REQUIRE(ten.advice);
    CHECK(std::find(ten.advice->confidenceNotes.begin(), ten.advice->confidenceNotes.end(), note) == ten.advice->confidenceNotes.end());
}
