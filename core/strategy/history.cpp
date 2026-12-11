#include "core/strategy/history.h"

#include "core/state/replay.h"
#include "core/state/rules.h"

namespace poker {

namespace {

std::string raiseLabel(int raises) {
    switch (raises) {
        case 1: return "open";
        case 2: return "3bet";
        case 3: return "4bet";
        default: return "5bet";
    }
}

}  // namespace

std::string preflopHistory(const TableState& table, std::span<const Event> events) {
    return preflopHistory(table, events, events.size());
}

std::string preflopHistory(const TableState& table, std::span<const Event> events, std::size_t upTo) {
    const ReplayResult full = replay(table, events);
    if (full.conflict && !full.conflict->eventIndex) {
        return "-";  // the table itself is invalid
    }
    HandState s = startHand(table, full.state.overrides);
    std::string key;
    int raises = 0;
    for (const Event& event : events.first(std::min(upTo, events.size()))) {
        if (std::holds_alternative<Board>(event)) {
            break;
        }
        std::string action;
        int seat = -1;
        if (const auto* e = std::get_if<Call>(&event)) {
            seat = e->seat;
            action = raises == 0 ? "limp" : "call";
        } else if (const auto* e = std::get_if<Bet>(&event)) {
            seat = e->seat;
            action = raiseLabel(++raises);
        } else if (const auto* e = std::get_if<Raise>(&event)) {
            seat = e->seat;
            action = raiseLabel(++raises);
        } else if (const auto* e = std::get_if<AllIn>(&event)) {
            seat = e->seat;
            if (seat >= 0 && seat < s.config.seatCount) {
                const SeatState& me = s.seat(seat);
                const bool raisesTheBet = me.streetCommitted + me.stack > s.currentBet;
                action = raisesTheBet ? raiseLabel(++raises) : (raises == 0 ? "limp" : "call");
            }
        }
        if (applyEvent(s, event)) {
            break;  // illegal from here on
        }
        if (!action.empty()) {
            const auto& position = full.state.seat(seat).position;
            if (!key.empty()) {
                key += ' ';
            }
            key += (position ? std::string(toString(*position)) : seatLabel(seat)) + ":" + action;
        }
    }
    return key.empty() ? "-" : key;
}

}  // namespace poker
