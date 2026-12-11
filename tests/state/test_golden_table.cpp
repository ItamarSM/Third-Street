// Golden hands for M2 commit B: side pots and showdown, AwardPot, table events, changing the
// button or blinds mid-hand, editing past events, startNextHand. Seats are 0-based in code
// and 1-based in messages.

#include <catch2/catch_test_macros.hpp>

#include "core/state/edit.h"
#include "core/state/next_hand.h"
#include "golden.h"

using namespace poker;
using namespace poker::testing;

namespace {

const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};

std::vector<Chips> stacksOf(const HandState& s) {
    std::vector<Chips> out;
    for (int i = 0; i < s.config.seatCount; ++i) {
        out.push_back(s.seat(i).stack);
    }
    return out;
}

}  // namespace

TEST_CASE("golden 6: side pots with three all-ins, dead money and a split with an odd chip",
          "[state][golden][sidepots]") {
    // Seats: 0 BTN 30, 1 SB 61, 2 BB 101, 3 UTG 200 (hero), 4 CO 200. Total 592.
    const TableState table = makeTable({30, 61, 101, 200, 200}, 0, kOneTwo, 3);
    const HandState end = runGolden(
        table,
        {
            {PostBlind{1, 1}, {}},
            {PostBlind{2, 2}, {.toAct = 3}},
            {DealHero{card("2h"), card("2c")}, {}},
            {Raise{3, 5}, {.toAct = 4}},
            {Call{4}, {.toAct = 0}},
            {AllIn{0}, {.toAct = 1, .legal = "fold call 29 raise 55..61 allin"}},
            {AllIn{1}, {.toAct = 2, .legal = "fold call 59 raise 92..101 allin"}},
            {AllIn{2}, {.toAct = 3, .legal = "fold call 96 raise 141..200 allin"}},
            {Call{3}, {.toAct = 4, .legal = "fold call 96 raise 141..200 allin"}},
            {Fold{4},  // 5 chips of dead money stay in the main pot
             {.toAct = kNobody,
              .pot = 298,
              .stacks = std::vector<Chips>{0, 0, 0, 99, 195}}},
            {board("Ts Js Qd"), {.street = Street::Flop, .toAct = kNobody}},
            {board("2d"), {.street = Street::Turn, .toAct = kNobody}},
            {board("3c"), {.street = Street::Showdown, .toAct = kNobody, .complete = false}},
            {Showdown{3, card("Ah"), card("Kd")}, {.error = "hero holds 2h 2c"}},
            {Showdown{0, card("Ah"), card("Kd")}, {.complete = false}},
            {Showdown{2, card("Ac"), card("Kc")}, {.complete = false}},
            {Showdown{1, card("9h"), card("8h")},
             {.pot = 0,
              .stacks = std::vector<Chips>{62, 0, 236, 99, 195},
              .complete = true}},
        });

    // Pots as frozen at showdown.
    REQUIRE(end.showdownPots.size() == 3);
    CHECK(end.showdownPots[0] == Pot{125, {0, 1, 2, 3}});  // 4 x 30 + 5 dead from seat 5
    CHECK(end.showdownPots[1] == Pot{93, {1, 2, 3}});      // 3 x 31
    CHECK(end.showdownPots[2] == Pot{80, {2, 3}});         // 2 x 40
    // Seats 1 and 3 both have an ace-high straight: they split the main pot, and the odd chip
    // goes to seat 3, the first winner clockwise from the button.
    CHECK(end.potWinners[0] == std::vector<int>{0, 2});
    CHECK(end.potWinners[1] == std::vector<int>{2});
    CHECK(end.potWinners[2] == std::vector<int>{2});
    CHECK(end.payouts == std::vector<Payout>{{0, 62}, {2, 236}});
    CHECK(end.finalPot == 298);
}

TEST_CASE("live pots mid-round keep players who can still call eligible", "[state][sidepots]") {
    HandState s = startHand(makeTable({20, 100, 100}, 0, kOneTwo));
    REQUIRE_FALSE(applyEvent(s, PostBlind{1, 1}));
    REQUIRE_FALSE(applyEvent(s, PostBlind{2, 2}));
    REQUIRE_FALSE(applyEvent(s, AllIn{0}));  // 20
    // Seat 2 and 3 have not called yet but can: they stay eligible for the main pot.
    CHECK(s.pots() == std::vector<Pot>{{23, {0, 1, 2}}});
    REQUIRE_FALSE(applyEvent(s, Raise{1, 60}));
    CHECK(s.pots() == std::vector<Pot>{{42, {0, 1, 2}}, {40, {1, 2}}});
}

TEST_CASE("AwardPot decides a pot when a hand is mucked unseen", "[state][golden][showdown]") {
    // Seats: 0 BTN, 1 SB (hero), 2 BB. Checked down.
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo, 1);
    const HandState end = runGolden(
        table,
        {
            {PostBlind{1, 1}, {}},
            {PostBlind{2, 2}, {}},
            {DealHero{card("Qh"), card("Jh")}, {}},
            {Showdown{0, card("Ah"), card("Kh")}, {.error = "once the betting is over"}},
            {Call{0}, {}},
            {Call{1}, {}},
            {Check{2}, {}},
            {board("Ks Kd 7c"), {}},
            {Check{1}, {}},
            {Check{2}, {}},
            {Check{0}, {}},
            {board("4h"), {}},
            {Check{1}, {}},
            {Check{2}, {}},
            {Check{0}, {}},
            {board("2s"), {}},
            {Check{1}, {}},
            {Check{2}, {}},
            {Check{0}, {.street = Street::Showdown, .pot = 6, .complete = false}},
            {Showdown{0, card("Ah"), card("Kh")}, {.complete = false}},  // trip kings
            {Showdown{1, card("Qh"), card("Td")}, {.error = "hero holds Qh Jh"}},
            {AwardPot{1, {0}}, {.error = "there is no pot 2"}},
            {AwardPot{0, {5}}, {.error = "seat 6 cannot win pot 1"}},
            {AwardPot{0, {1}}, {.error = "the shown cards beat seat 2"}},
            // Seat 3 mucks unseen; seat 1's shown trips win.
            {AwardPot{0, {0}},
             {.pot = 0, .stacks = std::vector<Chips>{104, 98, 98}, .complete = true}},
            {AwardPot{0, {0}}, {.error = "already been awarded"}},
        });
    CHECK(end.payouts == std::vector<Payout>{{0, 6}});
}

TEST_CASE("golden 7: standing up mid-hand folds the cards and leaves the chips in the pot",
          "[state][golden][tableevents]") {
    // Seats: 0 BTN, 1 SB, 2 BB, 3 UTG.
    const TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
    const HandState end = runGolden(
        table,
        {
            {PostBlind{1, 1}, {}},
            {PostBlind{2, 2}, {.toAct = 3}},
            {StandUp{3}, {.toAct = 0, .pot = 3}},  // on their turn
            {Raise{0, 6}, {.toAct = 1}},
            {StandUp{2}, {.toAct = 1, .pot = 9}},  // not their turn; the 2 stays in
            {Call{1}, {.toAct = kNobody, .pot = 14, .stacks = std::vector<Chips>{94, 94, 98, 100}}},
            {board("Ks 7d 2c"), {.toAct = 1}},
            {Bet{1, 10}, {.toAct = 0}},
            {StandUp{0},  // last opponent leaves: seat 2 wins, the uncalled 10 comes back
             {.toAct = kNobody,
              .pot = 0,
              .stacks = std::vector<Chips>{94, 108, 98, 100},
              .complete = true}},
            {StandUp{0}, {.error = "already stood up"}},
            {StandUp{5}, {.error = "outside the table"}},
        });
    CHECK(end.playersDealt == 4);  // standing up does not change the count used for strategy
    CHECK(end.uncalledReturned == std::vector<UncalledReturn>{{1, 10, Street::Flop}});

    const auto next = startNextHand(end);
    REQUIRE(next.has_value());
    CHECK(next->seats[0].status == SeatStatus::Empty);
    CHECK(next->seats[1].stack == 108);
    CHECK(next->seats[2].status == SeatStatus::Empty);
    CHECK(next->seats[3].status == SeatStatus::Empty);
    CHECK(validate(*next).has_value());  // one player left: no next hand without new players
}

TEST_CASE("golden 8: changing the button mid-hand revalidates the hand from the start",
          "[state][golden][setup]") {
    const TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
    // Entered with the button on seat 1; the user then sets it to seat 4.
    std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 6}, Call{0}};
    EditResult r = appendEvent(table, events, SetButton{3});
    // Seat 4 is now the button, so seat 1 is SB, seat 2 BB and seat 3 UTG.
    REQUIRE(r.result.conflict.has_value());
    CHECK(r.result.conflict->eventIndex == 0u);
    CHECK(r.result.conflict->reason == "seat 2 posts blind 1: the big blind is 2");
    CHECK(r.result.applied == 0);
    CHECK(r.result.state.button == 3);
    CHECK(r.result.state.smallBlindSeat == 0);
    CHECK(r.result.state.bigBlindSeat == 1);

    // The user fixes the events one by one; each time the next conflict is reported.
    r = replaceEvent(table, r.result.events, 0, PostBlind{0, 1});
    REQUIRE(r.result.conflict.has_value());
    CHECK(r.result.conflict->eventIndex == 1u);
    CHECK(r.result.conflict->reason == "seat 3 posts blind 2: seat 3 is not in a blind this hand");

    r = replaceEvent(table, r.result.events, 1, PostBlind{1, 2});
    REQUIRE(r.result.conflict.has_value());
    CHECK(r.result.conflict->eventIndex == 2u);
    CHECK(r.result.conflict->reason == "seat 4 raises to 6: it is seat 3's turn, not seat 4's");

    r = replaceEvent(table, r.result.events, 2, Raise{2, 6});
    REQUIRE(r.result.conflict.has_value());
    CHECK(r.result.conflict->eventIndex == 3u);

    r = replaceEvent(table, r.result.events, 3, Call{3});
    CHECK_FALSE(r.result.conflict.has_value());
    CHECK(r.result.applied == 5);
    const HandState& s = r.result.state;
    CHECK(s.seat(3).position == Position::BTN);
    CHECK(s.seat(0).position == Position::SB);
    CHECK(s.seat(1).position == Position::BB);
    CHECK(s.seat(2).position == Position::UTG);
    CHECK(s.toAct == 0);
    CHECK(s.pot() == 15);
}

TEST_CASE("SetBlinds: a dead small blind, and a bad big blind seat reported at SetBlinds",
          "[state][golden][setup]") {
    // Seats: 0 BTN, 1 empty, 2, 3, 4. The blinds are set to: no small blind, big blind seat 3.
    const TableState table = makeTable({100, 0, 100, 100, 100}, 0, kOneTwo);
    const std::vector<Event> events{SetBlinds{-1, 2}, PostBlind{2, 2}, Call{3}, Call{4}, Call{0}};
    const ReplayResult r = replay(table, events);
    CHECK_FALSE(r.conflict.has_value());
    CHECK(r.state.smallBlindSeat == -1);
    CHECK(r.state.seat(2).position == Position::BB);
    CHECK(r.state.seat(3).position == Position::UTG);
    CHECK(r.state.seat(4).position == Position::CO);
    CHECK(r.state.seat(0).position == Position::BTN);
    CHECK(r.state.toAct == 2);  // the big blind's option
    CHECK(r.state.pot() == 8);

    const std::vector<Event> bad{PostBlind{2, 2}, SetBlinds{-1, 1}};
    const ReplayResult b = replay(table, bad);
    REQUIRE(b.conflict.has_value());
    CHECK(b.conflict->eventIndex == 1u);  // blamed on SetBlinds, not on the post
    CHECK(b.conflict->reason ==
          "blinds set: dead small blind, big blind seat 2: seat 2 cannot be the big blind: not "
          "dealt in");
}

TEST_CASE("golden 9: editing a past raise", "[state][golden][edit]") {
    // Seats: 0 BTN, 1 SB, 2 BB.
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{0, 6},  Call{1},
                                    Raise{2, 10},    Call{0},         Call{1}};
    REQUIRE_FALSE(replay(table, events).conflict.has_value());
    CHECK(replay(table, events).state.pot() == 30);

    // Raise to 6 becomes raise to 8: the call follows (no amount stored), the re-raise to 10
    // is now below the minimum of 14 and is reported.
    EditResult r = replaceEvent(table, events, 2, Raise{0, 8});
    CHECK(r.firstChanged == 2);
    REQUIRE(r.result.conflict.has_value());
    CHECK(r.result.conflict->eventIndex == 4u);
    CHECK(r.result.conflict->reason == "seat 3 raises to 10: the minimum is 14");
    CHECK(r.result.applied == 4);
    CHECK(r.result.state.seat(1).handCommitted == 8);
    CHECK(r.result.state.pot() == 18);
    CHECK(r.result.state.toAct == 2);

    r = replaceEvent(table, r.result.events, 4, Raise{2, 14});
    CHECK_FALSE(r.result.conflict.has_value());
    CHECK(r.result.state.pot() == 42);
    CHECK(r.result.adjustments.empty());
}

TEST_CASE("golden 9b: removing a bet fixes the later calls and raises automatically",
          "[state][golden][edit]") {
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Call{0},   Call{1},
                                    Check{2},        board("Ks 7d 2c"), Bet{1, 4}, Call{2},
                                    Raise{0, 12},    Call{1},         Call{2}};
    REQUIRE_FALSE(replay(table, events).conflict.has_value());

    // The flop bet was really a check.
    const EditResult r = replaceEvent(table, events, 6, Check{1});
    CHECK_FALSE(r.result.conflict.has_value());
    CHECK(r.result.adjustments ==
          std::vector<Adjustment>{{7, Call{2}, Check{2}}, {8, Raise{0, 12}, Bet{0, 12}}});
    CHECK(r.result.events[7] == Event{Check{2}});
    CHECK(r.result.events[8] == Event{Bet{0, 12}});
    CHECK(r.result.state.pot() == 42);
    CHECK_FALSE(r.result.state.toAct.has_value());

    // A plain replay (no automatic fixes) reports the first problem instead.
    std::vector<Event> edited = events;
    edited[6] = Check{1};
    const ReplayResult strict = replay(table, edited);
    REQUIRE(strict.conflict.has_value());
    CHECK(strict.conflict->eventIndex == 7u);
}

TEST_CASE("golden 9c: a bet larger than the stack after an edit becomes all-in",
          "[state][golden][edit]") {
    const TableState table = makeTable({100, 50}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, Call{0},          Raise{1, 10},
                                    Call{0},         board("Ks 7d 2c"), Bet{1, 30}, Call{0}};
    REQUIRE_FALSE(replay(table, events).conflict.has_value());
    const EditResult r = replaceEvent(table, events, 3, Raise{1, 25});  // 25 behind, not 40
    CHECK_FALSE(r.result.conflict.has_value());
    CHECK(r.result.adjustments == std::vector<Adjustment>{{6, Bet{1, 30}, AllIn{1}}});
    CHECK(r.result.state.pot() == 100);
}

TEST_CASE("edit API: insert, erase and undo", "[state][edit]") {
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo, 0);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{0, 6}};

    EditResult r = insertEvent(table, events, 2, DealHero{card("As"), card("Ad")});
    CHECK_FALSE(r.result.conflict.has_value());
    CHECK(r.result.events.size() == 4);
    CHECK(r.result.state.heroCards.has_value());

    r = eraseEvent(table, events, 1);  // without the big blind the raise is too early
    REQUIRE(r.result.conflict.has_value());
    CHECK(r.result.conflict->eventIndex == 1u);

    r = undoLast(table, events);
    CHECK(r.result.events.size() == 2);
    CHECK(r.result.state.toAct == 0);
    CHECK(r.firstChanged == 2);

    CHECK_THROWS_AS(replaceEvent(table, events, 3, Fold{0}), std::out_of_range);
    CHECK_THROWS_AS(undoLast(table, {}), std::out_of_range);
}

TEST_CASE("golden 10: players dealt in with table events", "[state][golden][players]") {
    SECTION("a player who sits down mid-hand is not dealt in") {
        const TableState table = makeTable({100, 100, 100, 0}, 0, kOneTwo);
        const HandState end = runGolden(table, {
                                                   {PostBlind{1, 1}, {}},
                                                   {PostBlind{2, 2}, {.toAct = 0}},
                                                   {SitDown{3, "New", 80}, {.toAct = 0}},
                                                   {SitDown{3, "Other", 80}, {.error = "taken"}},
                                                   {Fold{3}, {.error = "not dealt in"}},
                                               });
        CHECK(end.playersDealt == 3);
        CHECK(end.seat(3).status == SeatStatus::WaitingForBB);
    }
    SECTION("a waiting player who posts a big blind joins, and acts in turn") {
        TableState table = makeTable({100, 100, 100, 80}, 0, kOneTwo);
        table.seats[3].status = SeatStatus::WaitingForBB;
        const HandState end = runGolden(
            table, {
                       {PostBlind{1, 1}, {}},
                       {PostBlind{2, 2}, {.toAct = 0}},  // seat 4 is not dealt in yet
                       {PostBlind{3, 3}, {.error = "to join, seat 4 posts a big blind of 2"}},
                       {PostBlind{3, 2}, {.toAct = 3, .pot = 5, .legal = "fold check raise 4..80 allin"}},
                       {Check{3}, {.toAct = 0, .legal = "fold call 2 raise 4..100 allin"}},
                   });
        CHECK(end.playersDealt == 4);
        CHECK(end.seat(3).position == Position::UTG);
    }
    SECTION("table events before the first post change this hand") {
        TableState table = makeTable({100, 100, 100, 0}, 0, kOneTwo);
        table.seats[2].stack = 0;  // busted
        table.seats[2].status = SeatStatus::Active;
        const HandState end = runGolden(table, {
                                                   {Rebuy{2, 100}, {}},
                                                   {SitDown{3, "New", 80}, {}},
                                                   {PostBlind{1, 1}, {}},
                                                   {PostBlind{2, 2}, {.toAct = 0}},
                                               });
        CHECK(end.playersDealt == 3);  // the rebuy counts now; the new player waits
        CHECK(end.seat(2).stack == 98);
        CHECK_FALSE(end.seat(3).dealtIn);
    }
    SECTION("standing up before the first post removes the player from this hand") {
        const TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
        const HandState end = runGolden(table, {
                                                   {StandUp{1}, {}},
                                                   {PostBlind{1, 1}, {.error = "not dealt in"}},
                                                   {PostBlind{2, 1}, {}},
                                                   {PostBlind{3, 2}, {.toAct = 0}},
                                               });
        CHECK(end.playersDealt == 3);
        CHECK(end.seat(1).status == SeatStatus::Empty);
    }
}

TEST_CASE("startNextHand applies pending changes and moves the button", "[state][nexthand]") {
    // Seats: 0 A (BTN), 1 D sitting out, 2 B (SB), 3 C (BB), 4 and 5 empty.
    TableState table = makeTable({100, 100, 100, 100, 0, 0}, 0, kOneTwo);
    table.seats[1].status = SeatStatus::SittingOut;
    const HandState end = runGolden(
        table, {
                   {PostBlind{2, 1}, {}},
                   {PostBlind{3, 2}, {.toAct = 0}},
                   {Rebuy{2, 50}, {.stacks = std::vector<Chips>{100, 100, 99, 98, 0, 0}}},
                   {SitDown{4, "E", 60}, {}},
                   {MoveSeat{0, 4}, {.error = "taken"}},
                   {MoveSeat{0, 5}, {}},
                   {SitDown{5, "F", 60}, {.error = "taken"}},  // seat 6 is reserved by the move
                   {Fold{0}, {}},
                   {Fold{2}, {.stacks = std::vector<Chips>{100, 100, 99, 101, 60, 0}, .complete = true}},
               });
    CHECK(end.seat(2).pendingChips == 50);

    const auto next = startNextHand(end);
    REQUIRE(next.has_value());
    CHECK(next->seats[0].status == SeatStatus::Empty);
    CHECK(next->seats[5].name == "P1");
    CHECK(next->seats[5].stack == 100);
    CHECK(next->seats[2].stack == 149);  // rebuy applied
    CHECK(next->seats[3].stack == 101);
    CHECK(next->seats[4].status == SeatStatus::WaitingForBB);
    CHECK(next->seats[1].missedBlind);  // the blinds passed seat 2 while it sat out
    CHECK(next->button == 2);
    REQUIRE_FALSE(validate(*next).has_value());

    const HandState following = startHand(*next);
    CHECK_FALSE(following.setupProblem.has_value());
    CHECK(following.smallBlindSeat == 3);
    CHECK(following.bigBlindSeat == 5);
    CHECK(following.playersDealt == 3);

    HandState unfinished = startHand(table);
    CHECK_FALSE(startNextHand(unfinished).has_value());
}

TEST_CASE("minimum raise after a straddle lives in one function", "[state][straddle]") {
    const Stakes stakes{.smallBlind = 1, .bigBlind = 2, .straddle = 4};
    CHECK(minRaiseIncrementAfterStraddle(stakes, 4) == 4);  // full straddle: next raise to 8
    CHECK(minRaiseIncrementAfterStraddle(stakes, 3) == 2);  // short all-in straddle
    // A short straddle raises the bet but the minimum increment stays the big blind.
    HandState s = startHand(makeTable({100, 100, 100, 3}, 0, stakes));
    REQUIRE_FALSE(applyEvent(s, PostBlind{1, 1}));
    REQUIRE_FALSE(applyEvent(s, PostBlind{2, 2}));
    REQUIRE_FALSE(applyEvent(s, Straddle{3, 3}));
    CHECK(describe(s.legalActions()) == "fold call 3 raise 5..100 allin");
}
