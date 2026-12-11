#pragma once

#include <optional>
#include <string>

#include "core/state/events.h"
#include "core/state/hand_state.h"
#include "core/state/table_state.h"

namespace poker {

// Initial state of a hand from the table. Precondition: validate(table) returned nullopt.
// Seats that are Active with chips are dealt in; the small and big blind are the next dealt-in
// seats after the button (heads-up, the button is the small blind). `overrides` come from
// SetButton / SetBlinds events; replay() collects them (see replay.h).
HandState startHand(const TableState& table, const SetupOverrides& overrides = {});

// Applies one event. On success returns nullopt and updates `state`. If the event is illegal,
// returns the reason and leaves `state` unchanged.
//
// SetButton and SetBlinds are only checked here: they correct the hand's setup, which only
// replay() can do because it replays the hand from the start. Use replay() or the functions in
// edit.h, never applyEvent() alone, for hands that contain them.
std::optional<std::string> applyEvent(HandState& state, const Event& event);

// Reopening rule (TDA rule 47): a seat that has already acted on this street may raise again
// only if the bet has gone up by at least one full raise since it last acted. Several short
// all-ins that together reach a full raise count. A seat that has not acted yet may always
// raise. This is the only place the rule lives, so another rule can be swapped in here.
bool bettingReopenedFor(const HandState& state, int seat);

// True if the seat may bet or raise now: the reopening rule allows it and at least one other
// player could still call.
bool raisingAllowed(const HandState& state, int seat);

// Minimum raise increment after a straddle of `posted` chips. Rooms differ, so the rule lives
// only here. Rule used: a full straddle (posted == stakes.straddle) counts as a full raise
// whose size is the whole straddle, so the next raise must be to at least twice the straddle
// (straddle 4 at 1/2: the minimum raise is to 8). A straddle posted all-in for less than the
// full amount raises the bet to what was posted but is not a full raise, so the minimum
// increment stays the big blind.
Chips minRaiseIncrementAfterStraddle(const Stakes& stakes, Chips posted);

}  // namespace poker
