#include "core/opponent/notes.h"

#include <variant>

#include "core/equity/combo.h"
#include "core/equity/hand_evaluator.h"
#include "core/ranges/hand_groups.h"
#include "core/state/replay.h"
#include "core/state/rules.h"

namespace poker {

namespace {

std::string money(Chips amount) {
    std::string digits = std::to_string(amount);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<std::size_t>(i), ",");
    return "$" + digits;
}

std::string cardText(Card c) {
    static const char* suits[] = {"♣", "♦", "♥", "♠"};
    return std::string(1, toChar(c.rank())) + suits[static_cast<int>(c.suit())];
}

std::string cardsText(std::span<const Card> cards) {
    std::string out;
    for (const Card c : cards) out += (out.empty() ? "" : " ") + cardText(c);
    return out;
}

std::string lowerFirst(std::string_view s) {
    std::string out(s);
    if (!out.empty()) out[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[0])));
    return out;
}

struct RiverBet {
    std::size_t index;
    bool raise;
    Chips to;
    Chips added;
    Chips potBefore;
};

}  // namespace

std::string_view noteLabel(NoteKind kind) noexcept {
    switch (kind) {
        case NoteKind::RiverBluff: return "river_bluff";
        case NoteKind::ValueOverbet: return "value_overbet";
        case NoteKind::ThinValue: return "thin_value";
        case NoteKind::SlowPlay: return "slow_play";
    }
    return "";
}

std::optional<NoteKind> parseNoteLabel(std::string_view label) noexcept {
    for (const NoteKind k : {NoteKind::RiverBluff, NoteKind::ValueOverbet, NoteKind::ThinValue, NoteKind::SlowPlay}) {
        if (noteLabel(k) == label) return k;
    }
    return std::nullopt;
}

NoteStat noteStatOf(NoteKind kind) noexcept { return kind == NoteKind::SlowPlay ? NoteStat::SlowPlay : NoteStat::RiverBluff; }
bool noteCountsAsDid(NoteKind kind) noexcept { return kind == NoteKind::RiverBluff || kind == NoteKind::SlowPlay; }

std::vector<AutoNote> analyseShowdown(const TableState& table, std::span<const Event> events, const PostflopActionModel& model) {
    std::vector<AutoNote> out;
    const ReplayResult full = replay(table, events);
    if (full.conflict || !full.state.complete) return out;
    const int hero = table.config.heroSeat;

    // Step through the hand, keeping each seat's last river bet and its flop actions.
    std::array<std::optional<RiverBet>, kMaxSeats> riverBet{};
    std::array<bool, kMaxSeats> flopPassive{}, flopAggressive{};
    std::array<std::optional<std::size_t>, kMaxSeats> firstFlopAction{};
    std::vector<Card> flop;
    HandState s = startHand(table, full.state.overrides);
    for (std::size_t i = 0; i < full.applied; ++i) {
        const Event& e = full.events[i];
        const auto seat = seatOf(e);
        const bool voluntary = std::holds_alternative<Check>(e) || std::holds_alternative<Call>(e) ||
                               std::holds_alternative<Bet>(e) || std::holds_alternative<Raise>(e) ||
                               std::holds_alternative<AllIn>(e);
        if (seat && voluntary && s.toAct == *seat) {
            const auto k = static_cast<std::size_t>(*seat);
            const SeatState& me = s.seat(*seat);
            Chips to = 0;
            bool aggressive = false;
            if (const auto* b = std::get_if<Bet>(&e)) { to = b->to; aggressive = true; }
            if (const auto* r = std::get_if<Raise>(&e)) { to = r->to; aggressive = true; }
            if (std::holds_alternative<AllIn>(e)) {
                to = me.streetCommitted + me.stack;
                aggressive = to > s.currentBet;
            }
            if (s.street == Street::Flop) {
                if (!firstFlopAction[k]) firstFlopAction[k] = i;
                (aggressive ? flopAggressive[k] : flopPassive[k]) = true;
            }
            if (s.street == Street::River && aggressive) {
                riverBet[k] = RiverBet{i, s.currentBet > 0, to, to - me.streetCommitted, s.pot()};
            }
        }
        applyEvent(s, e);
        if (s.board.size() >= 3 && flop.empty()) flop.assign(s.board.begin(), s.board.begin() + 3);
    }

    const HandState& end = full.state;
    std::optional<std::array<std::optional<HandGroup>, kComboCount>> riverGroups, flopGroups;
    for (int seat = 0; seat < end.config.seatCount; ++seat) {
        const auto k = static_cast<std::size_t>(seat);
        if (seat == hero || !end.seat(seat).shown) continue;
        const auto cards = *end.seat(seat).shown;
        const int combo = comboIndex(cards[0], cards[1]);
        const std::string shown = cardsText(cards);

        if (riverBet[k] && end.board.size() == 5) {
            if (!riverGroups) riverGroups = groupCombos(end.board, model);
            const auto group = (*riverGroups)[static_cast<std::size_t>(combo)];
            const RiverBet& b = *riverBet[k];
            const std::string action = (b.raise ? "Raised to " + money(b.to) : "Bet " + money(b.added)) + " into " +
                                       money(b.potBefore) + " on the river";
            std::vector<Card> seven(end.board.begin(), end.board.end());
            seven.push_back(cards[0]);
            seven.push_back(cards[1]);
            const std::string made = lowerFirst(toString(evaluate(seven).category()));
            if (group == HandGroup::Air) {
                out.push_back({seat, NoteKind::RiverBluff, b.index,
                               action + " and showed " + shown + " (" + made + ", no made hand worth betting). Counted as a bluff."});
            } else if (group == HandGroup::StrongMade && b.added > b.potBefore) {
                out.push_back({seat, NoteKind::ValueOverbet, b.index,
                               action + ", more than the pot, and showed " + shown + " (" + made + "). Counted as an overbet for value."});
            } else if (group == HandGroup::MediumMade || group == HandGroup::WeakMade) {
                out.push_back({seat, NoteKind::ThinValue, b.index,
                               action + " and showed " + shown + " (" + made + ", a medium hand). Counted as a thin value bet."});
            }
        }
        if (flop.size() == 3 && firstFlopAction[k] && flopPassive[k] && !flopAggressive[k]) {
            if (!flopGroups) flopGroups = groupCombos(flop, model);
            if ((*flopGroups)[static_cast<std::size_t>(combo)] == HandGroup::StrongMade) {
                std::vector<Card> five(flop.begin(), flop.end());
                five.push_back(cards[0]);
                five.push_back(cards[1]);
                const std::string made = lowerFirst(toString(evaluate(five).category()));
                out.push_back({seat, NoteKind::SlowPlay, *firstFlopAction[k],
                               "Only checked or called the flop (" + cardsText(flop) + ") holding " + shown + " (" + made +
                                   ", a strong hand). Counted as a slow-play."});
            }
        }
    }
    return out;
}

}  // namespace poker
