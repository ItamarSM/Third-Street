#pragma once

#include <optional>
#include <span>
#include <vector>

#include "core/equity/range.h"
#include "core/state/events.h"
#include "core/state/table_state.h"
#include "core/strategy/strategy_table.h"

namespace poker {

struct OpponentRange {
    int seat;
    Range range;
    // True when the range comes from the strategy table: every voluntary preflop action this
    // opponent took was found in the table. False means the "random" fallback (any two cards).
    bool fromStrategy;
    std::optional<StrategySource> source;  // the table's source when fromStrategy
};

// The estimated range of every opponent still in the hand (dealt in, not folded), in seat
// order, as of the end of `events`. M6 rule (M6b will replace it):
//   - Preflop, each voluntary action an opponent takes (call, raise, all-in, check) multiplies
//     each combo's weight by how often the strategy table takes that action with that combo in
//     that spot (players dealt in, position, starting effective stack, history before the
//     action). A raise matches the table's raises of any size; an all-in that raises matches
//     raises and all-ins; one that only calls matches calls.
//   - If any of the opponent's actions is not in the table, there is no table, the opponent has
//     not acted yet, or the weights all come out 0, the opponent gets the "random" fallback.
//   - Nothing narrows ranges after the flop yet.
// Known cards are not removed here; computeEquity does that.
std::vector<OpponentRange> estimateOpponentRanges(const TableState& table, std::span<const Event> events,
                                                  int heroSeat, const StrategyTable* strategy);

}  // namespace poker
