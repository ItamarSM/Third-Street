#include "app/logic/format.h"

#include <cctype>
#include <cmath>
#include <variant>

namespace poker::app {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};
template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

const char* suitSymbol(Suit suit) {
    switch (suit) {
        case Suit::Clubs: return "♣";
        case Suit::Diamonds: return "♦";
        case Suit::Hearts: return "♥";
        case Suit::Spades: return "♠";
    }
    return "?";
}

std::string winnersText(const HandState& s, const std::vector<int>& winners) {
    std::string out;
    for (std::size_t i = 0; i < winners.size(); ++i) {
        if (i > 0) out += i + 1 == winners.size() ? " and " : ", ";
        out += playerName(s, winners[i]);
    }
    return out;
}

}  // namespace

std::string formatChips(Chips amount) {
    const bool negative = amount < 0;
    std::string digits = std::to_string(negative ? -amount : amount);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<std::size_t>(i), ",");
    return (negative ? "-$" : "$") + digits;
}

std::string displayCard(Card card) { return std::string(1, toChar(card.rank())) + suitSymbol(card.suit()); }

std::string displayCards(std::span<const Card> cards) {
    std::string out;
    for (const Card c : cards) {
        if (!out.empty()) out += " ";
        out += displayCard(c);
    }
    return out;
}

bool isRed(Card card) { return card.suit() == Suit::Hearts || card.suit() == Suit::Diamonds; }

std::string sentenceCase(std::string_view text) {
    std::string out(text);
    if (!out.empty()) out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

std::string streetName(Street street) {
    switch (street) {
        case Street::Preflop: return "Preflop";
        case Street::Flop: return "Flop";
        case Street::Turn: return "Turn";
        case Street::River: return "River";
        case Street::Showdown: return "Showdown";
    }
    return "";
}

std::string playerName(const HandState& state, int seat) {
    if (seat == state.config.heroSeat) return "You";
    const std::string& name = state.seat(seat).name;
    return name.empty() ? "Seat " + std::to_string(seat + 1) : name;
}

std::string eventLabel(const HandState& before, const Event& event) {
    const auto name = [&](int seat) { return playerName(before, seat); };
    const auto verb = [&](int seat, const char* youForm, const char* otherForm) {
        return name(seat) + " " + (seat == before.config.heroSeat ? youForm : otherForm);
    };
    return std::visit(
        Overloaded{
            [&](const PostBlind& e) { return verb(e.seat, "post ", "posts ") + formatChips(e.amount); },
            [&](const Ante& e) { return verb(e.seat, "ante ", "antes ") + formatChips(e.amount); },
            [&](const Straddle& e) { return verb(e.seat, "straddle ", "straddles ") + formatChips(e.amount); },
            [&](const DealHero& e) { return "You dealt " + displayCard(e.first) + " " + displayCard(e.second); },
            [&](const Fold& e) { return verb(e.seat, "fold", "folds"); },
            [&](const Check& e) { return verb(e.seat, "check", "checks"); },
            [&](const Call& e) {
                const Chips amount = std::min(before.amountToCall(e.seat), before.seat(e.seat).stack);
                return verb(e.seat, "call ", "calls ") + formatChips(amount);
            },
            [&](const Bet& e) { return verb(e.seat, "bet ", "bets ") + formatChips(e.to); },
            [&](const Raise& e) { return verb(e.seat, "raise to ", "raises to ") + formatChips(e.to); },
            [&](const AllIn& e) {
                const SeatState& s = before.seat(e.seat);
                return verb(e.seat, "go all-in ", "goes all-in ") + formatChips(s.streetCommitted + s.stack);
            },
            [&](const Board& e) {
                const char* street = e.cards.size() == 3 ? "Flop " : before.board.size() == 3 ? "Turn " : "River ";
                return street + displayCards(e.cards);
            },
            [&](const Showdown& e) {
                return verb(e.seat, "show ", "shows ") + displayCard(e.first) + " " + displayCard(e.second);
            },
            [&](const AwardPot& e) {
                return std::string(e.pot == 0 ? "Main pot" : "Side pot " + std::to_string(e.pot)) + " to " +
                       winnersText(before, e.winners);
            },
            [&](const SitDown& e) {
                return e.name + " sits down in seat " + std::to_string(e.seat + 1) + " with " + formatChips(e.stack);
            },
            [&](const StandUp& e) { return verb(e.seat, "stand up", "stands up"); },
            [&](const SetButton& e) { return "Button to seat " + std::to_string(e.seat + 1); },
            [&](const SetBlinds& e) {
                const std::string sb =
                    e.smallBlindSeat < 0 ? "dead small blind" : "small blind seat " + std::to_string(e.smallBlindSeat + 1);
                return "Blinds: " + sb + ", big blind seat " + std::to_string(e.bigBlindSeat + 1);
            },
            [&](const MoveSeat& e) {
                return name(e.from) + " moves to seat " + std::to_string(e.to + 1);
            },
            [&](const Rebuy& e) { return verb(e.seat, "rebuy ", "rebuys ") + formatChips(e.amount); },
            [&](const AddOn& e) { return verb(e.seat, "add on ", "adds on ") + formatChips(e.amount); },
            [&](const PostDead& e) { return verb(e.seat, "post dead ", "posts dead ") + formatChips(e.amount); },
            [&](const SitOut& e) { return verb(e.seat, "sit out", "sits out"); },
            [&](const SitIn& e) {
                return verb(e.seat, "come back", "comes back") + std::string(e.waitForBigBlind ? ", waiting for the big blind" : "");
            },
        },
        event);
}

std::string seatActionLabel(const HandState& before, const Event& event) {
    return std::visit(
        Overloaded{
            [&](const PostBlind& e) { return "Posted " + formatChips(e.amount); },
            [&](const Ante& e) { return "Ante " + formatChips(e.amount); },
            [&](const Straddle& e) { return "Straddled " + formatChips(e.amount); },
            [&](const PostDead& e) { return "Dead " + formatChips(e.amount); },
            [&](const Fold&) { return std::string("Folded"); },
            [&](const Check&) { return std::string("Checked"); },
            [&](const Call& e) {
                return "Called " + formatChips(std::min(before.amountToCall(e.seat), before.seat(e.seat).stack));
            },
            [&](const Bet& e) { return "Bet " + formatChips(e.to); },
            [&](const Raise& e) { return "Raised to " + formatChips(e.to); },
            [&](const AllIn& e) {
                const SeatState& s = before.seat(e.seat);
                return "All-in " + formatChips(s.streetCommitted + s.stack);
            },
            [&](const auto&) { return std::string(); },
        },
        event);
}

std::string percent(double share) { return std::to_string(static_cast<int>(std::lround(share * 100.0))) + "%"; }

std::string adviceHeadline(const Advice& advice) {
    switch (advice.action) {
        case AdviceAction::Fold: return "Fold";
        case AdviceAction::Check: return "Check";
        case AdviceAction::Call: return "Call " + formatChips(advice.amount);
        case AdviceAction::Bet: return "Bet " + formatChips(advice.amount);
        case AdviceAction::Raise: return "Raise to " + formatChips(advice.amount);
        case AdviceAction::AllIn: return "All-in " + formatChips(advice.amount);
    }
    return "";
}

std::string adviceMix(const Advice& advice) {
    if (advice.mix.size() < 2) return "";
    std::string out = "Mix: ";
    for (std::size_t i = 0; i < advice.mix.size(); ++i) {
        if (i > 0) out += ", ";
        out += std::string(toString(advice.mix[i].action)) + " " + percent(advice.mix[i].frequency);
    }
    return out + ".";
}

}  // namespace poker::app
