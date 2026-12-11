// Property tests on random legal hands and sessions (generator in random_hands.h).

#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

#include "core/state/edit.h"
#include "core/state/next_hand.h"
#include "golden.h"
#include "random_hands.h"

using namespace poker;
using namespace poker::testing;

namespace {

Chips tableChips(const TableState& t) {
    Chips total = 0;
    for (const Seat& seat : t.seats) {
        total += seat.stack;
    }
    return total;
}

}  // namespace

TEST_CASE("replaying the same events always gives the same state", "[state][property]") {
    Rng rng(20261211);
    int sidePots = 0, splits = 0, awards = 0, showdowns = 0, tableEvents = 0;
    for (int hand = 0; hand < 2000; ++hand) {
        INFO("hand " << hand);
        const RandomHand h = playRandomHand(rng);
        sidePots += h.final.showdownPots.size() > 1 ? 1 : 0;
        for (const auto& w : h.final.potWinners) {
            splits += (w && w->size() > 1) ? 1 : 0;
        }
        for (const Event& e : h.events) {
            awards += std::holds_alternative<AwardPot>(e) ? 1 : 0;
            showdowns += std::holds_alternative<Showdown>(e) ? 1 : 0;
            tableEvents += isTableEvent(e) ? 1 : 0;
        }
        const ReplayResult a = replay(h.table, h.events);
        const ReplayResult b = replay(h.table, h.events);
        REQUIRE_FALSE(a.conflict.has_value());
        CHECK(a.applied == h.events.size());
        CHECK(a.state == b.state);
        CHECK(a.state == h.final);
    }
    // The generator must actually reach the interesting cases.
    UNSCOPED_INFO("side pots " << sidePots << ", split pots " << splits << ", AwardPot " << awards
                               << ", Showdown " << showdowns << ", table events " << tableEvents);
    CHECK(sidePots >= 50);
    CHECK(splits >= 5);
    CHECK(awards >= 50);
    CHECK(showdowns >= 200);
    CHECK(tableEvents >= 200);
    WARN("coverage: side pots " << sidePots << ", split pots " << splits << ", AwardPot " << awards
                                << ", Showdown " << showdowns << ", table events " << tableEvents);
}

TEST_CASE("replaying any prefix gives the state built one event at a time", "[state][property]") {
    Rng rng(7);
    for (int hand = 0; hand < 300; ++hand) {
        INFO("hand " << hand);
        const RandomHand h = playRandomHand(rng);
        for (std::size_t i = 0; i < h.events.size(); ++i) {
            const ReplayResult r = replay(h.table, std::span(h.events).first(i + 1));
            REQUIRE(r.state == h.states[i]);
        }
    }
}

TEST_CASE("undo then redo gives the same state", "[state][property]") {
    Rng rng(31);
    for (int hand = 0; hand < 300; ++hand) {
        INFO("hand " << hand);
        const RandomHand h = playRandomHand(rng);
        if (h.events.empty()) {
            continue;
        }
        for (std::size_t k = 1; k <= h.events.size(); ++k) {
            const std::span<const Event> prefix = std::span(h.events).first(k);
            const EditResult undone = undoLast(h.table, prefix);
            REQUIRE_FALSE(undone.result.conflict.has_value());
            if (k >= 2) {
                REQUIRE(undone.result.state == h.states[k - 2]);
            } else {
                REQUIRE(undone.result.state == startHand(h.table));
            }
            const EditResult redone = appendEvent(h.table, undone.result.events, h.events[k - 1]);
            REQUIRE_FALSE(redone.result.conflict.has_value());
            REQUIRE(redone.result.adjustments.empty());
            REQUIRE(redone.result.state == h.states[k - 1]);
        }
    }
}

TEST_CASE("chips are conserved across hands of a session", "[state][property]") {
    Rng rng(4242);
    int hands = 0;
    for (int session = 0; session < 300; ++session) {
        INFO("session " << session);
        TableState table = randomTable(rng);
        for (int n = 0; n < 6; ++n) {
            INFO("hand " << n);
            const RandomHand h = playRandomHand(rng, table);
            ++hands;
            // What should reach the next table: final stacks plus pending chips of players who stay.
            Chips expected = 0;
            for (int i = 0; i < h.final.config.seatCount; ++i) {
                const SeatState& s = h.final.seat(i);
                if (s.status != SeatStatus::Empty && !s.leaving) {
                    expected += s.stack + s.pendingChips;
                }
            }
            const auto next = startNextHand(h.final);
            REQUIRE(next.has_value());
            REQUIRE(tableChips(*next) == expected);
            if (validate(*next) || startHand(*next).setupProblem) {
                break;  // not enough players left for another hand
            }
            table = *next;
        }
    }
    CHECK(hands > 600);
}

TEST_CASE("legal bet and raise bounds are exactly what applyEvent() accepts", "[state][property]") {
    Rng rng(99);
    int checked = 0;
    for (int hand = 0; hand < 500; ++hand) {
        const RandomHand h = playRandomHand(rng);
        for (const HandState& s : h.states) {
            const LegalActions l = s.legalActions();
            if (!l.bet && !l.raise) {
                continue;
            }
            const int seat = *l.seat;
            const auto make = [&](Chips to) -> Event {
                if (l.bet) return Bet{seat, to};
                return Raise{seat, to};
            };
            HandState copy = s;
            CHECK_FALSE(applyEvent(copy, make(l.minTo)).has_value());
            copy = s;
            CHECK_FALSE(applyEvent(copy, make(l.maxTo)).has_value());
            copy = s;
            CHECK(applyEvent(copy, make(l.maxTo + 1)).has_value());
            if (l.minTo - 1 > s.currentBet) {
                copy = s;
                CHECK(applyEvent(copy, make(l.minTo - 1)).has_value());
            }
            ++checked;
        }
    }
    CHECK(checked > 1000);
}
