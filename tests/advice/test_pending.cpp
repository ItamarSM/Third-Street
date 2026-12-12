// M6c: players yet to act. Opponents who still have to answer a bet count by how often they
// continue, not as full opponents holding any two cards.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <numeric>

#include "core/advice/advice.h"
#include "core/equity/equity.h"
#include "core/ranges/range_estimate.h"
#include "core/strategy/strategy_table.h"

using namespace poker;
using Catch::Matchers::ContainsSubstring;

namespace {

Card c(const char* text) { return *parseCard(text); }

const PreflopOrder& order() {
    static const PreflopOrder o = PreflopOrder::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_order.txt");
    return o;
}
const PreflopWidths& widths() {
    static const PreflopWidths w = PreflopWidths::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_widths_placeholder.txt");
    return w;
}
const PostflopActionModel& postflop() {
    static const PostflopActionModel p =
        PostflopActionModel::load(std::string(POKER_DATA_DIR) + "/ranges/postflop_actions_placeholder.txt");
    return p;
}
const StrategyTable& chart() {
    static const auto t = loadStrategyTable(std::string(POKER_DATA_DIR) + "/strategy/preflop_placeholder.strategy");
    return *t;
}

TableState table(int players, Chips stack) {
    TableState t;
    t.config.stakes = {1, 2, 0, 0};
    t.config.seatCount = players;
    t.config.heroSeat = 0;
    t.button = 0;
    for (int i = 0; i < players; ++i) t.seats[static_cast<std::size_t>(i)] = {"p", stack, SeatStatus::Active, false};
    return t;
}

// The M7a screenshot spot: 6 players, hero on the button with A♥ K♦; UTG (seat 4) raises to 6,
// HJ folds, CO (seat 6) calls; both blinds still to act.
const std::vector<Event> kScreenshotSpot{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Kd")},
                                         Raise{3, 6},     Fold{4},         Call{5}};

RangeModel heuristic() { return RangeModel{nullptr, &order(), &widths(), &postflop(), nullptr}; }

AdviceInput input(const TableState& t, const std::vector<Event>& events, const StrategyTable* strategy = nullptr) {
    AdviceInput in;
    in.table = t;
    in.events = events;
    in.strategy = strategy;
    in.preflopOrder = &order();
    in.preflopWidths = &widths();
    in.postflopModel = &postflop();
    return in;
}

double total(const std::array<double, kComboCount>& stay) { return std::accumulate(stay.begin(), stay.end(), 0.0); }

std::array<double, kComboCount> filled(double v) {
    std::array<double, kComboCount> a{};
    a.fill(v);
    return a;
}

bool hasNote(const Advice& a, const std::string& part) {
    for (const auto& n : a.confidenceNotes) {
        if (n.find(part) != std::string::npos) return true;
    }
    return false;
}

}  // namespace

TEST_CASE("equity with players who may fold: the limits match plain equity", "[equity][pending]") {
    const std::array<Card, 2> hero{c("Ah"), c("Ad")};
    const std::vector<Range> kings{*Range::parse("KK").range};
    const std::vector<Card> board;
    Rng rng(7);

    // Everyone stays: the same as a full opponent.
    const std::vector<PendingOpponent> stays{{Range::random(), filled(1.0)}};
    const EquityResult full = computeEquity(hero, std::vector<Range>{kings[0], Range::random()}, board, CardSet{},
                                            {EquityMethod::MonteCarlo, 0, 200'000}, rng);
    const EquityResult withStays = computeEquityWithPending(hero, kings, stays, board, CardSet{}, 200'000, rng);
    CHECK(std::abs(withStays.equity[0] - full.equity[0]) < 4 * std::hypot(full.standardError, withStays.standardError));

    // Everyone folds: aces against kings alone (the folded hand only removes two cards).
    const std::vector<PendingOpponent> folds{{Range::random(), filled(0.0)}};
    const EquityResult alone = computeEquity(hero, kings, board, CardSet{}, {}, rng);  // exact
    const EquityResult withFolds = computeEquityWithPending(hero, kings, folds, board, CardSet{}, 200'000, rng);
    CHECK(std::abs(withFolds.equity[0] - alone.equity[0]) < 4 * withFolds.standardError + 0.002);
    CHECK(withFolds.equity[2] == 0.0);  // the folded player wins nothing

    // Nobody left: hero wins the whole pot.
    const EquityResult uncontested =
        computeEquityWithPending(hero, std::vector<Range>{}, folds, board, CardSet{}, 1000, rng);
    CHECK(uncontested.equity[0] == 1.0);

    // Same seed, same answer; bad chances are refused.
    Rng a(3), b(3);
    CHECK(computeEquityWithPending(hero, kings, stays, board, CardSet{}, 5000, a).equity ==
          computeEquityWithPending(hero, kings, stays, board, CardSet{}, 5000, b).equity);
    const std::vector<PendingOpponent> bad{{Range::random(), filled(1.5)}};
    CHECK_THROWS_AS(computeEquityWithPending(hero, kings, bad, board, CardSet{}, 10, rng), EquityError);
}

TEST_CASE("players yet to act: who they are and how often they continue", "[ranges][pending]") {
    const TableState t = table(6, 250);

    // Before hero acts: the blinds owe chips and have not answered the raise; the caller has.
    std::vector<Event> afterCall = kScreenshotSpot;
    afterCall.push_back(Call{0});
    const auto pending = playersYetToAct(t, afterCall, 0, heuristic());
    REQUIRE(pending.size() == 2);
    CHECK(pending[0].seat == 1);  // small blind
    CHECK(pending[1].seat == 2);  // big blind
    CHECK(pending[0].basis == RangeBasis::Heuristic);
    CHECK(pending[0].placeholder);
    // The big blind continues with its best hands and folds its worst.
    const PendingPlayer& bb = pending[1];
    CHECK(bb.stay[static_cast<std::size_t>(comboIndex(c("As"), c("Ac")))] == 1.0);
    CHECK(bb.stay[static_cast<std::size_t>(comboIndex(c("7c"), c("2d")))] == 0.0);
    // Placeholder widths facing one raise: the big blind defends far wider than the small blind.
    CHECK(total(bb.stay) > 2.0 * total(pending[0].stay));

    // A player who called is a full opponent (narrowed by their call), not a player still to act.
    for (const auto& p : pending) CHECK(p.seat != 5);

    // After hero raises, everyone left faces the raise; the original raiser continues with a
    // narrower share than when facing one raise.
    std::vector<Event> afterRaise = kScreenshotSpot;
    afterRaise.push_back(Raise{0, 18});
    const auto facingRaise = playersYetToAct(t, afterRaise, 0, heuristic());
    REQUIRE(facingRaise.size() == 4);
    CHECK(facingRaise[2].seat == 3);
    CHECK(total(facingRaise[1].stay) < total(bb.stay));  // the big blind facing a 3-bet

    // A big blind who may check (limped pot) is not still to act: nothing forces a fold.
    std::vector<Event> limped{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Kd")}, Call{3}, Fold{4}, Fold{5}, Call{0}};
    const auto limpers = playersYetToAct(t, limped, 0, heuristic());
    REQUIRE(limpers.size() == 1);
    CHECK(limpers[0].seat == 1);  // only the small blind owes chips

    // Without any model they stay full opponents.
    const auto noModel = playersYetToAct(t, afterCall, 0, RangeModel{});
    REQUIRE(noModel.size() == 2);
    CHECK(noModel[0].basis == RangeBasis::Fallback);
    CHECK(total(noModel[0].stay) == 1326.0);
}

TEST_CASE("after the flop, players behind hero facing a bet continue with their stronger hands", "[ranges][pending]") {
    // Three players: seat 2 is the small blind, hero (seat 0) the big blind, seat 1 the button.
    // On the flop the small blind bets, hero is to act and the button is behind.
    TableState t = table(3, 200);
    t.button = 1;
    const std::vector<Event> events{PostBlind{2, 1}, PostBlind{0, 2}, DealHero{c("Ah"), c("Kd")}, Call{1}, Call{2}, Check{0},
                                    Board{{c("Ks"), c("7d"), c("2c")}}, Bet{2, 4}};
    std::vector<Event> afterCall = events;
    afterCall.push_back(Call{0});
    const auto pending = playersYetToAct(t, afterCall, 0, heuristic());
    REQUIRE(pending.size() == 1);
    CHECK(pending[0].seat == 1);  // the button, behind hero, has not answered the bet
    const auto& stay = pending[0].stay;
    const double set = stay[static_cast<std::size_t>(comboIndex(c("7h"), c("7c")))];
    const double air = stay[static_cast<std::size_t>(comboIndex(c("5h"), c("4s")))];
    CHECK(set > air);
    CHECK(air > 0.0);  // the 5% floor: air never folds for certain
}

TEST_CASE("ace-king facing a raise and a call, with the blinds still to act, is not a fold", "[advice][pending]") {
    // The spot from the M7a screenshot, with the shipped (placeholder) data. Before M6c the blinds
    // counted as full opponents holding any two cards and the advice was to fold.
    const TableState t = table(6, 250);
    Rng rng(1);
    const auto advice = advise(input(t, kScreenshotSpot, &chart()), rng);
    REQUIRE(advice);
    CHECK(advice->action != AdviceAction::Fold);
    CHECK_THAT(advice->reason, ContainsSubstring("2 players still to act are counted by how often they continue"));
    CHECK(hasNote(*advice, "players still to act were estimated"));
    CHECK(hasNote(*advice, "not counted in the pot odds"));
    CHECK_FALSE(hasNote(*advice, "unknown (any two cards)"));  // the blinds are modelled now

    // With no model for players still to act, they are full opponents again: lower equity.
    AdviceInput bare = input(t, kScreenshotSpot);
    bare.preflopOrder = nullptr;
    bare.preflopWidths = nullptr;
    Rng rng2(1);
    const auto old = advise(bare, rng2);
    REQUIRE(old);
    CHECK(*old->equity < *advice->equity);
}

TEST_CASE("ace-king against a single raise with the blinds still to act is not a fold", "[advice][pending]") {
    // The clearer spot, decided by the heuristic model rather than the placeholder chart.
    const TableState t = table(6, 250);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Kd")}, Raise{3, 6}, Fold{4}, Fold{5}};
    Rng rng(1);
    const auto advice = advise(input(t, events), rng);
    REQUIRE(advice);
    CHECK(advice->basis == AdviceBasis::EquityHeuristic);
    CHECK(advice->action != AdviceAction::Fold);
    CHECK(*advice->equity > *advice->requiredEquity);
}
