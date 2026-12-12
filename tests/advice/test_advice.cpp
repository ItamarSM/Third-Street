// M6 advice tests: strategy-table advice (sizes made legal, mixes, random pick, source labels),
// equity advice (fold, call, raise, bet, check, all-in, the random-range call penalty),
// confidence, opponent range estimates, and purity.

#include <catch2/catch_test_macros.hpp>

#include <set>

#include "../state/golden.h"
#include "core/advice/advice.h"
#include "core/ranges/range_estimate.h"
#include "core/state/replay.h"

using namespace poker;
using namespace poker::testing;

namespace {

const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};
const std::string kPlaceholderPath = std::string(POKER_DATA_DIR) + "/strategy/preflop_placeholder.strategy";

const StrategyTable& placeholder() {
    static const auto table = loadStrategyTable(kPlaceholderPath);
    return *table;
}

// A small solver-source table for tests (not real solver data, only labelled solver so the
// solver paths can be tested).
const StrategyTable& testSolverTable() {
    static const auto table = parseTextStrategyTable(
        "format poker-strategy 1\n"
        "name test_solver\n"
        "version 4\n"
        "source solver\n"
        "buckets 0-60 60-150 150+\n"
        "spot 2 BTN 60-150 -\n"
        "* raise:2.5bb:0.5 call:0.5\n"
        "spot 6 UTG 60-150 -\n"
        "AA raise:1bb:1\n"
        "KK raise:100bb:1\n"
        "* fold:1\n",
        "test_solver.strategy");
    return *table;
}

Card c(const char* text) { return card(text); }

struct Hand {
    TableState table;
    std::vector<Event> events;
    AdviceInput input(const StrategyTable* strategy = nullptr) const {
        AdviceInput in;
        in.table = table;
        in.events = events;
        in.strategy = strategy;
        in.equityOptions.samples = 20'000;
        return in;
    }
};

Advice adviseOk(const AdviceInput& in, std::uint64_t seed = 1) {
    Rng rng(seed);
    const auto a = advise(in, rng);
    REQUIRE(a.has_value());
    return *a;
}

bool hasNote(const Advice& a, const std::string& text) {
    for (const auto& n : a.confidenceNotes) {
        if (n.find(text) != std::string::npos) return true;
    }
    return false;
}

// Heads-up, hero in the big blind (seat 2), checked to the river; then the button bets `bet`
// (0 = the river is checked to hero... hero acts first on the river, so with bet == 0 hero is
// first to act).
Hand headsUpRiver(const char* heroCards, const char* board, Chips bet, Chips stacks = 200,
                  Chips preflopRaiseTo = 0) {
    Hand h;
    h.table = makeTable({stacks, stacks}, 0, kOneTwo, 1);
    const auto hero = parseCards(heroCards).value();
    const auto b = parseCards(board).value();
    h.events = {PostBlind{0, 1}, PostBlind{1, 2}, DealHero{hero[0], hero[1]}};
    if (preflopRaiseTo > 0) {
        h.events.push_back(Raise{0, preflopRaiseTo});
        h.events.push_back(Call{1});
    } else {
        h.events.push_back(Call{0});
        h.events.push_back(Check{1});
    }
    h.events.push_back(Board{{b[0], b[1], b[2]}});
    h.events.push_back(Check{1});
    h.events.push_back(Check{0});
    h.events.push_back(Board{{b[3]}});
    h.events.push_back(Check{1});
    h.events.push_back(Check{0});
    h.events.push_back(Board{{b[4]}});
    if (bet > 0) {
        h.events.push_back(Check{1});
        h.events.push_back(Bet{0, bet});
    }
    return h;
}

}  // namespace

TEST_CASE("no advice unless it is hero's turn with known cards and no conflict", "[advice]") {
    const TableState table = makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 3);
    Rng rng(1);
    AdviceInput in;
    in.table = table;
    std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}};
    in.events = events;
    CHECK_FALSE(advise(in, rng).has_value());  // hero's cards unknown
    events.push_back(DealHero{c("Ah"), c("Ad")});
    events.push_back(Raise{3, 5});
    in.events = events;
    CHECK_FALSE(advise(in, rng).has_value());  // seat 5 to act, not hero
    std::vector<Event> conflict{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Ad")}, Raise{4, 5}};
    in.events = conflict;
    CHECK_FALSE(advise(in, rng).has_value());  // out of turn: fix the hand first
}

TEST_CASE("preflop advice from the placeholder chart is labelled placeholder", "[advice][strategy]") {
    Hand h{makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 3),
           {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Ad")}}};
    const Advice aces = adviseOk(h.input(&placeholder()));
    CHECK(aces.action == AdviceAction::Raise);
    CHECK(aces.amount == 5);  // 2.5 big blinds
    CHECK(aces.potFraction == 5.0 / 3.0);
    CHECK(aces.mix == std::vector<MixOption>{{AdviceAction::Raise, 5, 1.0}});
    CHECK(aces.basis == AdviceBasis::StrategyTable);
    CHECK(aces.strategySource == StrategySource::Placeholder);
    CHECK(aces.strategyTable == "preflop_placeholder");
    CHECK(aces.strategyVersion == 1);
    CHECK(aces.placeholder);
    CHECK(aces.confidence == Confidence::Low);
    CHECK(hasNote(aces, "placeholder strategy table"));
    CHECK(aces.reason == "Placeholder chart: raise to 5 (2.5 BB) with AA from UTG (always).");
    CHECK(aces.equity.has_value());
    CHECK(aces.requiredEquity.has_value());  // facing the big blind

    h.events.back() = DealHero{c("7c"), c("2d")};
    const Advice trash = adviseOk(h.input(&placeholder()));
    CHECK(trash.action == AdviceAction::Fold);
    CHECK(trash.reason == "Placeholder chart: fold with 72o from UTG (always).");
}

TEST_CASE("a mixed strategy shows the mix and can pick at random", "[advice][strategy]") {
    // Hero on the button (seat 1) with A5s after a UTG open: the chart raises half the time.
    Hand h{makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 0),
           {PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5}, Fold{4}, Fold{5}, DealHero{c("As"), c("5s")}}};
    const Advice a = adviseOk(h.input(&placeholder()));
    CHECK(a.mix == std::vector<MixOption>{{AdviceAction::Raise, 16, 0.5}, {AdviceAction::Fold, 0, 0.5}});
    CHECK(a.action == AdviceAction::Raise);  // most frequent; ties keep the table's order
    CHECK(a.reason ==
          "Placeholder chart: raise to 16 (8 BB) with A5s from BTN (50% of the time; the most frequent option).");

    AdviceInput in = h.input(&placeholder());
    in.randomPick = true;
    std::set<AdviceAction> picked;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        const Advice r = adviseOk(in, seed);
        picked.insert(r.action);
        CHECK(r == adviseOk(in, seed));  // same seed, same pick
        CHECK(r.mix == a.mix);
    }
    CHECK(picked == std::set<AdviceAction>{AdviceAction::Raise, AdviceAction::Fold});
}

TEST_CASE("strategy sizes are made legal: below the minimum and above the stack", "[advice][strategy]") {
    Hand h{makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 3),
           {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Ad")}}};
    const Advice small = adviseOk(h.input(&testSolverTable()));  // table says raise to 1 BB
    CHECK(small.action == AdviceAction::Raise);
    CHECK(small.amount == 4);  // the minimum raise
    CHECK(small.confidence == Confidence::High);  // solver source; opponents yet to act add no notes
    CHECK_FALSE(small.placeholder);

    h.events.back() = DealHero{c("Kh"), c("Kd")};
    const Advice big = adviseOk(h.input(&testSolverTable()));  // table says raise to 100 BB = 200
    CHECK(big.action == AdviceAction::AllIn);
    CHECK(big.amount == 200);
}

TEST_CASE("a spot missing from the table falls back to equity advice", "[advice]") {
    // Nine players: the placeholder chart has no 9-handed spots.
    Hand h{makeTable(std::vector<Chips>(9, 200), 0, kOneTwo, 3),
           {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Ad")}}};
    const Advice a = adviseOk(h.input(&placeholder()));
    CHECK(a.basis == AdviceBasis::EquityHeuristic);
    CHECK(a.confidence == Confidence::Low);
    CHECK(hasNote(a, "not in the strategy table"));
    CHECK(hasNote(a, "unknown (any two cards)"));
}

TEST_CASE("equity advice facing a bet: fold, call and raise", "[advice][equity-advice]") {
    // Nuts on the river: raise to 3x the bet.
    const Hand nuts = headsUpRiver("Ah Kh", "Qh Jh Th 2c 3d", 10);
    const Advice raise = adviseOk(nuts.input());
    CHECK(raise.action == AdviceAction::Raise);
    CHECK(raise.amount == 30);
    CHECK(raise.equity == 1.0);
    CHECK(raise.equityExact);
    CHECK(raise.reason == "Raise to 30 (15 BB): 100% equity if you raise is at least the 65% raise threshold (heuristic).");
    CHECK(raise.confidence == Confidence::Low);
    CHECK(hasNote(raise, "heuristic bet/raise thresholds"));

    // Seven high against a pot-sized bet: fold.
    const Hand air = headsUpRiver("7c 2d", "Ah Kh Qs 9c 5d", 4);
    const Advice fold = adviseOk(air.input());
    CHECK(fold.action == AdviceAction::Fold);
    CHECK(*fold.requiredEquity == 4.0 / 12.0);
    CHECK(fold.reason.rfind("Fold: ", 0) == 0);

    // With the raise threshold out of reach, a strong hand calls.
    AdviceInput in = nuts.input();
    in.parameters.raiseEquity = 1.01;
    const Advice call = adviseOk(in);
    CHECK(call.action == AdviceAction::Call);
    CHECK(call.amount == 10);
    CHECK(call.potFraction == 10.0 / 14.0);
}

TEST_CASE("the random-range call penalty after the flop", "[advice][equity-advice]") {
    // Pick a hand whose exact river equity against any two cards is between 15% and 50%, then
    // size the bet so pot odds need 5 points less than that: pot odds alone say call, the
    // 10-point penalty says fold. The pot before the bet is 20 (a raise to 10, called).
    const char* board = "Ks 9d 5c 2h 3s";
    const char* heroCards = nullptr;
    double e = 0.0;
    for (const char* candidate : {"Qh Jh", "Jh 7h", "Th 8h"}) {
        const auto cards = *parseCards(candidate);
        Rng unused(0);
        e = computeEquity({cards[0], cards[1]}, std::vector<Range>{Range::random()}, *parseCards(board),
                          CardSet{}, {}, unused)
                .equity[0];
        if (e > 0.15 && e < 0.5) {
            heroCards = candidate;
            break;
        }
    }
    REQUIRE(heroCards != nullptr);
    INFO("hero " << heroCards << ", equity " << e);
    // required = bet / (20 + 2 * bet)  =>  bet = 20r / (1 - 2r)
    const double target = e - 0.05;
    const auto bet = static_cast<Chips>(std::llround(20.0 * target / (1.0 - 2.0 * target)));
    const double required = static_cast<double>(bet) / (20.0 + 2.0 * static_cast<double>(bet));
    REQUIRE(e > required);         // pot odds alone say call
    REQUIRE(e < required + 0.10);  // the penalty says fold

    Hand h = headsUpRiver(heroCards, board, 0, 200, 10);
    h.events.push_back(Check{1});
    h.events.push_back(Bet{0, bet});
    const Advice withPenalty = adviseOk(h.input());
    CHECK(withPenalty.action == AdviceAction::Fold);
    CHECK(withPenalty.reason.find("plus 10% because the opponent's range is unknown and equity against "
                                  "any two cards is overstated") != std::string::npos);
    CHECK(hasNote(withPenalty, "heuristic call penalty"));

    AdviceInput in = h.input();
    in.parameters.randomRangeCallPenalty = 0.0;
    const Advice without = adviseOk(in);
    CHECK(without.action == AdviceAction::Call);
    CHECK(without.reason.find("plus") == std::string::npos);
}

TEST_CASE("the call penalty does not apply preflop", "[advice][equity-advice]") {
    // Nine-handed (no table spot), hero in the big blind facing a min-raise: random ranges,
    // but no penalty before the flop.
    Hand h{makeTable(std::vector<Chips>(9, 200), 0, kOneTwo, 2),
           {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Kd")}, Raise{3, 4}, Fold{4}, Fold{5},
            Fold{6}, Fold{7}, Fold{8}, Fold{0}, Fold{1}}};
    const Advice a = adviseOk(h.input());
    CHECK(a.reason.find("plus") == std::string::npos);
    CHECK_FALSE(hasNote(a, "call penalty"));
}

TEST_CASE("equity advice with no bet: bet, check, and all-in when the stack is short", "[advice][equity-advice]") {
    // Pot of 20 on the river; hero acts first.
    const Advice bet = adviseOk(headsUpRiver("Ah Kh", "Qh Jh Th 2c 3d", 0, 200, 10).input());
    CHECK(bet.action == AdviceAction::Bet);
    CHECK(bet.amount == 10);  // 50% of the pot
    CHECK(bet.potFraction == 0.5);
    CHECK(bet.reason == "Bet 10: 100% equity if you bet is at least the 60% bet threshold (heuristic).");

    const Advice check = adviseOk(headsUpRiver("7c 2d", "Ah Kh Qs 9c 5d", 0, 200, 10).input());
    CHECK(check.action == AdviceAction::Check);
    CHECK(check.amount == 0);

    // 30-chip stacks, 20 each in preflop: 10 behind into a pot of 40 (SPR 0.25): all-in.
    const Advice jam = adviseOk(headsUpRiver("Ah Kh", "Qh Jh Th 2c 3d", 0, 30, 20).input());
    CHECK(jam.action == AdviceAction::AllIn);
    CHECK(jam.amount == 10);
    CHECK(jam.reason.find("stack-to-pot ratio 0.25 is at most 1 (heuristic), so all-in") != std::string::npos);
}

TEST_CASE("confidence: medium heads-up with known ranges, low multiway after the flop", "[advice][confidence]") {
    // The test solver table makes the button's preflop raise give a known (non-random) range.
    // Heads-up: hero (big blind) calls, checks the flop, and faces a bet: a pot-odds decision.
    Hand h;
    h.table = makeTable({200, 200}, 0, kOneTwo, 1);
    h.events = {PostBlind{0, 1}, PostBlind{1, 2}, DealHero{c("7c"), c("2d")}, Raise{0, 5}, Call{1},
                board("Ah Kh Qs"), Check{1}, Bet{0, 6}};
    const Advice headsUp = adviseOk(h.input(&testSolverTable()));
    CHECK(headsUp.basis == AdviceBasis::EquityHeuristic);
    CHECK(headsUp.action == AdviceAction::Fold);
    CHECK(headsUp.confidenceNotes.empty());
    CHECK(headsUp.confidence == Confidence::Medium);
    CHECK_FALSE(headsUp.placeholder);

    // Three-handed after the flop: no solved baseline, so confidence drops.
    Hand m;
    m.table = makeTable({200, 200, 200}, 0, kOneTwo, 2);
    m.events = {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("7c"), c("2d")}, Call{0}, Call{1}, Check{2},
                board("Ah Kh Qs"), Check{1}, Check{2}, Bet{0, 6}, Call{1}};
    const Advice multiway = adviseOk(m.input());
    CHECK(multiway.confidence == Confidence::Low);
    CHECK(hasNote(multiway, "multiway after the flop has no solved baseline"));
}

TEST_CASE("placeholder ranges make equity advice placeholder too", "[advice][confidence]") {
    // Hero (button) calls a UTG open; on the flop the opener's range comes from the placeholder
    // chart, so the advice is labelled placeholder even though no table decided it.
    Hand h{makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 0),
           {PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5}, Fold{4}, Fold{5}, DealHero{c("Jh"), c("Jd")},
            Call{0}, Fold{1}, Fold{2}, board("Ks 7d 2c"), Bet{3, 6}}};
    const Advice a = adviseOk(h.input(&placeholder()));
    CHECK(a.basis == AdviceBasis::EquityHeuristic);
    CHECK(a.placeholder);
    CHECK(a.confidence == Confidence::Low);
    CHECK(hasNote(a, "opponent ranges use placeholder data"));
}

TEST_CASE("opponent ranges from the strategy table, with the random fallback", "[advice][ranges]") {
    const TableState table = makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 0);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5}, Call{4}};
    const auto ranges = estimateOpponentRanges(table, events, 0, RangeModel{&placeholder()});
    REQUIRE(ranges.size() == 5);  // seats 2 to 6 are still in
    const auto find = [&](int seat) {
        for (const auto& r : ranges) if (r.seat == seat) return r;
        FAIL("no range for seat " << seat);
        return ranges.front();
    };
    // UTG opened: the chart's raising hands, weight 1; everything else 0.
    const OpponentRange utg = find(3);
    CHECK(utg.basis == RangeBasis::Table);
    CHECK(utg.tableSource == StrategySource::Placeholder);
    CHECK(utg.placeholder);
    CHECK(utg.steps == std::vector<RangeStep>{{2, "strategy table", "open", utg.steps[0].weightKept, false}});
    CHECK(utg.range.weight(c("Ah"), c("Ad")) == 1.0);
    CHECK(utg.range.weight(c("7c"), c("2d")) == 0.0);
    CHECK(utg.range.comboCount() == 8 * 6 + 4 * 4 + 4 + 2 * 12);  // 77+, ATs+, KQs, AQo+
    // HJ called the open: that spot is not in the chart and there are no widths in this model,
    // so the random fallback.
    CHECK(find(4).basis == RangeBasis::Fallback);
    CHECK(find(4).range == Range::random());
    // The blinds have not acted voluntarily yet.
    CHECK(find(1).basis == RangeBasis::Fallback);
    // Without any model everyone is random.
    for (const auto& r : estimateOpponentRanges(table, events, 0, RangeModel{})) {
        CHECK(r.basis == RangeBasis::Fallback);
        CHECK(r.steps.empty());
    }
    // Weighted: in the test table the heads-up button raises every hand half the time.
    const TableState hu = makeTable({200, 200}, 0, kOneTwo, 1);
    const auto mixed = estimateOpponentRanges(hu, std::vector<Event>{PostBlind{0, 1}, PostBlind{1, 2}, Raise{0, 5}},
                                              1, RangeModel{&testSolverTable()});
    REQUIRE(mixed.size() == 1);
    CHECK(mixed[0].basis == RangeBasis::Table);
    CHECK_FALSE(mixed[0].placeholder);
    CHECK(mixed[0].range.weight(c("7c"), c("2d")) == 0.5);
}

TEST_CASE("advise has no hidden state", "[advice]") {
    const Hand a{makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 3),
                 {PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Qh"), c("Js")}}};
    const Hand b = headsUpRiver("Ah Kh", "Qh Jh Th 2c 3d", 10);
    AdviceInput ina = a.input(&placeholder());
    ina.equityOptions.samples = 5'000;
    const Advice first = adviseOk(ina, 9);
    adviseOk(b.input(), 3);  // other calls in between change nothing
    adviseOk(ina, 77);
    CHECK(adviseOk(ina, 9) == first);
    // The Rng is the only randomness: the same seed gives the same Monte Carlo equity.
    Rng r1(5), r2(5);
    CHECK(advise(ina, r1) == advise(ina, r2));
}
