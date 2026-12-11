#include "core/state/replay.h"

#include "core/state/rules.h"

namespace poker {

namespace {

bool isPost(const Event& e) {
    return std::holds_alternative<PostBlind>(e) || std::holds_alternative<Ante>(e) ||
           std::holds_alternative<Straddle>(e);
}

// Candidate replacements for an illegal event, in the order they are tried.
std::vector<Event> fixesFor(const HandState& s, const Event& e) {
    std::vector<Event> out;
    const auto overStack = [&](int seat, Chips to) {
        return seat >= 0 && seat < s.config.seatCount &&
               to > s.seat(seat).streetCommitted + s.seat(seat).stack;
    };
    if (const auto* call = std::get_if<Call>(&e)) {
        if (call->seat >= 0 && call->seat < s.config.seatCount && s.amountToCall(call->seat) == 0) {
            out.emplace_back(Check{call->seat});
        }
    } else if (const auto* bet = std::get_if<Bet>(&e)) {
        if (overStack(bet->seat, bet->to)) {
            out.emplace_back(AllIn{bet->seat});
        } else if (s.currentBet > 0) {
            out.emplace_back(Raise{bet->seat, bet->to});
        }
    } else if (const auto* raise = std::get_if<Raise>(&e)) {
        if (overStack(raise->seat, raise->to)) {
            out.emplace_back(AllIn{raise->seat});
        } else if (s.currentBet == 0) {
            out.emplace_back(Bet{raise->seat, raise->to});
        }
    }
    return out;
}

}  // namespace

ReplayResult replay(const TableState& table, std::span<const Event> events, ReplayOptions options) {
    ReplayResult result;
    result.events.assign(events.begin(), events.end());
    if (auto err = validate(table)) {
        result.state.config = table.config;
        result.conflict = Conflict{std::nullopt, *err};
        return result;
    }

    // Setup corrections: the latest SetButton / SetBlinds whose seats are on the table.
    const auto onTable = [&](int seat) { return seat >= 0 && seat < table.config.seatCount; };
    SetupOverrides overrides;
    std::size_t buttonIndex = 0;
    std::size_t blindsIndex = 0;
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (const auto* b = std::get_if<SetButton>(&events[i]); b && onTable(b->seat)) {
            overrides.button = b->seat;
            buttonIndex = i;
        } else if (const auto* bl = std::get_if<SetBlinds>(&events[i]);
                   bl && onTable(bl->bigBlindSeat) &&
                   (bl->smallBlindSeat == -1 || onTable(bl->smallBlindSeat))) {
            overrides.blinds = BlindSeats{bl->smallBlindSeat, bl->bigBlindSeat};
            blindsIndex = i;
        }
    }

    result.state = startHand(table, overrides);
    for (std::size_t i = 0; i < events.size(); ++i) {
        const Event& event = result.events[i];
        auto err = applyEvent(result.state, event);
        if (err && options.autoFix) {
            for (const Event& fix : fixesFor(result.state, event)) {
                if (!applyEvent(result.state, fix)) {
                    result.adjustments.push_back({i, event, fix});
                    result.events[i] = fix;
                    err.reset();
                    break;
                }
            }
        }
        if (err) {
            std::size_t index = i;
            const auto& setup = result.state.setupProblem;
            if (isPost(event) && !result.state.started && setup) {
                if (setup->source == SetupProblem::Source::Button && overrides.button) {
                    index = buttonIndex;
                } else if (setup->source == SetupProblem::Source::Blinds && overrides.blinds) {
                    index = blindsIndex;
                }
            }
            result.conflict = Conflict{index, describe(result.events[index]) + ": " + *err};
            return result;
        }
        ++result.applied;
    }
    return result;
}

}  // namespace poker
