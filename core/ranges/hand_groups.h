#pragma once

#include <array>
#include <optional>
#include <span>

#include "core/cards/card.h"
#include "core/equity/combo.h"
#include "core/ranges/range_data.h"

namespace poker {

// Board groups for every combo on a board of 3 to 5 cards, used to narrow ranges after the flop.
//
// A combo's made-hand percentile is the share of all other possible combos (those not using a
// board card) whose current best hand it beats, ties counting half. Its outs are the cards still
// to come that would give it a straight or flush (or better) it does not have yet, not counting
// cards that would give the board alone that hand; there are no outs on the river.
//
// Groups, checked in this order: strong_made (percentile >= the strong cut-off), medium_made,
// strong_draw (outs >= strong), weak_made, weak_draw (outs >= weak), air. Combos that use a board
// card get nullopt.
std::array<std::optional<HandGroup>, kComboCount> groupCombos(std::span<const Card> board,
                                                              const PostflopActionModel& model);

}  // namespace poker
