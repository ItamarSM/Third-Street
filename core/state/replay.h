#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/state/events.h"
#include "core/state/hand_state.h"
#include "core/state/table_state.h"

namespace poker {

struct Conflict {
    std::optional<std::size_t> eventIndex;  // nullopt: the table setup itself is invalid
    std::string reason;
    friend bool operator==(const Conflict&, const Conflict&) = default;
};

// An event replay changed to fit the corrected hand (only with ReplayOptions::autoFix).
struct Adjustment {
    std::size_t eventIndex;
    Event original;
    Event adjusted;
    friend bool operator==(const Adjustment&, const Adjustment&) = default;
};

struct ReplayOptions {
    // When an event is illegal, try these fixes before reporting a conflict:
    //   Call with nothing to call       -> Check
    //   Bet when there is already a bet -> Raise to the same total
    //   Raise when there is no bet      -> Bet to the same total
    //   Bet or raise above the stack    -> AllIn
    // A Check that now faces a bet is never turned into a call; it is reported.
    bool autoFix = false;
};

struct ReplayResult {
    HandState state;                   // after the last event that applied
    std::size_t applied = 0;           // events applied, in order, before any conflict
    std::optional<Conflict> conflict;  // the first illegal event; later events are not applied
    std::vector<Event> events;         // the event list with adjustments made
    std::vector<Adjustment> adjustments;
};

// Recomputes the hand from the table and its events. Pure and deterministic: the same input
// always gives the same result.
//
// The latest SetButton and the latest SetBlinds in the list correct the hand's setup from the
// start, wherever they appear, and every event is revalidated against the corrected setup.
// If the setup itself is wrong when the first blind or ante is posted, the conflict is
// reported at the SetButton or SetBlinds event that caused it.
ReplayResult replay(const TableState& table, std::span<const Event> events,
                    ReplayOptions options = {});

}  // namespace poker
