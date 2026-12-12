#include "core/storage/event_codec.h"

#include <charconv>
#include <limits>

#include "core/storage/storage_error.h"

namespace poker::storage {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

std::string cardsText(std::span<const Card> cards) {
    std::string out;
    for (const Card c : cards) {
        out += toString(c);
    }
    return out;
}

std::string joinInts(const std::vector<int>& values) {
    std::string out;
    for (const int v : values) {
        if (!out.empty()) {
            out += ',';
        }
        out += std::to_string(v);
    }
    return out;
}

EventRow seatOnly(const char* type, int seat) { return EventRow{type, seat, {}, {}, {}, {}}; }

EventRow seatAmount(const char* type, int seat, Chips amount) {
    return EventRow{type, seat, {}, amount, {}, {}};
}

[[noreturn]] void bad(const EventRow& row, const std::string& what) {
    throw StorageError("stored " + (row.type.empty() ? std::string("event") : row.type) +
                       " event is invalid: " + what);
}

int seatField(const EventRow& row, const std::optional<std::int64_t>& value, const char* name) {
    if (!value) {
        bad(row, std::string(name) + " is missing");
    }
    if (*value < std::numeric_limits<int>::min() || *value > std::numeric_limits<int>::max()) {
        bad(row, std::string(name) + " is out of range");
    }
    return static_cast<int>(*value);
}

int seat(const EventRow& row) { return seatField(row, row.seat, "seat"); }

Chips amount(const EventRow& row) {
    if (!row.amount) {
        bad(row, "amount is missing");
    }
    return *row.amount;
}

std::vector<Card> cards(const EventRow& row, std::size_t expected) {
    if (!row.cards) {
        bad(row, "cards are missing");
    }
    const auto parsed = parseCards(*row.cards);
    if (!parsed) {
        bad(row, "cards '" + *row.cards + "' cannot be read");
    }
    if (expected != 0 && parsed->size() != expected) {
        bad(row, "expected " + std::to_string(expected) + " cards");
    }
    return *parsed;
}

std::vector<int> winners(const EventRow& row) {
    if (!row.text || row.text->empty()) {
        bad(row, "winners are missing");
    }
    std::vector<int> out;
    const std::string& t = *row.text;
    std::size_t start = 0;
    while (start <= t.size()) {
        const std::size_t end = std::min(t.find(',', start), t.size());
        int value = 0;
        const auto [ptr, ec] = std::from_chars(t.data() + start, t.data() + end, value);
        if (ec != std::errc() || ptr != t.data() + end || start == end) {
            bad(row, "winners '" + t + "' cannot be read");
        }
        out.push_back(value);
        start = end + 1;
    }
    return out;
}

}  // namespace

EventRow encodeEvent(const Event& event) {
    return std::visit(
        Overloaded{
            [](const PostBlind& e) { return seatAmount("PostBlind", e.seat, e.amount); },
            [](const Ante& e) { return seatAmount("Ante", e.seat, e.amount); },
            [](const Straddle& e) { return seatAmount("Straddle", e.seat, e.amount); },
            [](const DealHero& e) {
                const Card both[] = {e.first, e.second};
                return EventRow{"DealHero", {}, {}, {}, cardsText(both), {}};
            },
            [](const Fold& e) { return seatOnly("Fold", e.seat); },
            [](const Check& e) { return seatOnly("Check", e.seat); },
            [](const Call& e) { return seatOnly("Call", e.seat); },
            [](const Bet& e) { return seatAmount("Bet", e.seat, e.to); },
            [](const Raise& e) { return seatAmount("Raise", e.seat, e.to); },
            [](const AllIn& e) { return seatOnly("AllIn", e.seat); },
            [](const Board& e) { return EventRow{"Board", {}, {}, {}, cardsText(e.cards), {}}; },
            [](const Showdown& e) {
                const Card both[] = {e.first, e.second};
                return EventRow{"Showdown", e.seat, {}, {}, cardsText(both), {}};
            },
            [](const AwardPot& e) {
                return EventRow{"AwardPot", e.pot, {}, {}, {}, joinInts(e.winners)};
            },
            [](const SitDown& e) { return EventRow{"SitDown", e.seat, {}, e.stack, {}, e.name}; },
            [](const StandUp& e) { return seatOnly("StandUp", e.seat); },
            [](const SetButton& e) { return seatOnly("SetButton", e.seat); },
            [](const SetBlinds& e) {
                std::optional<std::int64_t> small;
                if (e.smallBlindSeat >= 0) {
                    small = e.smallBlindSeat;
                }
                return EventRow{"SetBlinds", e.bigBlindSeat, small, {}, {}, {}};
            },
            [](const MoveSeat& e) { return EventRow{"MoveSeat", e.from, e.to, {}, {}, {}}; },
            [](const Rebuy& e) { return seatAmount("Rebuy", e.seat, e.amount); },
            [](const AddOn& e) { return seatAmount("AddOn", e.seat, e.amount); },
            [](const PostDead& e) { return seatAmount("PostDead", e.seat, e.amount); },
            [](const SitOut& e) { return seatOnly("SitOut", e.seat); },
            [](const SitIn& e) {
                return EventRow{"SitIn", e.seat, {}, {}, {}, e.waitForBigBlind ? std::optional<std::string>("wait") : std::nullopt};
            },
        },
        event);
}

Event decodeEvent(const EventRow& row) {
    const std::string& t = row.type;
    if (t == "PostBlind") return PostBlind{seat(row), amount(row)};
    if (t == "Ante") return Ante{seat(row), amount(row)};
    if (t == "Straddle") return Straddle{seat(row), amount(row)};
    if (t == "DealHero") {
        const auto c = cards(row, 2);
        return DealHero{c[0], c[1]};
    }
    if (t == "Fold") return Fold{seat(row)};
    if (t == "Check") return Check{seat(row)};
    if (t == "Call") return Call{seat(row)};
    if (t == "Bet") return Bet{seat(row), amount(row)};
    if (t == "Raise") return Raise{seat(row), amount(row)};
    if (t == "AllIn") return AllIn{seat(row)};
    if (t == "Board") return Board{cards(row, 0)};
    if (t == "Showdown") {
        const auto c = cards(row, 2);
        return Showdown{seat(row), c[0], c[1]};
    }
    if (t == "AwardPot") return AwardPot{seatField(row, row.seat, "pot"), winners(row)};
    if (t == "SitDown") {
        if (!row.text) {
            bad(row, "name is missing");
        }
        return SitDown{seat(row), *row.text, amount(row)};
    }
    if (t == "StandUp") return StandUp{seat(row)};
    if (t == "SetButton") return SetButton{seat(row)};
    if (t == "SetBlinds") {
        const int small = row.seat2 ? seatField(row, row.seat2, "small blind seat") : -1;
        return SetBlinds{small, seatField(row, row.seat, "big blind seat")};
    }
    if (t == "MoveSeat") {
        return MoveSeat{seatField(row, row.seat, "from"), seatField(row, row.seat2, "to")};
    }
    if (t == "Rebuy") return Rebuy{seat(row), amount(row)};
    if (t == "AddOn") return AddOn{seat(row), amount(row)};
    if (t == "PostDead") return PostDead{seat(row), amount(row)};
    if (t == "SitOut") return SitOut{seat(row)};
    if (t == "SitIn") {
        if (row.text && *row.text != "wait") bad(row, "SitIn text must be 'wait' or empty");
        return SitIn{seat(row), row.text.has_value()};
    }
    bad(row, "unknown type '" + t + "'");
}

}  // namespace poker::storage
