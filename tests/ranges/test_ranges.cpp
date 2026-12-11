// M6b range estimation tests: data files and their errors, board groups, preflop and postflop
// narrowing, contradictions, determinism, equity against estimated ranges, and advice labels.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <set>

#include "../equity/reference_equity.h"
#include "../state/golden.h"
#include "core/advice/advice.h"
#include "core/equity/equity.h"
#include "core/ranges/hand_groups.h"
#include "core/ranges/range_data.h"
#include "core/ranges/range_estimate.h"
#include "core/strategy/hand_class.h"

using namespace poker;
using namespace poker::testing;
using Catch::Matchers::Equals;

namespace {

const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};
const std::string kData = POKER_DATA_DIR;

const PreflopOrder& order() {
    static const PreflopOrder o = PreflopOrder::load(kData + "/ranges/preflop_order.txt");
    return o;
}
const PreflopWidths& widths() {
    static const PreflopWidths w = PreflopWidths::load(kData + "/ranges/preflop_widths_placeholder.txt");
    return w;
}
const PostflopActionModel& postflop() {
    static const PostflopActionModel m = PostflopActionModel::load(kData + "/ranges/postflop_actions_placeholder.txt");
    return m;
}
const StrategyTable& placeholderTable() {
    static const auto t = loadStrategyTable(kData + "/strategy/preflop_placeholder.strategy");
    return *t;
}

RangeModel heuristicModel() { return RangeModel{nullptr, &order(), &widths(), &postflop(), nullptr}; }

OpponentRange rangeOf(const std::vector<OpponentRange>& ranges, int seat) {
    for (const auto& r : ranges) {
        if (r.seat == seat) return r;
    }
    FAIL("no range for seat " << seat);
    return ranges.front();
}

double shareOfGroup(const Range& r, const std::vector<Card>& board, HandGroup group) {
    const auto groups = groupCombos(board, postflop());
    double in = 0.0, total = 0.0;
    for (int c = 0; c < kComboCount; ++c) {
        if (!groups[static_cast<std::size_t>(c)]) continue;
        total += r.weight(c);
        if (*groups[static_cast<std::size_t>(c)] == group) in += r.weight(c);
    }
    return in / total;
}

HandGroup groupOf(const char* board, const char* hole) {
    const auto b = *parseCards(board);
    const auto h = *parseCards(hole);
    const auto g = groupCombos(b, postflop())[static_cast<std::size_t>(comboIndex(h[0], h[1]))];
    REQUIRE(g.has_value());
    return *g;
}

}  // namespace

TEST_CASE("range data files load; the placeholder ones say so", "[ranges][data]") {
    for (int players = 2; players <= 9; ++players) {
        INFO(players << " players");
        const auto& list = order().order(players);
        CHECK(list.size() == 169);
        CHECK(list.front() == "AA");  // aces are the best hand against any number of random hands
        CHECK(order().slice(players, "AA") == std::pair{0.0, 6.0 / 1326.0});
        CHECK(order().slice(players, list.back()).second == 1.0);
    }
    CHECK(widths().placeholder());
    CHECK(postflop().placeholder());
    CHECK(widths().softness() == 0.02);
    CHECK(widths().lookup(6, Position::UTG, 0).raise == 0.12);
    // Regression: the UTG line sets only raise, so call must come from the "* * 0 call" default
    // (it used to be 0, which made every limp contradict the model and get undone).
    CHECK(widths().lookup(6, Position::UTG, 0).call == 0.06);
    CHECK(widths().lookup(6, Position::SB, 0).call == 0.20);   // the SB has its own call line
    CHECK(widths().lookup(6, Position::CO, 1).call == 0.10);   // default for facing one raise
    CHECK(widths().lookup(2, Position::BTN, 0).raise == 0.80);  // most specific line wins
    CHECK(widths().lookup(9, Position::UTG, 5).raise == 0.006);  // 5 raises count as 3+
    CHECK(postflop().likelihood(PostflopSituation::FacingSmall, PostflopAction::Fold, HandGroup::StrongMade) ==
          0.05);  // raised to the floor
}

TEST_CASE("range data files with errors are rejected with the line", "[ranges][data]") {
    CHECK_THROWS_WITH(PreflopWidths::parse("format preflop-widths 2\n", "w.txt"),
                      Equals("w.txt:1: the file uses format version 2; this app reads version 1"));
    CHECK_THROWS_WITH(PreflopWidths::parse("format preflop-widths 1\nsoftness 0.02\n* * 0 raise 1.5\n", "w.txt"),
                      Equals("w.txt:3: '1.5' must be a number from 0 to 1"));
    CHECK_THROWS_WITH(PreflopWidths::parse("format preflop-widths 1\nsoftness 0.02\n* XX 0 raise 0.1\n", "w.txt"),
                      Equals("w.txt:3: unknown position 'XX'"));
    CHECK_THROWS_WITH(PreflopWidths::parse("format preflop-widths 1\nsoftness 0.02\n* * 0 raise 0.1\n", "w.txt"),
                      Equals("w.txt: a '* * 0 call' line is needed as the default"));
    CHECK_THROWS_WITH(PostflopActionModel::parse("format postflop-actions 1\nfloor 0.05\n", "p.txt"),
                      Equals("p.txt: the file has no 'small_bet' setting"));
    CHECK_THROWS_WITH(PreflopOrder::parse("format preflop-order 1\n2 1 AA 0.85 0.0001 100\n", "o.txt"),
                      Equals("o.txt: the order for 2 players must list all 169 classes once"));
    CHECK_THROWS_AS(PreflopOrder::load("/nonexistent/order.txt"), RangeDataError);
}

TEST_CASE("board groups", "[ranges][groups]") {
    CHECK(groupOf("Ks 7d 2c", "Kh Kc") == HandGroup::StrongMade);  // top set
    CHECK(groupOf("Ks 7d 2c", "Ah Kd") == HandGroup::StrongMade);  // top pair, top kicker
    CHECK(groupOf("Ks 7d 2d", "6d 5d") == HandGroup::StrongDraw);  // flush draw, 9 outs
    CHECK(groupOf("Ks 7d 6c", "9h 8h") == HandGroup::StrongDraw);  // open-ended straight draw
    CHECK(groupOf("Ts 6d 2c", "9h 8h") == HandGroup::WeakDraw);    // gutshot, 4 outs
    CHECK(groupOf("Ks 9d 8c", "3h 4c") == HandGroup::Air);
    CHECK(groupOf("Ks 9d 8c 2h 7s", "Jh Th") == HandGroup::StrongMade);  // river nut straight
    CHECK(groupOf("Ks 9d 8c 2h 3s", "Qh Jh") == HandGroup::Air);  // two overcards missed; no draws on the river
    const auto groups = groupCombos(*parseCards("Ks 7d 2c"), postflop());
    CHECK_FALSE(groups[static_cast<std::size_t>(comboIndex(card("Ks"), card("Ah")))].has_value());
}

TEST_CASE("preflop narrowing from the widths when the table has no spot", "[ranges][preflop]") {
    // Seats: 0 BTN, 1 SB, 2 BB, 3 UTG, 4 HJ, 5 CO; hero is the button.
    const TableState table = makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 0);
    const Event sb = PostBlind{1, 1};
    const Event bb = PostBlind{2, 2};

    // UTG opens: about the top 12% of hands.
    const auto open = rangeOf(estimateOpponentRanges(table, std::vector<Event>{sb, bb, Raise{3, 5}}, 0, heuristicModel()), 3);
    CHECK(open.basis == RangeBasis::Heuristic);
    CHECK(open.placeholder);
    REQUIRE(open.steps.size() == 1);
    CHECK(open.steps[0].model == "preflop widths");
    CHECK(open.steps[0].action == "open");
    CHECK(open.range.weight(card("Ah"), card("Ad")) == 1.0);
    CHECK(open.range.weight(card("7c"), card("2d")) == 0.0);
    CHECK(std::abs(open.range.totalWeight() / 1326.0 - 0.12) < 0.02);

    // UTG limps: the top of the range is capped (aces would have raised).
    const auto limp = rangeOf(estimateOpponentRanges(table, std::vector<Event>{sb, bb, Call{3}}, 0, heuristicModel()), 3);
    CHECK(limp.steps[0].action == "limp");
    CHECK(limp.range.weight(card("Ah"), card("Ad")) == 0.0);

    // A 3-bet over the open is much narrower than the open.
    const auto threeBet =
        rangeOf(estimateOpponentRanges(table, std::vector<Event>{sb, bb, Raise{3, 5}, Raise{4, 15}}, 0, heuristicModel()), 4);
    CHECK(threeBet.steps[0].action == "3bet");
    CHECK(threeBet.range.totalWeight() < 0.5 * open.range.totalWeight());

    // The big blind checks its option after limps: it would have raised its best hands.
    const auto check = rangeOf(estimateOpponentRanges(table, std::vector<Event>{sb, bb, Call{3}, Fold{4}, Fold{5},
                                                                                Call{0}, Call{1}, Check{2}},
                                                      0, heuristicModel()),
                               2);
    CHECK(check.steps[0].action == "check");
    CHECK(check.range.weight(card("Ah"), card("Ad")) == 0.0);
    CHECK(check.range.weight(card("7c"), card("2d")) == 1.0);
}

TEST_CASE("the strategy table is used when it covers the spot", "[ranges][preflop]") {
    const TableState table = makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 0);
    RangeModel model = heuristicModel();
    model.strategy = &placeholderTable();
    const auto ranges = estimateOpponentRanges(table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5}, Call{4}},
                                               0, model);
    CHECK(rangeOf(ranges, 3).basis == RangeBasis::Table);  // UTG unopened is in the chart
    CHECK(rangeOf(ranges, 3).steps[0].model == "strategy table");
    CHECK(rangeOf(ranges, 4).basis == RangeBasis::Heuristic);  // HJ calling an open is not
    CHECK(rangeOf(ranges, 4).steps[0].model == "preflop widths");
}

TEST_CASE("postflop narrowing shifts weight toward strong hands after a bet and a raise", "[ranges][postflop]") {
    // Heads-up, hero is the button; the big blind (seat 2) checks preflop and then plays the flop.
    // Only the postflop model is used, so the preflop range stays any two cards.
    const TableState table = makeTable({200, 200}, 0, kOneTwo, 0);
    const std::vector<Card> board = *parseCards("Ks 7d 2c");
    const RangeModel model{nullptr, nullptr, nullptr, &postflop(), nullptr};
    std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, Call{0}, Check{1}, Board{board}};
    const Range prior = Range::random();

    std::vector<Event> bet = events;
    bet.push_back(Bet{1, 4});  // a full-pot bet: large
    const auto afterBet = rangeOf(estimateOpponentRanges(table, bet, 0, model), 1);
    CHECK(afterBet.steps.back().action == "bet_large");
    CHECK(shareOfGroup(afterBet.range, board, HandGroup::StrongMade) > shareOfGroup(prior, board, HandGroup::StrongMade));
    // Air bets large more often than weak made hands in the placeholder data (bluffs), so its
    // share can rise; what must fall is air relative to strong hands.
    CHECK(shareOfGroup(afterBet.range, board, HandGroup::Air) / shareOfGroup(afterBet.range, board, HandGroup::StrongMade) <
          shareOfGroup(prior, board, HandGroup::Air) / shareOfGroup(prior, board, HandGroup::StrongMade));
    CHECK(shareOfGroup(afterBet.range, board, HandGroup::Air) > 0.0);  // bluffs never vanish

    std::vector<Event> raised = bet;
    raised.push_back(Raise{0, 12});
    raised.push_back(Raise{1, 36});
    const auto afterRaise = rangeOf(estimateOpponentRanges(table, raised, 0, model), 1);
    CHECK(afterRaise.steps.back().action == "raise");
    CHECK(shareOfGroup(afterRaise.range, board, HandGroup::StrongMade) >
          shareOfGroup(afterBet.range, board, HandGroup::StrongMade));

    std::vector<Event> checked = events;
    checked.push_back(Check{1});
    const auto afterCheck = rangeOf(estimateOpponentRanges(table, checked, 0, model), 1);
    CHECK(shareOfGroup(afterCheck.range, board, HandGroup::StrongMade) < shareOfGroup(prior, board, HandGroup::StrongMade));
    CHECK(afterCheck.basis == RangeBasis::Heuristic);
}

TEST_CASE("a step that would empty a range is undone and logged", "[ranges][contradiction]") {
    // Widths where nobody ever opens: an open contradicts the model.
    const PreflopWidths never = PreflopWidths::parse(
        "format preflop-widths 1\nsoftness 0\n* * 0 raise 0\n* * 0 call 0\n* * 1 raise 0\n* * 1 call 0\n"
        "* * 2 raise 0\n* * 2 call 0\n* * 3 raise 0\n* * 3 call 0\n",
        "never.txt");
    const TableState table = makeTable({200, 200, 200}, 0, kOneTwo, 2);
    const auto r = rangeOf(estimateOpponentRanges(table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Raise{0, 6}},
                                                  2, RangeModel{nullptr, &order(), &never, nullptr, nullptr}),
                           0);
    REQUIRE(r.steps.size() == 1);
    CHECK(r.steps[0].undone);
    CHECK(r.range == Range::random());  // unchanged, never empty
    CHECK(r.basis == RangeBasis::Heuristic);
    CHECK_FALSE(r.placeholder);  // this test file has no placeholder line
}

TEST_CASE("estimates are deterministic and empty stats change nothing", "[ranges]") {
    const TableState table = makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 0);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5}, Call{4}, Fold{5},
                                    DealHero{card("Ah"), card("Kd")}, Call{0}, Fold{1}, Fold{2},
                                    board("Qs 9d 4c"), Check{3}, Bet{4, 10}};
    const auto a = estimateOpponentRanges(table, events, 0, heuristicModel());
    const auto b = estimateOpponentRanges(table, events, 0, heuristicModel());
    const OpponentStats empty;
    RangeModel withStats = heuristicModel();
    withStats.stats = &empty;
    const auto c = estimateOpponentRanges(table, events, 0, withStats);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].range == b[i].range);
        CHECK(a[i].steps == b[i].steps);
        CHECK(a[i].range == c[i].range);
    }
}

TEST_CASE("equity against estimated ranges matches the slow reference", "[ranges][reference]") {
    // River spots heads-up: the reference loops over every opponent combo, so it stays quick.
    const TableState table = makeTable({200, 200}, 0, kOneTwo, 0);
    const char* boards[] = {"Ks 7d 2c 9h 3s", "Ah Kh 8c 8d 2s", "Ts 9s 4d 3c Qh"};
    const char* heroes[] = {"Ac Kd", "Qd Qc", "Js 8s"};
    for (int i = 0; i < 3; ++i) {
        const std::vector<Card> b = *parseCards(boards[i]);
        const std::vector<Card> h = *parseCards(heroes[i]);
        const std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, DealHero{h[0], h[1]}, Raise{0, 5}, Call{1},
                                        Board{{b[0], b[1], b[2]}}, Bet{1, 6}, Call{0}, Board{{b[3]}}, Check{1}, Check{0},
                                        Board{{b[4]}}, Bet{1, 20}};
        const auto ranges = estimateOpponentRanges(table, events, 0, heuristicModel());
        REQUIRE(ranges.size() == 1);
        CHECK(ranges[0].steps.size() == 4);  // preflop call, flop bet, turn check, river bet
        Rng unused(0);
        const EquityResult fast = computeEquity({h[0], h[1]}, std::vector<Range>{ranges[0].range}, b, CardSet{},
                                                {.method = EquityMethod::Exact}, unused);
        const auto ref = referenceEquity({h[0], h[1]}, {ranges[0].range}, b, {});
        CHECK(std::abs(fast.equity[0] - ref.equity[0]) < 1e-9);
    }
}

TEST_CASE("advice: heuristic ranges get no random-range penalty but are labelled", "[ranges][advice]") {
    // The big blind bets the river; with the range models, its range is heuristic, not random.
    const TableState table = makeTable({200, 200}, 0, kOneTwo, 0);
    const std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, DealHero{card("Qh"), card("Jh")}, Call{0},
                                    Check{1}, board("Ks 9d 5c"), Check{1}, Check{0}, board("2h"), Check{1},
                                    Check{0}, board("3s"), Bet{1, 3}};
    AdviceInput in;
    in.table = table;
    in.events = events;
    in.preflopOrder = &order();
    in.preflopWidths = &widths();
    in.postflopModel = &postflop();
    Rng rng(1);
    const auto a = advise(in, rng);
    REQUIRE(a.has_value());
    CHECK(a->reason.find("plus") == std::string::npos);  // no random-range penalty
    CHECK(a->placeholder);
    CHECK(a->confidence == Confidence::Low);
    bool heuristicNote = false;
    for (const auto& n : a->confidenceNotes) heuristicNote = heuristicNote || n == "heuristic range model";
    CHECK(heuristicNote);

    // Without the models, the same spot has a random range and the penalty applies.
    AdviceInput bare = in;
    bare.preflopOrder = nullptr;
    bare.preflopWidths = nullptr;
    bare.postflopModel = nullptr;
    Rng rng2(1);
    const auto b = advise(bare, rng2);
    REQUIRE(b.has_value());
    CHECK(b->requiredEquity.has_value());
    bool randomNote = false;
    for (const auto& n : b->confidenceNotes) randomNote = randomNote || n.find("any two cards") != std::string::npos;
    CHECK(randomNote);
}
