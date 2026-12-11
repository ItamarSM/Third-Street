#pragma once

#include <optional>

#include "core/state/hand_state.h"
#include "core/state/table_state.h"

namespace poker {

// The table for the next hand, once this one is complete (nullopt before that):
//   - final stacks plus pending rebuys and add-ons;
//   - players who stood up leave; pending seat moves happen;
//   - players who joined by posting become Active; others keep their status;
//   - SittingOut seats that the blinds passed this hand (between the button and the big blind)
//     get missedBlind set;
//   - the button moves to the next seat clockwise with an Active player with chips.
// SetButton / SetBlinds corrections do not carry over; the button moves on from the seat that
// actually had it this hand.
std::optional<TableState> startNextHand(const HandState& hand);

}  // namespace poker
