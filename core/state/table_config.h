#pragma once

#include <optional>
#include <string>

#include "core/state/chips.h"

namespace poker {

inline constexpr int kMinSeats = 2;
inline constexpr int kMaxSeats = 9;

struct Stakes {
    Chips smallBlind = 0;  // 0 means no small blind
    Chips bigBlind = 0;
    Chips ante = 0;      // per player, 0 means no ante
    Chips straddle = 0;  // UTG straddle amount, 0 means straddles are not allowed

    friend bool operator==(const Stakes&, const Stakes&) = default;
};

// Saved per session and reused every hand. Seats are numbered 0..seatCount-1 in code and
// shown 1-based to the user (messages say "seat 1" for index 0).
struct TableConfig {
    Stakes stakes;
    int seatCount = 0;
    int heroSeat = 0;

    friend bool operator==(const TableConfig&, const TableConfig&) = default;
};

// Returns a description of the first problem, or nullopt if the config is usable.
std::optional<std::string> validate(const TableConfig& config);

}  // namespace poker
