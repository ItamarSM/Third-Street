#include "core/state/events.h"

#include "core/state/table_state.h"

namespace poker {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

}  // namespace

std::optional<int> seatOf(const Event& event) {
    return std::visit(
        Overloaded{
            [](const DealHero&) -> std::optional<int> { return std::nullopt; },
            [](const Board&) -> std::optional<int> { return std::nullopt; },
            [](const auto& e) -> std::optional<int> { return e.seat; },
        },
        event);
}

std::string describe(const Event& event) {
    return std::visit(
        Overloaded{
            [](const PostBlind& e) {
                return seatLabel(e.seat) + " posts blind " + std::to_string(e.amount);
            },
            [](const Ante& e) { return seatLabel(e.seat) + " posts ante " + std::to_string(e.amount); },
            [](const Straddle& e) {
                return seatLabel(e.seat) + " straddles " + std::to_string(e.amount);
            },
            [](const DealHero& e) {
                return "hero is dealt " + toString(e.first) + " " + toString(e.second);
            },
            [](const Fold& e) { return seatLabel(e.seat) + " folds"; },
            [](const Check& e) { return seatLabel(e.seat) + " checks"; },
            [](const Call& e) { return seatLabel(e.seat) + " calls"; },
            [](const Bet& e) { return seatLabel(e.seat) + " bets " + std::to_string(e.to); },
            [](const Raise& e) { return seatLabel(e.seat) + " raises to " + std::to_string(e.to); },
            [](const AllIn& e) { return seatLabel(e.seat) + " goes all-in"; },
            [](const Board& e) {
                const char* street = e.cards.size() == 3 ? "flop " : "board ";
                return street + toString(e.cards);
            },
        },
        event);
}

}  // namespace poker
