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
            [](const AwardPot&) -> std::optional<int> { return std::nullopt; },
            [](const SetBlinds& e) -> std::optional<int> { return e.bigBlindSeat; },
            [](const MoveSeat& e) -> std::optional<int> { return e.from; },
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
            [](const Showdown& e) {
                return seatLabel(e.seat) + " shows " + toString(e.first) + " " + toString(e.second);
            },
            [](const AwardPot& e) {
                std::string out = "pot " + std::to_string(e.pot + 1) + " goes to";
                for (const int w : e.winners) {
                    out += " " + seatLabel(w);
                }
                return out;
            },
            [](const SitDown& e) {
                return e.name + " sits down in " + seatLabel(e.seat) + " with " +
                       std::to_string(e.stack);
            },
            [](const StandUp& e) { return seatLabel(e.seat) + " stands up"; },
            [](const SetButton& e) { return "button set to " + seatLabel(e.seat); },
            [](const SetBlinds& e) {
                const std::string sb =
                    e.smallBlindSeat < 0 ? "dead small blind" : "small blind " + seatLabel(e.smallBlindSeat);
                return "blinds set: " + sb + ", big blind " + seatLabel(e.bigBlindSeat);
            },
            [](const MoveSeat& e) {
                return seatLabel(e.from) + " moves to " + seatLabel(e.to);
            },
            [](const Rebuy& e) {
                return seatLabel(e.seat) + " rebuys " + std::to_string(e.amount);
            },
            [](const AddOn& e) {
                return seatLabel(e.seat) + " adds on " + std::to_string(e.amount);
            },
            [](const PostDead& e) { return seatLabel(e.seat) + " posts dead " + std::to_string(e.amount); },
            [](const SitOut& e) { return seatLabel(e.seat) + " sits out"; },
            [](const SitIn& e) {
                return seatLabel(e.seat) + (e.waitForBigBlind ? " comes back, waiting for the big blind" : " comes back");
            },
        },
        event);
}

bool isTableEvent(const Event& event) {
    return std::holds_alternative<SitDown>(event) || std::holds_alternative<StandUp>(event) ||
           std::holds_alternative<SetButton>(event) || std::holds_alternative<SetBlinds>(event) ||
           std::holds_alternative<MoveSeat>(event) || std::holds_alternative<Rebuy>(event) ||
           std::holds_alternative<AddOn>(event) || std::holds_alternative<SitOut>(event) ||
           std::holds_alternative<SitIn>(event);
}

}  // namespace poker
