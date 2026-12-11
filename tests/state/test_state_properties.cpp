// Property tests on random legal hands (seeded, so any failure can be reproduced).

#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

#include "golden.h"

using namespace poker;
using namespace poker::testing;

namespace {

using Rng = std::mt19937_64;

std::uint64_t pick(Rng& rng, std::uint64_t n) { return rng() % n; }

TableState randomTable(Rng& rng) {
    const Stakes options[] = {
        {.smallBlind = 1, .bigBlind = 2},
        {.smallBlind = 1, .bigBlind = 2, .ante = 1},
        {.smallBlind = 1, .bigBlind = 2, .straddle = 4},
        {.smallBlind = 5, .bigBlind = 10, .ante = 2, .straddle = 20},
        {.smallBlind = 0, .bigBlind = 2},
    };
    while (true) {
        const int n = 2 + static_cast<int>(pick(rng, 8));
        std::vector<Chips> stacks;
        for (int i = 0; i < n; ++i) {
            const bool empty = pick(rng, 5) == 0;
            const bool shortStack = pick(rng, 4) == 0;
            stacks.push_back(empty ? 0 : 1 + static_cast<Chips>(pick(rng, shortStack ? 25 : 400)));
        }
        TableState t = makeTable(stacks, static_cast<int>(pick(rng, static_cast<std::uint64_t>(n))),
                                 options[pick(rng, std::size(options))],
                                 static_cast<int>(pick(rng, static_cast<std::uint64_t>(n))));
        for (int i = 0; i < n; ++i) {
            if (t.seats[static_cast<std::size_t>(i)].status == SeatStatus::Active &&
                pick(rng, 10) == 0) {
                t.seats[static_cast<std::size_t>(i)].status = SeatStatus::SittingOut;
            }
        }
        if (!validate(t)) {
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

// The next event of a random legal hand, or nullopt when the hand needs nothing more.
std::optional<Event> randomEvent(const HandState& s, Rng& rng) {
    const auto posts = s.requiredPosts();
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
    if (!s.complete && s.bettingClosed && s.street != Street::River && s.street != Street::Showdown) {
        Board b;
        const int count = s.street == Street::Preflop ? 3 : 1;
        for (int i = 0; i < count; ++i) {
            b.cards.push_back(randomUnusedCard(rng, used));
        }
        return b;
    }
    return std::nullopt;
}

struct RandomHand {
    TableState table;
    std::vector<Event> events;
    std::vector<HandState> states;  // states[i] is the state after events[i]
};

RandomHand playRandomHand(Rng& rng) {
    RandomHand h;
    h.table = randomTable(rng);
    HandState s = startHand(h.table);
    const Chips chips = totalChips(s);
    for (int guard = 0; guard < 500; ++guard) {
        const auto e = randomEvent(s, rng);
        if (!e) {
            break;
        }
        const auto err = applyEvent(s, *e);
        INFO("event " << h.events.size() << ": " << describe(*e));
        REQUIRE_FALSE(err.has_value());  // legalActions() and applyEvent() must agree
        REQUIRE(totalChips(s) == chips);  // chips are conserved
        h.events.push_back(*e);
        h.states.push_back(s);
    }
    // Every hand ends with the pot awarded or the board complete and betting over.
    REQUIRE((s.complete || s.street == Street::Showdown));
    return h;
}

}  // namespace

TEST_CASE("replaying the same events always gives the same state", "[state][property]") {
    Rng rng(20261211);
    for (int hand = 0; hand < 2000; ++hand) {
        INFO("hand " << hand);
        const RandomHand h = playRandomHand(rng);
        const ReplayResult a = replay(h.table, h.events);
        const ReplayResult b = replay(h.table, h.events);
        REQUIRE_FALSE(a.conflict.has_value());
        CHECK(a.applied == h.events.size());
        CHECK(a.state == b.state);
        if (!h.states.empty()) {
            CHECK(a.state == h.states.back());
        }
    }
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
