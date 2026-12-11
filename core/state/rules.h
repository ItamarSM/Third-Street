#pragma once

#include <optional>
#include <string>

#include "core/state/events.h"
#include "core/state/hand_state.h"
#include "core/state/table_state.h"

namespace poker {

// Initial state of a hand from the table. Precondition: validate(table) returned nullopt.
// Seats that are Active with chips are dealt in; the small and big blind are the next dealt-in
// seats after the button (heads-up, the button is the small blind).
HandState startHand(const TableState& table);

// Applies one event. On success returns nullopt and updates `state`. If the event is illegal,
// returns the reason and leaves `state` unchanged.
std::optional<std::string> applyEvent(HandState& state, const Event& event);

// Reopening rule (TDA rule 47): a seat that has already acted on this street may raise again
// only if the bet has gone up by at least one full raise since it last acted. Several short
// all-ins that together reach a full raise count. A seat that has not acted yet may always
// raise. This is the only place the rule lives, so another rule can be swapped in here.
bool bettingReopenedFor(const HandState& state, int seat);

// True if the seat may bet or raise now: the reopening rule allows it and at least one other
// player could still call.
bool raisingAllowed(const HandState& state, int seat);

}  // namespace poker
