// M11 heads-up preflop solver pilot: class equities, the game tree, CFR+ convergence, the
// push/fold check against a published chart, and the approximate table it writes.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <fstream>
#include <numeric>
#include <sstream>

#include "../state/golden.h"
#include "class_equity.h"
#include "cfr.h"
#include "core/equity/equity.h"
#include "core/equity/range.h"
#include "core/strategy/hand_class.h"
#include "core/strategy/strategy_table.h"
#include "hu_tree.h"
#include "push_fold.h"
#include "table_writer.h"

using namespace poker;
using namespace poker::preflop;
using poker::testing::card;
using Catch::Matchers::Equals;

namespace {

std::string dataFile(const std::string& path) {
    std::ifstream in(std::string(POKER_DATA_DIR) + "/" + path, std::ios::binary);
    REQUIRE(in);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

int cls(const char* name) {
    const auto& all = allHandClasses();
    return static_cast<int>(std::find(all.begin(), all.end(), name) - all.begin());
}

const Game& game() {
    static const Game g(pairCounts(), parseClassEquity(dataFile("equity/hu_class_equity.txt")));
    return g;
}

double at(const std::vector<double>& m, const char* a, const char* b) {
    return m[static_cast<std::size_t>(cls(a) * kClasses + cls(b))];
}

const TreeConfig& config() {
    static const TreeConfig c = parseTreeConfig(dataFile("strategy/hu_preflop_tree.txt"));
    return c;
}

int child(const Tree& t, int node, TreeAction::Kind kind) {
    const Node& n = t.nodes[static_cast<std::size_t>(node)];
    for (std::size_t a = 0; a < n.actions.size(); ++a) {
        if (n.actions[a].kind == kind) return n.children[a];
    }
    return -1;
}

}  // namespace

TEST_CASE("combo-pair counts include card removal", "[preflop]") {
    const auto w = pairCounts();
    CHECK(std::accumulate(w.begin(), w.end(), 0.0) == kAllPairs);
    CHECK(at(w, "AA", "AA") == 6);    // each AA combo has one disjoint AA combo
    CHECK(at(w, "AA", "KK") == 36);
    CHECK(at(w, "AKs", "AA") == 12);  // 4 combos, each leaving 3 AA combos
    CHECK(at(w, "AKo", "AKs") == 12 * 4 - 12 * 2);  // an offsuit AK blocks 2 of the 4 suited ones
    for (int i = 0; i < kClasses; ++i) {
        for (int j = 0; j < kClasses; ++j) CHECK(w[static_cast<std::size_t>(i * kClasses + j)] == w[static_cast<std::size_t>(j * kClasses + i)]);
    }
}

TEST_CASE("the class equity file is exact and consistent", "[preflop]") {
    const auto& e = game().equity;
    // The one outside figure used: AA against KK is about 82%.
    CHECK(at(e, "AA", "KK") > 0.81);
    CHECK(at(e, "AA", "KK") < 0.83);
    CHECK(at(e, "QQ", "QQ") == 0.5);
    // AKs against AA, recomputed with the app's own exact equity code (a separate implementation):
    // each AKs combo against the 3 AA combos it does not block, every board.
    double sum = 0.0;
    for (const auto& combo : classCombos(cls("AKs"))) {
        Rng rng(1);
        const Range aces = *Range::parse("AA").range;
        EquityOptions o;
        o.method = EquityMethod::Exact;
        const EquityResult r = computeEquity(combo, std::span<const Range>(&aces, 1), {}, CardSet{}, o, rng);
        REQUIRE(r.exact);
        sum += r.equity[0];
    }
    CHECK(std::abs(at(e, "AKs", "AA") - sum / 4.0) < 1e-6);
    // And one matchup against the tool's own exact enumeration.
    CHECK(std::abs(exactMatchupEquity({card("Ah"), card("Kh")}, {card("Qd"), card("Qc")}) -
                   exactMatchupEquity({card("As"), card("Ks")}, {card("Qd"), card("Qc")})) < 1e-12);  // suit symmetry
}

TEST_CASE("the class equity format is checked when loading", "[preflop]") {
    CHECK_THROWS_WITH(parseClassEquity("format poker-class-equity 1\n"), Equals("class equity: expected 169 rows, found 0"));
    CHECK_THROWS_WITH(parseClassEquity("format x 1\n"), Equals("class equity line 1: expected 'format poker-class-equity 1'"));
}

TEST_CASE("the tree follows the size file", "[preflop]") {
    CHECK(config().stacks == std::vector<double>{3, 4, 5, 6, 8, 10, 15, 20, 30, 50, 100, 200});
    const Tree deep = buildTree(config(), 100.0);
    const Node& root = deep.nodes[0];
    REQUIRE(root.actions.size() == 4);  // fold, limp, open 2.5, all-in
    CHECK(root.actions[2].toBB == 2.5);
    const int bbVsOpen = child(deep, 0, TreeAction::Kind::Raise);
    CHECK(deep.nodes[static_cast<std::size_t>(bbVsOpen)].history == "BTN:open:2.5bb");
    const int btnVs3bet = child(deep, bbVsOpen, TreeAction::Kind::Raise);
    CHECK(deep.nodes[static_cast<std::size_t>(btnVs3bet)].history == "BTN:open:2.5bb BB:3bet:7.5bb");
    const int bbVs4bet = child(deep, btnVs3bet, TreeAction::Kind::Raise);
    CHECK(deep.nodes[static_cast<std::size_t>(bbVs4bet)].history == "BTN:open:2.5bb BB:3bet:7.5bb BTN:4bet:16.5bb");
    CHECK(child(deep, bbVs4bet, TreeAction::Kind::Raise) == -1);  // only fold, call, all-in after the 4-bet
    const int bbVsLimp = child(deep, 0, TreeAction::Kind::Call);
    CHECK(deep.nodes[static_cast<std::size_t>(bbVsLimp)].history == "BTN:limp");
    CHECK(deep.nodes[static_cast<std::size_t>(child(deep, bbVsLimp, TreeAction::Kind::Check))].terminal == Terminal::Shortcut);
    CHECK(deep.nodes[static_cast<std::size_t>(child(deep, bbVsOpen, TreeAction::Kind::Call))].terminal == Terminal::Shortcut);

    // At 6 big blinds the 3-bet to 7.5 is more than the stack: only all-in.
    const Tree shallow = buildTree(config(), 6.0);
    const int open6 = child(shallow, 0, TreeAction::Kind::Raise);
    CHECK(child(shallow, open6, TreeAction::Kind::Raise) == -1);
    CHECK(child(shallow, open6, TreeAction::Kind::AllIn) >= 0);
    // At 10 big blinds the 3-bet to 7.5 would leave 2.5 behind (less than a third): all-in instead.
    const Tree ten = buildTree(config(), 10.0);
    CHECK(child(ten, child(ten, 0, TreeAction::Kind::Raise), TreeAction::Kind::Raise) == -1);

    const Tree pf = buildPushFoldTree(10.0);
    CHECK(pf.decisionNodes() == 2);
    CHECK(pf.terminals(Terminal::Shortcut) == 0);
}

TEST_CASE("the tree file is checked", "[preflop]") {
    CHECK_THROWS_WITH(parseTreeConfig("stacks 10 20\nbuckets 0-15\n"), Equals("tree config: give one bucket per stack"));
    CHECK_THROWS_WITH(parseTreeConfig("stacks 10\nbuckets 0+\nreraise 1.5\n"),
                      Equals("tree config: a re-raise multiple below 2 is not a legal min-raise in general"));
    CHECK_THROWS_WITH(parseTreeConfig("stacks 10\nbuckets 0+\nsize 3\n"), Equals("tree config line 3: unknown or malformed setting 'size'"));
}

TEST_CASE("push/fold converges and the value stays zero-sum", "[preflop]") {
    const PushFoldSolve s = solvePushFold(game(), 10.0, 0.05 / 1000.0, 100000);
    CHECK(s.exploitability < 0.05 / 1000.0);
    // Aces always push and call. The small blind's value (its posted blind included) lies between
    // folding everything (-0.5) and the big blind folding everything (+1).
    CHECK(s.push[static_cast<std::size_t>(cls("AA"))] > 0.999);
    CHECK(s.call[static_cast<std::size_t>(cls("AA"))] > 0.999);
    CHECK(s.valueSmallBlind > -0.5);
    CHECK(s.valueSmallBlind < 1.0);
}

TEST_CASE("push/fold agrees with the published Nash chart", "[preflop][slow]") {
    const PushFoldReference ref = parsePushFoldReference(dataFile("reference/hu_push_fold_holdemresources.txt"));
    CHECK_THAT(ref.source, Catch::Matchers::ContainsSubstring("holdemresources.net"));
    CHECK(ref.push[static_cast<std::size_t>(cls("63s"))].size() == 2);  // a hand with a gap
    // The grid of the pilot report: every 0.1 big blinds from 1.1 to 20, solved to 0.005 mbb.
    const PushFoldComparison c = comparePushFold(game(), ref, 1.1, 20.0, 0.1, 0.005 / 1000.0, 100000);
    INFO("push cells " << c.cellAgreementPush << ", call cells " << c.cellAgreementCall);
    // Measured in the pilot (docs/reports/m11_heads_up_pilot.md): every call class matches; 156 of
    // 169 push classes match away from a chart boundary (the plan's bar was 95%, about 161: not
    // met for pushes). These checks guard that result against regressions.
    CHECK(c.cellAgreementPush > 0.998);
    CHECK(c.cellAgreementCall > 0.999);
    CHECK(c.classesMatchingPush >= 156);
    CHECK(c.classesMatchingCall == 169);
    // Every disagreement away from a boundary is a near-indifferent hand.
    for (const Disagreement& d : c.disagreements) {
        INFO(d.handClass << (d.caller ? " call " : " push ") << d.stack << " gap " << d.gain);
        if (!d.nearBoundary) CHECK(std::abs(d.gain) < 0.015);
    }
}

TEST_CASE("CFR+ on the full tree gets close to an equilibrium", "[preflop][slow]") {
    const Tree tree = buildTree(config(), 20.0);
    Solver solver(tree, game());
    solver.iterate(1);
    const double early = solver.exploitability();
    solver.iterate(499);
    const double later = solver.exploitability();
    CHECK(later < early);
    CHECK(later < 0.002);  // 2 mbb per hand
    // The plain shortcut and the tilted probe differ only at shortcut terminals.
    Game tilted = game();
    tilted.realization = 0.9;
    Solver probe(tree, tilted);
    probe.iterate(200);
    CHECK(probe.valueSmallBlind() > solver.valueSmallBlind());  // the button gains from the tilt
}

TEST_CASE("the approximate table loads and maps sizes", "[preflop]") {
    CHECK(roundedThousandths({0.3335, 0.3335, 0.333}) == std::vector<int>{333, 334, 333});
    CHECK(roundedThousandths({0.0004, 0.9996}) == std::vector<int>{0, 1000});
    const Tree tree = buildTree(config(), 100.0);
    Solver solver(tree, game());
    solver.iterate(20);
    const std::string text = writeApproximateTable({{"75-150", &solver, 99.0}}, {"0-75", "75-150", "150+"}, {"test"});
    const auto table = parseTextStrategyTable(text, "hu_preflop_approximate.strategy");
    CHECK(table->info().source == StrategySource::Approximate);
    CHECK(table->info().format == 2);
    // The big blind facing a 3bb open finds the 2.5bb spot.
    const auto r = table->lookup({2, Position::BB, 100.0, "", {card("Ah"), card("Ad")},
                                  {{"BTN", HistoryStep::Kind::Raise, 1, 3.0}}});
    REQUIRE(r.has_value());
    CHECK(r->spot.history == "BTN:open:2.5bb");
    CHECK(r->source == StrategySource::Approximate);
}

TEST_CASE("the shipped approximate table loads", "[preflop]") {
    const auto table = loadStrategyTable(std::string(POKER_DATA_DIR) + "/strategy/hu_preflop_approximate.strategy");
    CHECK(table->info().source == StrategySource::Approximate);
    CHECK(table->info().buckets.size() == config().stacks.size());
    const auto r = table->lookup({2, Position::BTN, 100.0, "-", {card("Ah"), card("Ad")}, {}});
    REQUIRE(r.has_value());
    CHECK(r->spot.bucket == "100-200");  // the nearest solved depth at or below 100 bb
}
