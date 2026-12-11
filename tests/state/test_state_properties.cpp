// Property tests on random legal hands and sessions (seeded, so any failure can be
// reproduced). The generator mixes in table events (sit down, stand up, rebuy) and plays every
// hand to the end, including showdowns and AwardPot.

#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

#include "core/state/edit.h"
#include "core/state/next_hand.h"
#include "golden.h"

using namespace poker;
using namespace poker::testing;

namespace {

using Rng = std::mt19937_64;

std::uint64_t pick(Rng& rng, std::uint64_t n) { return rng() % n; }
int pickInt(Rng& rng, int n) { return static_cast<int>(pick(rng, static_cast<std::uint64_t>(n))); }

TableState randomTable(Rng& rng) {
    const Stakes options[] = {
        {.smallBlind = 1, .bigBlind = 2},
        {.smallBlind = 1, .bigBlind = 2, .ante = 1},
        {.smallBlind = 1, .bigBlind = 2, .straddle = 4},
        {.smallBlind = 5, .bigBlind = 10, .ante = 2, .straddle = 20},
        {.smallBlind = 0, .bigBlind = 2},
    };
    while (true) {
        const int n = 2 + pickInt(rng, 8);
        std::vector<Chips> stacks;
        for (int i = 0; i < n; ++i) {
            const bool empty = pick(rng, 5) == 0;
            const bool shortStack = pick(rng, 4) == 0;
            stacks.push_back(empty ? 0 : 1 + static_cast<Chips>(pick(rng, shortStack ? 25 : 400)));
        }
        TableState t = makeTable(stacks, pickInt(rng, n), options[pick(rng, std::size(options))],
                                 pickInt(rng, n));
        for (int i = 0; i < n; ++i) {
            auto& seat = t.seats[static_cast<std::size_t>(i)];
            if (seat.status == SeatStatus::Active && pick(rng, 10) == 0) {
                seat.status = SeatStatus::SittingOut;
            }
        }
        if (!validate(t) && !startHand(t).setupProblem) {
            return t;
        }
    }
}

Card randomUnusedCard(Rng& rng, CardSet& used) {
    const std::vector<Card> free = (CardSet::all() - used).toVector();
    const Card c = free[pick(rng, free.size())];
    used.insert(c);
    return c;
}

std::optional<Event> randomTableEvent(const HandState& s, Rng& rng) {
    std::vector<int> occupied;
    std::vector<int> empty;
    for (int i = 0; i < s.config.seatCount; ++i) {
        const SeatState& seat = s.seat(i);
        bool target = false;
        for (int j = 0; j < s.config.seatCount; ++j) {
            target = target || s.seat(j).pendingMoveTo == i;
        }
        if (seat.status == SeatStatus::Empty && !target) {
            empty.push_back(i);
        } else if (seat.status != SeatStatus::Empty && !seat.leaving) {
            occupied.push_back(i);
        }
    }
    switch (pick(rng, 3)) {
        case 0:
            if (!empty.empty()) {
                return SitDown{empty[pick(rng, empty.size())], "New", 1 + static_cast<Chips>(pick(rng, 200))};
            }
            break;
        case 1:
            if (!occupied.empty()) {
                return Rebuy{occupied[pick(rng, occupied.size())], 1 + static_cast<Chips>(pick(rng, 100))};
            }
            break;
        default:
            if (!occupied.empty()) {
                return StandUp{occupied[pick(rng, occupied.size())]};
            }
            break;
    }
    return std::nullopt;
}

std::optional<Event> randomShowdownEvent(const HandState& s, Rng& rng) {
    // Award a pot whose winner is unknown now and then; otherwise show a hand.
    for (std::size_t p = 0; p < s.showdownPots.size(); ++p) {
        if (s.potWinners[p]) {
            continue;
        }
        std::vector<int> unknown;
        for (const int seat : s.showdownPots[p].eligible) {
            if (!s.knownCards(seat)) {
                unknown.push_back(seat);
            }
        }
        if (unknown.empty()) {
            continue;
        }
        if (pick(rng, 4) == 0) {
            return AwardPot{static_cast<int>(p), {unknown[pick(rng, unknown.size())]}};
        }
        CardSet used = s.usedCards();
        const int seat = unknown[pick(rng, unknown.size())];
        const Card a = randomUnusedCard(rng, used);
        const Card b = randomUnusedCard(rng, used);
        return Showdown{seat, a, b};
    }
    return std::nullopt;
}

// The next event of a random legal hand, or nullopt when the hand is over.
std::optional<Event> randomEvent(const HandState& s, Rng& rng) {
    if (s.complete) {
        return std::nullopt;
    }
    const auto posts = s.requiredPosts();
    if (s.started && pick(rng, 30) == 0) {
        if (auto e = randomTableEvent(s, rng)) {
            return e;
        }
    }
    if (!posts.empty()) {
        const RequiredPost& p = posts[pick(rng, posts.size())];
        if (p.kind == RequiredPost::Kind::Ante) {
            return Ante{p.seat, p.amount};
        }
        return PostBlind{p.seat, p.amount};
    }
    CardSet used = s.usedCards();
    if (!s.heroCards && s.seat(s.config.heroSeat).dealtIn && pick(rng, 4) == 0) {
        const Card a = randomUnusedCard(rng, used);
        const Card b = randomUnusedCard(rng, used);
        return DealHero{a, b};
    }
    if (s.toAct) {
        const int seat = *s.toAct;
        const LegalActions l = s.legalActions();
        std::vector<Event> options;
        if (pick(rng, 3) == 0) options.push_back(Fold{seat});
        if (l.check) options.push_back(Check{seat});
        if (l.call) options.push_back(Call{seat});
        const Chips to = l.minTo + static_cast<Chips>(pick(rng, static_cast<std::uint64_t>(l.maxTo - l.minTo + 1)));
        if (l.bet) options.push_back(Bet{seat, to});
        if (l.raise) options.push_back(Raise{seat, to});
        if (l.allIn && pick(rng, 4) == 0) options.push_back(AllIn{seat});
        if (l.straddle) {
            options.push_back(Straddle{seat, std::min(s.config.stakes.straddle, s.seat(seat).stack)});
        }
        if (options.empty()) {
            options.push_back(Fold{seat});
        }
        return options[pick(rng, options.size())];
    }
    if (s.bettingClosed && s.street != Street::River && s.street != Street::Showdown) {
        Board b;
        const int count = s.street == Street::Preflop ? 3 : 1;
        for (int i = 0; i < count; ++i) {
            b.cards.push_back(randomUnusedCard(rng, used));
        }
        return b;
    }
    if (s.street == Street::Showdown) {
        return randomShowdownEvent(s, rng);
    }
    return std::nullopt;
}

struct RandomHand {
    TableState table;
    std::vector<Event> events;
    std::vector<HandState> states;  // states[i] is the state after events[i]
    HandState final;
};

RandomHand playRandomHand(Rng& rng, const TableState& table) {
    RandomHand h;
    h.table = table;
    HandState s = startHand(h.table);
    Chips chips = totalChips(s);
    for (int guard = 0; guard < 600; ++guard) {
        const auto e = randomEvent(s, rng);
        if (!e) {
            break;
        }
        const HandState before = s;
        const auto err = applyEvent(s, *e);
        INFO("event " << h.events.size() << ": " << describe(*e));
        REQUIRE_FALSE(err.has_value());  // legalActions() and applyEvent() must agree
        chips += chipsBroughtIn(before, *e);
        REQUIRE(totalChips(s) == chips);  // chips are conserved
        h.events.push_back(*e);
        h.states.push_back(s);
    }
    REQUIRE(s.complete);  // every hand ends with all pots awarded
    Chips paid = 0;
    for (const Payout& p : s.payouts) {
        paid += p.amount;
    }
    REQUIRE(paid == s.finalPot);
    h.final = s;
    return h;
}

RandomHand playRandomHand(Rng& rng) { return playRandomHand(rng, randomTable(rng)); }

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
