#pragma once

#include <cstddef>
#include <span>

#include "core/state/events.h"
#include "core/state/replay.h"
#include "core/state/table_state.h"

namespace poker {

// Changing a hand's event list. Every function replays the whole hand with automatic fixes on
// (see ReplayOptions) and returns the new list in result.events, adjustments included. Store
// that list as the hand's log. Later modules recompute from `firstChanged` (opponent stats,
// advice marked outdated).
struct EditResult {
    std::size_t firstChanged;
    ReplayResult result;
};

// Adds an event at the end. This is how the UI enters each new event.
EditResult appendEvent(const TableState& table, std::span<const Event> events, const Event& event);

// Removes the newest event.
// Precondition: events is not empty.
EditResult undoLast(const TableState& table, std::span<const Event> events);

// Precondition for these three: index < events.size() (index <= size for insert).
// Throws std::out_of_range otherwise.
EditResult replaceEvent(const TableState& table, std::span<const Event> events, std::size_t index,
                        const Event& event);
EditResult insertEvent(const TableState& table, std::span<const Event> events, std::size_t index,
                       const Event& event);
EditResult eraseEvent(const TableState& table, std::span<const Event> events, std::size_t index);

}  // namespace poker
