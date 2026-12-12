#pragma once

#include <span>
#include <string>
#include <vector>

#include "core/state/events.h"
#include "core/state/table_state.h"

namespace poker {

// The preflop action so far, as a strategy-table history key.
//
// "-" when nobody has entered the pot. Otherwise "<position>:<action>" for each voluntary
// preflop action in order, separated by spaces, e.g. "UTG:open CO:call BTN:3bet". Folds and
// checks are left out; blinds, antes and straddles are posts, not actions. Actions:
//   limp   a call while nobody has raised
//   open   the first raise
//   3bet, 4bet, 5bet   later raises (5bet for every raise after the fourth)
//   call   a call of a raise
// An all-in counts by what it does: a call, or a raise (even a short one).
// Bet sizes are not part of this key; format 2 tables match on preflopSteps() instead.
//
// The events are replayed like replay() does (SetButton / SetBlinds corrections included).
// The key stops at the first Board event, or at the first illegal event.
std::string preflopHistory(const TableState& table, std::span<const Event> events);

// The key just before event `upTo` (only events [0, upTo) count), with SetButton / SetBlinds
// corrections taken from the whole list, as replay() applies them to the whole hand.
std::string preflopHistory(const TableState& table, std::span<const Event> events, std::size_t upTo);

// The same voluntary preflop actions with their sizes, for strategy tables of format 2 (see
// strategy_table.h), which match bet sizes to the nearest size in their tree.
struct HistoryStep {
    enum class Kind : std::uint8_t { Limp, Call, Raise, AllIn };
    std::string position;  // "BTN", or "Seat N" when the seat has no position
    Kind kind;
    int raiseLevel = 0;  // Raise and AllIn that raise: 1 = open, 2 = 3bet, ...; 0 otherwise
    double toBB = 0.0;   // Raise and AllIn: the raise-to total in big blinds
    friend bool operator==(const HistoryStep&, const HistoryStep&) = default;
};
// An all-in that only calls is a Call; an all-in that raises (even a short one) is AllIn.
std::vector<HistoryStep> preflopSteps(const TableState& table, std::span<const Event> events);
std::vector<HistoryStep> preflopSteps(const TableState& table, std::span<const Event> events, std::size_t upTo);

}  // namespace poker
