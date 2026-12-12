#include "app/logic/event_text.h"

#include <algorithm>
#include <cctype>
#include <variant>

#include "core/cards/card.h"
#include "core/util/text.h"

namespace poker::app {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};
template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

const FieldSpec kSeat{"seat", "Seat"};
const FieldSpec kAmount{"amount", "Amount ($)"};

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string trim(std::string_view s) {
    const auto b = s.find_first_not_of(" \t");
    if (b == std::string_view::npos) return "";
    const auto e = s.find_last_not_of(" \t");
    return std::string(s.substr(b, e - b + 1));
}

std::string seatText(int seat) { return std::to_string(seat + 1); }

std::string cardsText(std::span<const Card> cards) { return toString(cards); }

// Reads a field; fills `error` (once) when it is missing or malformed.
struct Reader {
    const Draft& draft;
    std::string error;

    std::string text(const std::string& key) const {
        const auto it = draft.find(key);
        return it == draft.end() ? "" : trim(it->second);
    }
    void fail(std::string message) {
        if (error.empty()) error = std::move(message);
    }
    int seat(const std::string& key, const std::string& what, int lowest = 1) {
        const auto value = parseInt(text(key));
        if (!value || *value < lowest || *value > 9) {
            fail(what + " must be a number from " + std::to_string(lowest) + " to 9.");
            return 0;
        }
        return static_cast<int>(*value) - 1;
    }
    Chips amount(const std::string& what) {
        const std::string t = text("amount");
        const auto value = parseInt(t);
        if (!value || *value <= 0) {
            fail(what + " must be a whole number above 0.");
            return 0;
        }
        return static_cast<Chips>(*value);
    }
    std::vector<Card> cards(std::size_t lowest, std::size_t highest) {
        const auto parsed = parseCards(text("cards"));
        if (!parsed || parsed->size() < lowest || parsed->size() > highest) {
            fail(lowest == highest ? "Enter " + std::to_string(lowest) + " cards, for example \"Ah Kd\"."
                                   : "Enter 3 cards for the flop, or 1 for the turn or river.");
            return {};
        }
        return *parsed;
    }
};

}  // namespace

const std::vector<EventKind>& eventKinds() {
    static const std::vector<EventKind> kinds{
        {"fold", "Fold", {kSeat}},
        {"check", "Check", {kSeat}},
        {"call", "Call", {kSeat}},
        {"bet", "Bet", {kSeat, {"amount", "Bet to ($)"}}},
        {"raise", "Raise", {kSeat, {"amount", "Raise to ($)"}}},
        {"allin", "All-in", {kSeat}},
        {"post", "Post blind", {kSeat, kAmount}},
        {"ante", "Ante", {kSeat, kAmount}},
        {"straddle", "Straddle", {kSeat, kAmount}},
        {"hero", "Your cards", {{"cards", "Cards (for example Ah Kd)"}}},
        {"board", "Board cards", {{"cards", "Cards (3 for the flop, else 1)"}}},
        {"show", "Show cards", {kSeat, {"cards", "Cards (for example Jh Jd)"}}},
        {"award", "Award pot", {{"pot", "Pot (1 = main pot)"}, {"winners", "Winner seats (for example 4, or 4 6)"}}},
        {"sit", "Seat player", {kSeat, {"amount", "Stack ($)"}, {"name", "Name"}}},
        {"stand", "Stand up", {kSeat}},
        {"button", "Set dealer", {{"seat", "Button seat"}}},
        {"blinds", "Set blinds", {{"seat", "Small blind seat (0 = dead)"}, {"seat2", "Big blind seat"}}},
        {"move", "Move seat", {{"seat", "From seat"}, {"seat2", "To seat"}}},
        {"rebuy", "Rebuy", {kSeat, kAmount}},
        {"addon", "Add-on", {kSeat, kAmount}},
        {"dead", "Post dead", {kSeat, kAmount}},
        {"sitout", "Sit out", {kSeat}},
        {"back", "Back in", {kSeat, {"wait", "Type \"wait\" to wait for the big blind"}}},
    };
    return kinds;
}

const EventKind* findKind(std::string_view id) {
    std::string key = lower(id);
    if (key == "dealer") key = "button";
    if (key == "all-in") key = "allin";
    if (key == "add-on") key = "addon";
    if (key == "sit-out") key = "sitout";
    for (const EventKind& k : eventKinds()) {
        if (k.id == key) return &k;
    }
    return nullptr;
}

Draft draftFor(const Event& event) {
    return std::visit(
        Overloaded{
            [](const Fold& e) { return Draft{{"kind", "fold"}, {"seat", seatText(e.seat)}}; },
            [](const Check& e) { return Draft{{"kind", "check"}, {"seat", seatText(e.seat)}}; },
            [](const Call& e) { return Draft{{"kind", "call"}, {"seat", seatText(e.seat)}}; },
            [](const Bet& e) { return Draft{{"kind", "bet"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.to)}}; },
            [](const Raise& e) {
                return Draft{{"kind", "raise"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.to)}};
            },
            [](const AllIn& e) { return Draft{{"kind", "allin"}, {"seat", seatText(e.seat)}}; },
            [](const PostBlind& e) {
                return Draft{{"kind", "post"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.amount)}};
            },
            [](const Ante& e) {
                return Draft{{"kind", "ante"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.amount)}};
            },
            [](const Straddle& e) {
                return Draft{{"kind", "straddle"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.amount)}};
            },
            [](const DealHero& e) {
                return Draft{{"kind", "hero"}, {"cards", toString(e.first) + " " + toString(e.second)}};
            },
            [](const Board& e) { return Draft{{"kind", "board"}, {"cards", cardsText(e.cards)}}; },
            [](const Showdown& e) {
                return Draft{{"kind", "show"}, {"seat", seatText(e.seat)}, {"cards", toString(e.first) + " " + toString(e.second)}};
            },
            [](const AwardPot& e) {
                std::string winners;
                for (const int w : e.winners) winners += (winners.empty() ? "" : " ") + seatText(w);
                return Draft{{"kind", "award"}, {"pot", std::to_string(e.pot + 1)}, {"winners", winners}};
            },
            [](const SitDown& e) {
                return Draft{{"kind", "sit"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.stack)}, {"name", e.name}};
            },
            [](const StandUp& e) { return Draft{{"kind", "stand"}, {"seat", seatText(e.seat)}}; },
            [](const SetButton& e) { return Draft{{"kind", "button"}, {"seat", seatText(e.seat)}}; },
            [](const SetBlinds& e) {
                return Draft{{"kind", "blinds"},
                             {"seat", e.smallBlindSeat < 0 ? "0" : seatText(e.smallBlindSeat)},
                             {"seat2", seatText(e.bigBlindSeat)}};
            },
            [](const MoveSeat& e) { return Draft{{"kind", "move"}, {"seat", seatText(e.from)}, {"seat2", seatText(e.to)}}; },
            [](const Rebuy& e) {
                return Draft{{"kind", "rebuy"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.amount)}};
            },
            [](const AddOn& e) {
                return Draft{{"kind", "addon"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.amount)}};
            },
            [](const PostDead& e) {
                return Draft{{"kind", "dead"}, {"seat", seatText(e.seat)}, {"amount", std::to_string(e.amount)}};
            },
            [](const SitOut& e) { return Draft{{"kind", "sitout"}, {"seat", seatText(e.seat)}}; },
            [](const SitIn& e) {
                return Draft{{"kind", "back"}, {"seat", seatText(e.seat)}, {"wait", e.waitForBigBlind ? "wait" : ""}};
            },
        },
        event);
}

ParsedEvent eventFromDraft(const Draft& draft) {
    Reader r{draft, {}};
    const EventKind* kind = findKind(r.text("kind"));
    if (!kind) return {std::nullopt, "Unknown kind of step \"" + r.text("kind") + "\"."};
    const std::string& id = kind->id;
    std::optional<Event> event;
    if (id == "fold") event = Fold{r.seat("seat", "Seat")};
    else if (id == "check") event = Check{r.seat("seat", "Seat")};
    else if (id == "call") event = Call{r.seat("seat", "Seat")};
    else if (id == "allin") event = AllIn{r.seat("seat", "Seat")};
    else if (id == "stand") event = StandUp{r.seat("seat", "Seat")};
    else if (id == "sitout") event = SitOut{r.seat("seat", "Seat")};
    else if (id == "back") {
        const int seat = r.seat("seat", "Seat");
        const std::string wait = lower(r.text("wait"));
        if (!wait.empty() && wait != "wait") r.fail("Type \"wait\" to wait for the big blind, or nothing.");
        event = SitIn{seat, wait == "wait"};
    } else if (id == "dead") {
        const int seat = r.seat("seat", "Seat");
        event = PostDead{seat, r.amount("The amount")};
    }
    else if (id == "button") event = SetButton{r.seat("seat", "The button seat")};
    else if (id == "bet") {
        const int seat = r.seat("seat", "Seat");
        event = Bet{seat, r.amount("The bet")};
    } else if (id == "raise") {
        const int seat = r.seat("seat", "Seat");
        event = Raise{seat, r.amount("The raise")};
    } else if (id == "post") {
        const int seat = r.seat("seat", "Seat");
        event = PostBlind{seat, r.amount("The amount")};
    } else if (id == "ante") {
        const int seat = r.seat("seat", "Seat");
        event = Ante{seat, r.amount("The amount")};
    } else if (id == "straddle") {
        const int seat = r.seat("seat", "Seat");
        event = Straddle{seat, r.amount("The amount")};
    } else if (id == "rebuy") {
        const int seat = r.seat("seat", "Seat");
        event = Rebuy{seat, r.amount("The amount")};
    } else if (id == "addon") {
        const int seat = r.seat("seat", "Seat");
        event = AddOn{seat, r.amount("The amount")};
    } else if (id == "hero") {
        const auto cards = r.cards(2, 2);
        if (cards.size() == 2) event = DealHero{cards[0], cards[1]};
    } else if (id == "board") {
        auto cards = r.cards(1, 3);
        if (cards.size() == 2) r.fail("Enter 3 cards for the flop, or 1 for the turn or river.");
        else if (!cards.empty()) event = Board{std::move(cards)};
    } else if (id == "show") {
        const int seat = r.seat("seat", "Seat");
        const auto cards = r.cards(2, 2);
        if (cards.size() == 2) event = Showdown{seat, cards[0], cards[1]};
    } else if (id == "award") {
        const auto pot = parseInt(r.text("pot"));
        if (!pot || *pot < 1 || *pot > 9) r.fail("The pot must be a number from 1 (main pot) up.");
        std::vector<int> winners;
        const std::string winnerText = r.text("winners");
        for (const auto& word : splitWords(winnerText)) {
            const auto seat = parseInt(word);
            if (!seat || *seat < 1 || *seat > 9) {
                r.fail("Winner seats must be numbers from 1 to 9.");
                break;
            }
            winners.push_back(static_cast<int>(*seat) - 1);
        }
        if (winners.empty()) r.fail("Name at least one winner seat.");
        if (pot) event = AwardPot{static_cast<int>(*pot) - 1, winners};
    } else if (id == "sit") {
        const int seat = r.seat("seat", "Seat");
        const Chips stack = r.amount("The stack");
        const std::string name = r.text("name");
        if (name.empty()) r.fail("Enter the player's name.");
        event = SitDown{seat, name, stack};
    } else if (id == "blinds") {
        const int small = r.seat("seat", "The small blind seat", 0);
        const int big = r.seat("seat2", "The big blind seat");
        event = SetBlinds{small, big};
    } else if (id == "move") {
        const int from = r.seat("seat", "The seat to move from");
        const int to = r.seat("seat2", "The seat to move to");
        event = MoveSeat{from, to};
    }
    if (!r.error.empty()) return {std::nullopt, r.error};
    return {event, ""};
}

ParsedEvent parseCommand(std::string_view text) {
    const auto words = splitWords(text);
    if (words.empty()) return {std::nullopt, "Type a step, for example \"rebuy 4 100\"."};
    const EventKind* kind = findKind(words[0]);
    if (!kind) return {std::nullopt, "Unknown command \"" + std::string(words[0]) + "\"."};
    Draft draft{{"kind", kind->id}};
    std::size_t next = 1;
    for (std::size_t f = 0; f < kind->fields.size(); ++f) {
        const bool last = f + 1 == kind->fields.size();
        std::string value;
        if (last) {
            for (std::size_t i = next; i < words.size(); ++i) value += (value.empty() ? "" : " ") + std::string(words[i]);
            next = words.size();
        } else if (next < words.size()) {
            value = std::string(words[next++]);
        }
        draft[kind->fields[f].key] = value;
    }
    return eventFromDraft(draft);
}

std::string commandFor(const Event& event) {
    const Draft draft = draftFor(event);
    const EventKind* kind = findKind(draft.at("kind"));
    std::string out = kind->id;
    for (const FieldSpec& f : kind->fields) {
        const auto it = draft.find(f.key);
        if (it != draft.end() && !it->second.empty()) out += " " + it->second;
    }
    return out;
}

}  // namespace poker::app
