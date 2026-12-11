#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>

#include "core/state/events.h"
#include "core/state/hand_state.h"
#include "core/state/table_state.h"

namespace poker {

struct Conflict {
    std::optional<std::size_t> eventIndex;  // nullopt: the table setup itself is invalid
    std::string reason;
    friend bool operator==(const Conflict&, const Conflict&) = default;
};

struct ReplayResult {
    HandState state;             // after the last event that applied
    std::size_t applied = 0;     // events applied, in order, before any conflict
    std::optional<Conflict> conflict;  // the first illegal event; later events are not applied
};

// Recomputes the hand from the table and its events. Pure and deterministic: the same input
// always gives the same result.
ReplayResult replay(const TableState& table, std::span<const Event> events);

}  // namespace poker
