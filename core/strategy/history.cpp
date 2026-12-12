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

std::vector<HistoryStep> preflopSteps(const TableState& table, std::span<const Event> events) {
    return preflopSteps(table, events, events.size());
}

std::vector<HistoryStep> preflopSteps(const TableState& table, std::span<const Event> events, std::size_t upTo) {
    std::vector<HistoryStep> steps;
    const ReplayResult full = replay(table, events);
    if (full.conflict && !full.conflict->eventIndex) {
        return steps;  // the table itself is invalid
    }
    HandState s = startHand(table, full.state.overrides);
    const double bigBlind = s.config.stakes.bigBlind > 0 ? static_cast<double>(s.config.stakes.bigBlind) : 1.0;
    int raises = 0;
    for (const Event& event : events.first(std::min(upTo, events.size()))) {
        if (std::holds_alternative<Board>(event)) {
            break;
        }
        std::optional<HistoryStep> step;
        int seat = -1;
        const auto passive = [&] { return HistoryStep{{}, raises == 0 ? HistoryStep::Kind::Limp : HistoryStep::Kind::Call, 0, 0.0}; };
        if (const auto* e = std::get_if<Call>(&event)) {
            seat = e->seat;
            step = passive();
        } else if (const auto* e = std::get_if<Bet>(&event)) {
            seat = e->seat;
            step = HistoryStep{{}, HistoryStep::Kind::Raise, ++raises, static_cast<double>(e->to) / bigBlind};
        } else if (const auto* e = std::get_if<Raise>(&event)) {
            seat = e->seat;
            step = HistoryStep{{}, HistoryStep::Kind::Raise, ++raises, static_cast<double>(e->to) / bigBlind};
        } else if (const auto* e = std::get_if<AllIn>(&event)) {
            seat = e->seat;
            if (seat >= 0 && seat < s.config.seatCount) {
                const SeatState& me = s.seat(seat);
                const Chips to = me.streetCommitted + me.stack;
                step = to > s.currentBet ? HistoryStep{{}, HistoryStep::Kind::AllIn, ++raises, static_cast<double>(to) / bigBlind}
                                         : passive();
            }
        }
        if (applyEvent(s, event)) {
            break;  // illegal from here on
        }
        if (step) {
            const auto& position = full.state.seat(seat).position;
            step->position = position ? std::string(toString(*position)) : seatLabel(seat);
            steps.push_back(*step);
        }
    }
    return steps;
}

std::string preflopHistory(const TableState& table, std::span<const Event> events) {
    return preflopHistory(table, events, events.size());
}

std::string preflopHistory(const TableState& table, std::span<const Event> events, std::size_t upTo) {
    std::string key;
    for (const HistoryStep& step : preflopSteps(table, events, upTo)) {
        if (!key.empty()) key += ' ';
        key += step.position + ":";
        switch (step.kind) {
            case HistoryStep::Kind::Limp: key += "limp"; break;
            case HistoryStep::Kind::Call: key += "call"; break;
            case HistoryStep::Kind::Raise:
            case HistoryStep::Kind::AllIn: key += raiseLabel(step.raiseLevel); break;
        }
    }
    return key.empty() ? "-" : key;
}

}  // namespace poker
