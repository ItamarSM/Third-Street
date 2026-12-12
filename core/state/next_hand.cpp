#include "core/state/next_hand.h"

namespace poker {

std::optional<TableState> startNextHand(const HandState& hand) {
    if (!hand.complete) {
        return std::nullopt;
    }
    const int n = hand.config.seatCount;
    TableState next;
    next.config = hand.config;

    for (int i = 0; i < n; ++i) {
        const SeatState& s = hand.seat(i);
        Seat& out = next.seats[static_cast<std::size_t>(i)];
        if (s.status == SeatStatus::Empty || s.leaving) {
            continue;
        }
        out.name = s.name;
        out.stack = s.stack + s.pendingChips;
        out.status = s.pendingStatus.value_or(s.dealtIn ? SeatStatus::Active : s.status);
        // The missed-blind hint stays until the player is dealt in again.
        out.missedBlind = s.missedBlind && !s.dealtIn;
    }

    // Blinds passed over sitting-out seats from the button up to the big blind.
    if (hand.bigBlindSeat >= 0) {
        for (int i = (hand.button + 1) % n;; i = (i + 1) % n) {
            Seat& seat = next.seats[static_cast<std::size_t>(i)];
            if (hand.seat(i).status == SeatStatus::SittingOut && !hand.seat(i).dealtIn && !seat.name.empty()) {
                seat.missedBlind = true;
            }
            if (i == hand.bigBlindSeat || i == hand.button) {
                break;
            }
        }
    }

    // Pending moves, applied to the new table (targets were checked free when requested).
    for (int i = 0; i < n; ++i) {
        const int to = hand.seat(i).pendingMoveTo;
        if (to >= 0 && !hand.seat(i).leaving) {
            std::swap(next.seats[static_cast<std::size_t>(i)], next.seats[static_cast<std::size_t>(to)]);
        }
    }

    next.button = hand.button;
    for (int step = 1; step <= n; ++step) {
        const int i = (hand.button + step) % n;
        const Seat& seat = next.seats[static_cast<std::size_t>(i)];
        if (seat.status == SeatStatus::Active && seat.stack > 0) {
            next.button = i;
            break;
        }
    }
    return next;
}

}  // namespace poker
