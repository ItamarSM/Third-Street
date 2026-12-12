#pragma once

// Random legal hands for property tests (seeded, so any failure can be reproduced). The
// generator mixes in table events (sit down, stand up, rebuy) and plays every hand to the end,
// including showdowns and AwardPot.

#include <catch2/catch_test_macros.hpp>

#include <random>
#include <vector>

#include "golden.h"

namespace poker::testing {

using Rng = std::mt19937_64;

inline std::uint64_t pick(Rng& rng, std::uint64_t n) { return rng() % n; }
inline int pickInt(Rng& rng, int n) { return static_cast<int>(pick(rng, static_cast<std::uint64_t>(n))); }

inline TableState randomTable(Rng& rng) {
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

inline Card randomUnusedCard(Rng& rng, CardSet& used) {
    const std::vector<Card> free = (CardSet::all() - used).toVector();
    const Card c = free[pick(rng, free.size())];
    used.insert(c);
    return c;
}

inline std::optional<Event> randomTableEvent(const HandState& s, Rng& rng) {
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
    switch (pick(rng, 5)) {
        case 3:
        case 4: {
            // Sit out, or come back (now and then waiting for the big blind), M9.
            if (occupied.empty()) break;
            const int seat = occupied[pick(rng, occupied.size())];
            const SeatState& me = s.seat(seat);
            const SeatStatus after = me.pendingStatus.value_or(me.status);
            if (after == SeatStatus::SittingOut) return SitIn{seat, pick(rng, 3) == 0};
            if (after == SeatStatus::Active) return SitOut{seat};
            return SitIn{seat, false};  // waiting for the big blind: come back without waiting
        }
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

inline std::optional<Event> randomShowdownEvent(const HandState& s, Rng& rng) {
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
inline std::optional<Event> randomEvent(const HandState& s, Rng& rng) {
    if (s.complete) {
        return std::nullopt;
    }
    const auto posts = s.requiredPosts();
    if (s.started && pick(rng, 30) == 0) {
        if (auto e = randomTableEvent(s, rng)) {
            return e;
        }
    }
    if (!posts.empty() && s.started && pick(rng, 12) == 0) {
        // A dead post by hand (M9) by a seat dealt in, leaving it some chips.
        std::vector<int> dealt;
        for (int i = 0; i < s.config.seatCount; ++i) {
            if (s.seat(i).dealtIn && !s.seat(i).folded && s.seat(i).stack > 1) dealt.push_back(i);
        }
        if (!dealt.empty()) {
            const int seat = dealt[pick(rng, dealt.size())];
            return PostDead{seat, 1 + static_cast<Chips>(pick(rng, static_cast<std::uint64_t>(std::min<Chips>(3, s.seat(seat).stack - 1))))};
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

inline RandomHand playRandomHand(Rng& rng, const TableState& table) {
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

inline RandomHand playRandomHand(Rng& rng) { return playRandomHand(rng, randomTable(rng)); }

}  // namespace poker::testing
