#pragma once

#include <array>
#include <optional>
#include <string>

#include "core/state/chips.h"
#include "core/state/table_config.h"

namespace poker {

enum class SeatStatus : std::uint8_t { Empty, Active, SittingOut, WaitingForBB };

struct Seat {
    std::string name;
    Chips stack = 0;
    SeatStatus status = SeatStatus::Empty;

    friend bool operator==(const Seat&, const Seat&) = default;
};

// The table as it stands when a hand starts: config, who sits where with what stack, and
// the dealer button. A hand is replayed from this plus the hand's event list.
struct TableState {
    TableConfig config;
    std::array<Seat, kMaxSeats> seats{};
    int button = 0;

    friend bool operator==(const TableState&, const TableState&) = default;
};

// Seat label for messages, 1-based: seatLabel(0) == "seat 1".
std::string seatLabel(int seat);

// Returns a description of the first problem, or nullopt if a hand can start.
std::optional<std::string> validate(const TableState& table);

}  // namespace poker
