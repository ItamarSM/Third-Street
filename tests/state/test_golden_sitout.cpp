// M9 golden hands: sitting out and coming back (before and after the blinds), waiting for the
// big blind, and dead money posted by hand. Missed blinds are a hint only: nothing is posted
// automatically. Seats are 0-based in code and 1-based in messages.

#include <catch2/catch_test_macros.hpp>

#include "core/opponent/hand_stats.h"
#include "core/state/next_hand.h"
#include "golden.h"

using namespace poker;
using namespace poker::testing;

namespace {

const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};

int dealtCount(const HandState& s) {
    int n = 0;
    for (int i = 0; i < s.config.seatCount; ++i) n += s.seat(i).dealtIn ? 1 : 0;
    return n;
}

}  // namespace

TEST_CASE("golden M9-1: sit out and back before the blinds change this hand", "[state][golden][sitout]") {
    // Seats: 0 BTN (hero), 1 SB, 2 BB, 3 UTG; 100 each.
    const TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
    HandState s = runGolden(table, {
                                       {SitOut{3}, {}},
                                       {SitOut{3}, {.error = "seat 4 is already sitting out"}},
                                       {SitIn{1}, {.error = "seat 2 is already in"}},
                                       {SitIn{3}, {}},
                                       {SitOut{3}, {}},
                                       {PostBlind{1, 1}, {}},
                                       {PostBlind{2, 2}, {.toAct = 0}},  // seat 4 is skipped: the button acts first
                                   });
    CHECK(dealtCount(s) == 3);
    CHECK(s.seat(3).status == SeatStatus::SittingOut);
    CHECK_FALSE(s.seat(3).pendingStatus.has_value());
    CHECK_FALSE(s.seat(3).position.has_value());

    // Coming back before the blinds puts the player straight back in: seat 4 is UTG again.
    const HandState back = runGolden(table, {
                                                {SitOut{3}, {}},
                                                {SitIn{3}, {}},
                                                {PostBlind{1, 1}, {}},
                                                {PostBlind{2, 2}, {.toAct = 3}},
                                            });
    CHECK(dealtCount(back) == 4);
}

TEST_CASE("golden M9-2: sit out and back after the blinds wait for the next hand", "[state][golden][sitout]") {
    const TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
    // Hand 1: seat 4 asks to sit out after the blinds; they still play this hand.
    const HandState h1 = runGolden(table, {
                                              {PostBlind{1, 1}, {}},
                                              {PostBlind{2, 2}, {.toAct = 3}},
                                              {SitOut{3}, {.toAct = 3}},
                                              {SitOut{3}, {.error = "already sitting out"}},
                                              {Fold{3}, {}},
                                              {Fold{0}, {}},
                                              {Fold{1}, {.complete = true}},
                                          });
    CHECK(h1.seat(3).dealtIn);
    CHECK(h1.seat(3).pendingStatus == SeatStatus::SittingOut);

    // Hand 2: the button moves to seat 2; seat 4 sits out, so the blinds are seats 3 and 1.
    const auto t2 = startNextHand(h1);
    REQUIRE(t2);
    CHECK(t2->seats[3].status == SeatStatus::SittingOut);
    CHECK_FALSE(t2->seats[3].missedBlind);
    const HandState h2 = runGolden(*t2, {
                                            {PostBlind{2, 1}, {}},
                                            {PostBlind{0, 2}, {.toAct = 1}},
                                            {SitIn{3}, {}},  // back from the next hand
                                            {Fold{1}, {}},
                                            {Fold{2}, {.complete = true}},
                                        });
    CHECK(h2.seat(3).pendingStatus == SeatStatus::Active);
    CHECK_FALSE(h2.seat(3).dealtIn);

    // Hand 3: seat 4 is back, with the hint that the big blind passed them. Nothing is owed by
    // the engine: the hand starts with the normal blinds only.
    const auto t3 = startNextHand(h2);
    REQUIRE(t3);
    CHECK(t3->seats[3].status == SeatStatus::Active);
    CHECK(t3->seats[3].missedBlind);
    HandState s3 = startHand(*t3);
    CHECK(s3.seat(3).dealtIn);
    CHECK(s3.seat(3).missedBlind);
    CHECK(s3.requiredPosts().size() == 2);  // the small and big blind, nothing for seat 4

    // After a hand dealt in, the hint is gone.
    const HandState h3 = runGolden(*t3, {
                                            {PostBlind{3, 1}, {}},
                                            {PostBlind{0, 2}, {.toAct = 1}},
                                            {Fold{1}, {}},
                                            {Fold{2}, {}},
                                            {Fold{3}, {.complete = true}},
                                        });
    const auto t4 = startNextHand(h3);
    REQUIRE(t4);
    CHECK_FALSE(t4->seats[3].missedBlind);
}

TEST_CASE("golden M9-3: coming back waiting for the big blind", "[state][golden][sitout]") {
    TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
    table.seats[3].status = SeatStatus::SittingOut;
    const HandState s = runGolden(table, {
                                             {SitIn{3, true}, {}},
                                             {SitIn{3, true}, {.error = "already waiting for the big blind"}},
                                             {PostBlind{1, 1}, {}},
                                             {PostBlind{2, 2}, {.toAct = 0}},  // still not dealt in
                                         });
    CHECK(s.seat(3).status == SeatStatus::WaitingForBB);
    CHECK_FALSE(s.seat(3).dealtIn);

    // Or the player posts a big blind by hand to join now (a live post), as a new player can.
    const HandState joined = runGolden(table, {
                                                  {SitIn{3, true}, {}},
                                                  {PostBlind{1, 1}, {}},
                                                  {PostBlind{2, 2}, {}},
                                                  {PostBlind{3, 2}, {.toAct = 3, .pot = 5, .legal = "fold check raise 4..100 allin"}},
                                              });
    CHECK(joined.seat(3).dealtIn);
    CHECK(joined.seat(3).status == SeatStatus::Active);
}

TEST_CASE("golden M9-4: a dead post goes in the pot but is not a bet", "[state][golden][sitout]") {
    // Seat 4 is back and the user posts the small blind they missed, dead.
    const TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
    const HandState s = runGolden(table, {
                                             {PostBlind{1, 1}, {}},
                                             {PostBlind{2, 2}, {}},
                                             {PostDead{3, 0}, {.error = "more than 0"}},
                                             {PostDead{3, 101}, {.error = "has only 100"}},
                                             {PostDead{3, 1}, {.toAct = 3, .pot = 4, .legal = "fold call 2 raise 4..99 allin"}},
                                             {Call{3}, {.toAct = 0, .pot = 6, .stacks = std::vector<Chips>{100, 99, 98, 97}}},
                                             {Fold{0}, {}},
                                             {Fold{1}, {}},
                                             {Check{2}, {.toAct = kNobody}},
                                             {board("Qs 9d 4c"), {.street = Street::Flop}},
                                             {PostDead{3, 1}, {.error = "before the action starts"}},
                                         });
    CHECK(s.seat(3).handCommitted == 3);
    CHECK(s.seat(3).streetCommitted == 0);  // a new street

    // A dead post may also come first, before the blinds; it starts the hand.
    const HandState first = runGolden(table, {
                                                 {PostDead{3, 1}, {}},
                                                 {SitOut{3}, {.toAct = kNobody}},  // after the first post: next hand
                                                 {PostBlind{1, 1}, {}},
                                                 {PostBlind{2, 2}, {.toAct = 3, .pot = 4}},
                                             });
    CHECK(first.seat(3).pendingStatus == SeatStatus::SittingOut);

    // A seat that is not dealt in cannot post dead money.
    TableState out = table;
    out.seats[3].status = SeatStatus::SittingOut;
    runGolden(out, {
                       {PostBlind{1, 1}, {}},
                       {PostBlind{2, 2}, {}},
                       {PostDead{3, 1}, {.error = "seat 4"}},
                   });
}

TEST_CASE("dead money is not voluntary: no VPIP for posting it", "[state][sitout][stats]") {
    const TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, PostDead{3, 1}, Fold{3}, Fold{0}, Fold{1}};
    const HandCounts c = countHand(table, events);
    const StatCount vpip = c.seats[3][static_cast<std::size_t>(Stat::Vpip)];
    CHECK(vpip.chances == 1);
    CHECK(vpip.times == 0);
}
