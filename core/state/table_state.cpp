#include "core/state/table_state.h"

namespace poker {

std::string seatLabel(int seat) { return "seat " + std::to_string(seat + 1); }

std::optional<std::string> validate(const TableConfig& config) {
    const Stakes& s = config.stakes;
    if (config.seatCount < kMinSeats || config.seatCount > kMaxSeats) {
        return "seat count must be between 2 and 9";
    }
    if (config.heroSeat < 0 || config.heroSeat >= config.seatCount) {
        return "hero seat is outside the table";
    }
    if (s.bigBlind <= 0) {
        return "big blind must be positive";
    }
    if (s.smallBlind < 0 || s.smallBlind > s.bigBlind) {
        return "small blind must be between 0 and the big blind";
    }
    if (s.ante < 0) {
        return "ante cannot be negative";
    }
    if (s.straddle != 0 && s.straddle <= s.bigBlind) {
        return "straddle must be larger than the big blind";
    }
    return std::nullopt;
}

std::optional<std::string> validate(const TableState& table) {
    if (auto err = validate(table.config)) {
        return err;
    }
    const int n = table.config.seatCount;
    for (int i = n; i < kMaxSeats; ++i) {
        if (table.seats[static_cast<std::size_t>(i)].status != SeatStatus::Empty) {
            return seatLabel(i) + " is outside the table but not empty";
        }
    }
    int playing = 0;
    for (int i = 0; i < n; ++i) {
        const Seat& seat = table.seats[static_cast<std::size_t>(i)];
        if (seat.stack < 0) {
            return seatLabel(i) + " has a negative stack";
        }
        if (seat.status == SeatStatus::Active && seat.stack > 0) {
            ++playing;
        }
    }
    if (playing < 2) {
        return "at least two active players with chips are needed";
    }
    if (table.button < 0 || table.button >= n) {
        return "button is outside the table";
    }
    const Seat& button = table.seats[static_cast<std::size_t>(table.button)];
    if (button.status != SeatStatus::Active || button.stack <= 0) {
        return "the button must be on an active player with chips";
    }
    return std::nullopt;
}

}  // namespace poker
