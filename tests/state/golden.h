#pragma once

// Golden-hand helpers: a hand is a list of steps, each an event plus the state expected
// right after it (only the fields that are set are checked).

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "core/cards/card.h"
#include "core/state/events.h"
#include "core/state/hand_state.h"
#include "core/state/replay.h"
#include "core/state/rules.h"
#include "core/state/table_state.h"

namespace poker::testing {

inline constexpr int kNobody = -1;

struct Expect {
    std::optional<Street> street;
    std::optional<int> toAct;  // kNobody when no one is to act
    std::optional<Chips> pot;
    std::optional<std::vector<Chips>> stacks;  // one per seat
    std::optional<std::string> legal;          // describe(LegalActions)
    std::optional<bool> complete;
    std::optional<std::string> error;  // the event must be rejected with a reason containing this
};

struct Step {
    Event event;
    Expect expect;
};

// A table with `stacks.size()` seats, all Active with the given stacks (0 = empty seat).
inline TableState makeTable(std::vector<Chips> stacks, int button, Stakes stakes,
                            int heroSeat = 0) {
    TableState t;
    t.config.stakes = stakes;
    t.config.seatCount = static_cast<int>(stacks.size());
    t.config.heroSeat = heroSeat;
    t.button = button;
    for (std::size_t i = 0; i < stacks.size(); ++i) {
        if (stacks[i] > 0) {
            t.seats[i].name = "P" + std::to_string(i + 1);
            t.seats[i].stack = stacks[i];
            t.seats[i].status = SeatStatus::Active;
        }
    }
    return t;
}

inline Card card(const char* text) {
    const auto c = parseCard(text);
    REQUIRE(c.has_value());
    return *c;
}

inline Board board(const char* text) {
    const auto cards = parseCards(text);
    REQUIRE(cards.has_value());
    return Board{*cards};
}

inline void checkExpect(const HandState& s, const Expect& e) {
    if (e.street) CHECK(toString(s.street) == toString(*e.street));
    if (e.toAct) CHECK(s.toAct.value_or(kNobody) == *e.toAct);
    if (e.pot) CHECK(s.pot() == *e.pot);
    if (e.legal) CHECK(describe(s.legalActions()) == *e.legal);
    if (e.complete) CHECK(s.complete == *e.complete);
    if (e.stacks) {
        std::vector<Chips> actual;
        for (int i = 0; i < s.config.seatCount; ++i) {
            actual.push_back(s.seat(i).stack);
        }
        CHECK(actual == *e.stacks);
    }
}

inline Chips totalChips(const HandState& s) {
    Chips total = s.pot();
    for (int i = 0; i < s.config.seatCount; ++i) {
        total += s.seat(i).stack;
    }
    return total;
}

// Chips an accepted event brings to (+) or takes from (-) the hand: a new player's stack, a
// rebuy or add-on before the first post, or a stand-up before the first post.
inline Chips chipsBroughtIn(const HandState& before, const Event& e) {
    if (const auto* sit = std::get_if<SitDown>(&e)) return sit->stack;
    if (!before.started) {
        if (const auto* r = std::get_if<Rebuy>(&e)) return r->amount;
        if (const auto* a = std::get_if<AddOn>(&e)) return a->amount;
        if (const auto* up = std::get_if<StandUp>(&e)) return -before.seat(up->seat).stack;
    }
    return 0;
}

// Applies each step and checks it. Rejected steps are left out of the event list. At the end,
// replaying the accepted events must give exactly the state built step by step.
inline HandState runGolden(const TableState& table, const std::vector<Step>& steps) {
    REQUIRE_FALSE(validate(table).has_value());
    HandState state = startHand(table);
    Chips chips = totalChips(state);
    std::vector<Event> accepted;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const Step& step = steps[i];
        INFO("step " << i << ": " << describe(step.event));
        const HandState before = state;
        const auto err = applyEvent(state, step.event);
        if (step.expect.error) {
            REQUIRE(err.has_value());
            INFO("reason: " << *err);
            CHECK(err->find(*step.expect.error) != std::string::npos);
            CHECK(state == before);
        } else {
            INFO("reason: " << err.value_or(""));
            REQUIRE_FALSE(err.has_value());
            accepted.push_back(step.event);
            chips += chipsBroughtIn(before, step.event);
        }
        checkExpect(state, step.expect);
        CHECK(totalChips(state) == chips);
    }
    const ReplayResult replayed = replay(table, accepted);
    CHECK_FALSE(replayed.conflict.has_value());
    CHECK(replayed.applied == accepted.size());
    CHECK(replayed.state == state);
    return state;
}

}  // namespace poker::testing
