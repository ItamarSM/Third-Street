// Golden hands for M2 commit A: blinds, antes, straddle, betting rules, turn order, uncalled
// bets, heads-up, positions and player count. Seats are 0-based in code.

#include <catch2/catch_test_macros.hpp>

#include "golden.h"

using namespace poker;
using namespace poker::testing;

namespace {
const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};
}

TEST_CASE("golden 1: 6-max open, 3-bet, call; flop bet and fold returns the uncalled bet",
          "[state][golden]") {
    // Seats: 0 BTN, 1 SB, 2 BB, 3 UTG (hero), 4 HJ, 5 CO.
    const TableState table = makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo, 3);
    const HandState end = runGolden(
        table,
        {
            {Fold{3}, {.error = "blinds and antes must be posted first"}},
            {PostBlind{1, 1}, {.toAct = kNobody, .pot = 1, .legal = "none"}},
            {PostBlind{2, 3}, {.error = "the big blind is 2"}},
            {PostBlind{2, 2}, {.toAct = 3, .pot = 3, .legal = "fold call 2 raise 4..200 allin"}},
            {DealHero{card("Ah"), card("Kh")}, {.toAct = 3}},
            {Call{5}, {.error = "it is seat 4's turn"}},
            {Raise{3, 6}, {.toAct = 4, .pot = 9, .legal = "fold call 6 raise 10..200 allin"}},
            {Fold{4}, {.toAct = 5}},
            {Raise{5, 18}, {.toAct = 0, .pot = 27, .legal = "fold call 18 raise 30..200 allin"}},
            {Fold{0}, {.toAct = 1, .legal = "fold call 17 raise 30..200 allin"}},
            {Fold{1}, {.toAct = 2, .legal = "fold call 16 raise 30..200 allin"}},
            {Board{}, {.error = "not finished"}},
            {Fold{2}, {.toAct = 3, .legal = "fold call 12 raise 30..200 allin"}},
            {Check{3}, {.error = "cannot check: 12 to call"}},
            {Call{3},
             {.street = Street::Preflop,
              .toAct = kNobody,
              .pot = 39,
              .stacks = std::vector<Chips>{200, 199, 198, 182, 200, 182}}},
            {Board{{card("Qh"), card("Jd")}}, {.error = "needs 3 cards"}},
            {board("Qh Jd Ah"), {.error = "Ah is already in use"}},
            {board("Qh Jd 3c"),
             {.street = Street::Flop, .toAct = 3, .legal = "fold check bet 2..182 allin"}},
            {Check{3}, {.toAct = 5}},
            {Bet{5, 20}, {.toAct = 3, .pot = 59, .legal = "fold call 20 raise 40..182 allin"}},
            {Fold{3},
             {.toAct = kNobody,
              .pot = 0,
              .stacks = std::vector<Chips>{200, 199, 198, 182, 200, 221},
              .legal = "none",
              .complete = true}},
            {board("2s"), {.error = "the hand is over"}},
        });
    CHECK(end.uncalledReturned == std::vector<UncalledReturn>{{5, 20, Street::Flop}});
    CHECK(end.payouts == std::vector<Payout>{{5, 39}});
    CHECK(end.finalPot == 39);
    CHECK(end.heroCards == std::array<Card, 2>{card("Ah"), card("Kh")});
}

TEST_CASE("golden 2: heads-up, button posts the small blind and acts first preflop only",
          "[state][golden]") {
    const TableState table = makeTable({100, 100}, 0, kOneTwo);
    const HandState end = runGolden(
        table,
        {
            {PostBlind{1, 2}, {.toAct = kNobody, .pot = 2}},  // blinds may come in any order
            {PostBlind{0, 1}, {.toAct = 0, .pot = 3, .legal = "fold call 1 raise 4..100 allin"}},
            {Call{0}, {.toAct = 1, .legal = "fold check raise 4..100 allin"}},
            {Check{1}, {.toAct = kNobody, .pot = 4}},
            {board("Ks 7d 2c"),
             {.street = Street::Flop, .toAct = 1, .legal = "fold check bet 2..98 allin"}},
            {Check{1}, {.toAct = 0}},
            {Check{0}, {.toAct = kNobody}},
            {board("9h"), {.street = Street::Turn, .toAct = 1}},
            {Bet{1, 4}, {.toAct = 0, .legal = "fold call 4 raise 8..98 allin"}},
            {Call{0}, {.toAct = kNobody, .pot = 12}},
            {board("3s"), {.street = Street::River, .toAct = 1}},
            {Check{1}, {.toAct = 0}},
            {Check{0},
             {.street = Street::Showdown,
              .toAct = kNobody,
              .pot = 12,
              .stacks = std::vector<Chips>{94, 94},
              .complete = false}},
            {board("4s"), {.error = "the board is already complete"}},
        });
    CHECK(end.smallBlindSeat == 0);
    CHECK(end.bigBlindSeat == 1);
    CHECK(end.seat(0).position == Position::BTN);
    CHECK(end.seat(1).position == Position::BB);
    CHECK(end.playersDealt == 2);
}

TEST_CASE("golden 3a: a short all-in does not reopen betting for a player who already acted",
          "[state][golden]") {
    // Seats: 0 BTN (15 chips), 1 SB, 2 BB, 3 UTG.
    const TableState table = makeTable({15, 200, 200, 200}, 0, kOneTwo);
    runGolden(table,
              {
                  {PostBlind{1, 1}, {}},
                  {PostBlind{2, 2}, {.toAct = 3}},
                  {Raise{3, 10}, {.toAct = 0, .legal = "fold call 10 raise 15..15 allin"}},
                  // All-in to 15 is a raise of 5, short of the full raise of 8.
                  {AllIn{0}, {.toAct = 1, .legal = "fold call 14 raise 23..200 allin"}},
                  {Fold{1}, {.toAct = 2, .legal = "fold call 13 raise 23..200 allin"}},
                  {Call{2}, {.toAct = 3, .legal = "fold call 5"}},
                  {Raise{3, 30}, {.error = "betting has not been reopened"}},
                  {AllIn{3}, {.error = "betting has not been reopened"}},
                  {Call{3},
                   {.toAct = kNobody,
                    .pot = 46,
                    .stacks = std::vector<Chips>{0, 199, 185, 185}}},
                  {board("Ks 7d 2c"),
                   {.street = Street::Flop, .toAct = 2, .legal = "fold check bet 2..185 allin"}},
              });
}

TEST_CASE("golden 3b: short all-ins that add up to a full raise reopen betting (TDA)",
          "[state][golden]") {
    const TableState table = makeTable({15, 20, 200, 200}, 0, kOneTwo);
    runGolden(table,
              {
                  {PostBlind{1, 1}, {}},
                  {PostBlind{2, 2}, {.toAct = 3}},
                  {Raise{3, 10}, {.toAct = 0}},
                  {AllIn{0}, {.toAct = 1, .legal = "fold call 14 raise 20..20 allin"}},  // +5
                  {AllIn{1}, {.toAct = 2, .legal = "fold call 18 raise 28..200 allin"}},  // +5
                  {Call{2}, {.toAct = 3, .legal = "fold call 10 raise 28..200 allin"}},  // 10 >= 8
                  {Raise{3, 27}, {.error = "the minimum is 28"}},
                  {Raise{3, 28}, {.toAct = 2, .legal = "fold call 8 raise 36..200 allin"}},
                  {Call{2}, {.toAct = kNobody, .pot = 91}},
              });
}

TEST_CASE("golden 4: min-raise rule", "[state][golden]") {
    // Seats: 0 BTN (7 chips), 1 SB, 2 BB.
    const TableState table = makeTable({7, 100, 100}, 0, kOneTwo);
    runGolden(table,
              {
                  {PostBlind{1, 1}, {}},
                  {PostBlind{2, 2}, {.toAct = 0, .legal = "fold call 2 raise 4..7 allin"}},
                  {Raise{0, 3}, {.error = "the minimum is 4"}},
                  {Raise{0, 8}, {.error = "has only 7"}},
                  {Raise{0, 4}, {.toAct = 1, .legal = "fold call 3 raise 6..100 allin"}},
                  {Raise{1, 5}, {.error = "the minimum is 6"}},
                  {Raise{1, 6}, {.toAct = 2, .legal = "fold call 4 raise 8..100 allin"}},
                  {Call{2}, {.toAct = 0, .legal = "fold call 2 raise 7..7 allin"}},
                  // Raise to 7 is below the minimum of 8 but is the whole stack: a short all-in.
                  {Raise{0, 7}, {.toAct = 1, .legal = "fold call 1"}},
                  {Call{1}, {.toAct = 2, .legal = "fold call 1"}},
                  {Call{2}, {.toAct = kNobody, .pot = 21}},
                  {board("Ks 7d 2c"), {.toAct = 1, .legal = "fold check bet 2..93 allin"}},
                  {Bet{1, 1}, {.error = "the minimum is 2"}},
                  {Raise{1, 4}, {.error = "no bet to raise"}},
                  {Call{1}, {.error = "nothing to call"}},
                  {Bet{1, 2}, {.toAct = 2, .legal = "fold call 2 raise 4..93 allin"}},
                  {Bet{2, 6}, {.error = "there is already a bet"}},
                  {Raise{2, 3}, {.error = "the minimum is 4"}},
                  {Raise{2, 4}, {.toAct = 1, .legal = "fold call 2 raise 6..93 allin"}},
              });
}

TEST_CASE("golden 5: antes and a straddle", "[state][golden]") {
    const Stakes stakes{.smallBlind = 1, .bigBlind = 2, .ante = 1, .straddle = 4};
    const TableState table = makeTable({100, 100, 100, 100}, 0, stakes);
    runGolden(table,
              {
                  {PostBlind{1, 1}, {}},
                  {PostBlind{2, 2}, {.toAct = kNobody}},  // antes still missing
                  {Fold{3}, {.error = "blinds and antes must be posted first"}},
                  {Ante{0, 2}, {.error = "the ante is 1"}},
                  {Ante{0, 1}, {}},
                  {Ante{0, 1}, {.error = "already posted its ante"}},
                  {Ante{1, 1}, {}},
                  {Ante{2, 1}, {}},
                  {Ante{3, 1},
                   {.toAct = 3, .pot = 7, .legal = "fold call 2 raise 4..99 allin straddle"}},
                  {Straddle{0, 4}, {.error = "only the first seat after the big blind"}},
                  {Straddle{3, 4}, {.toAct = 0, .pot = 11, .legal = "fold call 4 raise 8..99 allin"}},
                  {Call{0}, {.toAct = 1, .legal = "fold call 3 raise 8..99 allin"}},
                  {Call{1}, {.toAct = 2, .legal = "fold call 2 raise 8..99 allin"}},
                  // The straddler has the option.
                  {Call{2}, {.toAct = 3, .legal = "fold check raise 8..99 allin"}},
                  {Check{3}, {.toAct = kNobody, .pot = 20}},
                  {board("Ks 7d 2c"), {.toAct = 1}},
              });
}

TEST_CASE("everyone folds to the big blind: the small blind's excess is uncalled",
          "[state][golden]") {
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo);
    const HandState end = runGolden(table, {
                                               {PostBlind{1, 1}, {}},
                                               {PostBlind{2, 2}, {.toAct = 0}},
                                               {Fold{0}, {.toAct = 1}},
                                               {Fold{1},
                                                {.toAct = kNobody,
                                                 .stacks = std::vector<Chips>{100, 99, 101},
                                                 .complete = true}},
                                           });
    CHECK(end.uncalledReturned == std::vector<UncalledReturn>{{2, 1, Street::Preflop}});
    CHECK(end.payouts == std::vector<Payout>{{2, 2}});
}

TEST_CASE("all-in preflop runs the board out with no more betting", "[state][golden]") {
    const TableState table = makeTable({50, 100}, 0, kOneTwo);
    runGolden(table,
              {
                  {PostBlind{0, 1}, {}},
                  {PostBlind{1, 2}, {.toAct = 0}},
                  {AllIn{0}, {.toAct = 1, .legal = "fold call 48"}},  // nobody left to raise
                  {AllIn{1}, {.error = "no other player can call a raise"}},
                  {Call{1}, {.toAct = kNobody, .pot = 100}},
                  {board("Ks 7d 2c"), {.street = Street::Flop, .toAct = kNobody}},
                  {board("9h"), {.street = Street::Turn, .toAct = kNobody}},
                  {board("3s"), {.street = Street::Showdown, .toAct = kNobody, .pot = 100}},
              });
}

TEST_CASE("an all-in for more than the caller has returns the excess", "[state][golden]") {
    const TableState table = makeTable({100, 40}, 0, kOneTwo);
    const HandState end = runGolden(
        table, {
                   {PostBlind{0, 1}, {}},
                   {PostBlind{1, 2}, {.toAct = 0}},
                   {Call{0}, {.toAct = 1}},
                   {Check{1}, {}},
                   {board("Ks 7d 2c"), {.toAct = 1}},
                   {Check{1}, {.toAct = 0}},
                   {Bet{0, 60}, {.toAct = 1, .legal = "fold call 38 allin"}},
                   // Calls all-in for 38; 22 of the 60 bet is uncalled.
                   {AllIn{1},
                    {.toAct = kNobody, .pot = 80, .stacks = std::vector<Chips>{60, 0}}},
                   {board("9h"), {.street = Street::Turn, .toAct = kNobody}},
                   {board("3s"), {.street = Street::Showdown}},
               });
    CHECK(end.uncalledReturned == std::vector<UncalledReturn>{{0, 22, Street::Flop}});
}

TEST_CASE("position labels for every table size", "[state][positions]") {
    const std::vector<std::vector<std::string>> expected{
        {"BTN", "BB"},
        {"BTN", "SB", "BB"},
        {"BTN", "SB", "BB", "UTG"},
        {"BTN", "SB", "BB", "UTG", "CO"},
        {"BTN", "SB", "BB", "UTG", "HJ", "CO"},
        {"BTN", "SB", "BB", "UTG", "LJ", "HJ", "CO"},
        {"BTN", "SB", "BB", "UTG", "UTG+1", "LJ", "HJ", "CO"},
        {"BTN", "SB", "BB", "UTG", "UTG+1", "UTG+2", "LJ", "HJ", "CO"},
    };
    for (int n = 2; n <= 9; ++n) {
        INFO(n << " players");
        const auto& want = expected[static_cast<std::size_t>(n - 2)];
        const int button = n - 1;  // not seat 0, so the labels must wrap around the table
        const HandState s = startHand(makeTable(std::vector<Chips>(n, 100), button, kOneTwo));
        CHECK(s.playersDealt == n);
        for (int k = 0; k < n; ++k) {
            const int seat = (button + k) % n;
            REQUIRE(s.seat(seat).position.has_value());
            CHECK(toString(*s.seat(seat).position) == want[static_cast<std::size_t>(k)]);
        }
    }
}

TEST_CASE("players dealt in: only active seats with chips", "[state][players]") {
    TableState t = makeTable({100, 0, 100, 0, 100, 100, 100, 50, 0}, 0, kOneTwo);
    t.seats[2].status = SeatStatus::SittingOut;
    t.seats[3].status = SeatStatus::Active;  // active but broke
    t.seats[5].status = SeatStatus::WaitingForBB;
    REQUIRE_FALSE(validate(t).has_value());

    HandState s = startHand(t);
    CHECK(s.playersDealt == 4);  // seats 0, 4, 6, 7
    CHECK(s.seat(0).position == Position::BTN);
    CHECK(s.seat(4).position == Position::SB);
    CHECK(s.seat(6).position == Position::BB);
    CHECK(s.seat(7).position == Position::UTG);
    CHECK_FALSE(s.seat(2).dealtIn);
    CHECK_FALSE(s.seat(5).dealtIn);
    CHECK(s.smallBlindSeat == 4);
    CHECK(s.bigBlindSeat == 6);

    REQUIRE_FALSE(applyEvent(s, PostBlind{4, 1}));
    REQUIRE_FALSE(applyEvent(s, PostBlind{6, 2}));
    CHECK(s.toAct == 7);
    CHECK(applyEvent(s, Fold{5}).value_or("").find("not dealt in") != std::string::npos);
    REQUIRE_FALSE(applyEvent(s, Fold{7}));
    CHECK(s.playersDealt == 4);  // folding does not change the count used for strategy
    CHECK(s.playersRemaining() == 3);
}

TEST_CASE("heads-up is decided by players dealt in, not seats", "[state][players]") {
    TableState t = makeTable({100, 100, 100, 100, 100, 100}, 5, kOneTwo);
    for (const int i : {1, 2, 3, 4}) {
        t.seats[static_cast<std::size_t>(i)].status = SeatStatus::SittingOut;
    }
    const HandState s = startHand(t);
    CHECK(s.playersDealt == 2);
    CHECK(s.smallBlindSeat == 5);  // the button
    CHECK(s.bigBlindSeat == 0);
}

TEST_CASE("replay reports the first illegal event and stops there", "[state][replay]") {
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{0, 6},
                                    Raise{1, 8},  // below the minimum of 10
                                    Call{2}};
    const ReplayResult r = replay(table, events);
    REQUIRE(r.conflict.has_value());
    CHECK(r.conflict->eventIndex == 3u);
    CHECK(r.conflict->reason == "seat 2 raises to 8: the minimum is 10");
    CHECK(r.applied == 3);
    CHECK(r.state == replay(table, std::span(events).first(3)).state);
    CHECK(r.state.toAct == 1);

    TableState bad = table;
    bad.button = 7;
    const ReplayResult invalid = replay(bad, events);
    REQUIRE(invalid.conflict.has_value());
    CHECK_FALSE(invalid.conflict->eventIndex.has_value());
    CHECK(invalid.applied == 0);
}

TEST_CASE("derived values: effective stack and stack-to-pot ratio", "[state]") {
    HandState s = startHand(makeTable({300, 100, 200}, 0, kOneTwo));
    REQUIRE_FALSE(applyEvent(s, PostBlind{1, 1}));
    REQUIRE_FALSE(applyEvent(s, PostBlind{2, 2}));
    CHECK(s.effectiveStack(0) == 198);  // capped by the largest other stack
    CHECK(s.effectiveStack(1) == 99);
    CHECK(s.stackToPotRatio(1) == 33.0);
    CHECK(s.amountToCall(0) == 2);
    CHECK(s.requiredPosts().empty());
}
