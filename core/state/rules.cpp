#include "core/state/rules.h"

#include <algorithm>
#include <cassert>

namespace poker {

namespace {

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};

using Error = std::optional<std::string>;

SeatState& seatAt(HandState& s, int i) { return s.seats[static_cast<std::size_t>(i)]; }

int nextSeat(const HandState& s, int i) { return (i + 1) % s.config.seatCount; }

int nextDealtIn(const HandState& s, int from) {
    int i = from;
    for (int step = 0; step < s.config.seatCount; ++step) {
        i = nextSeat(s, i);
        if (s.seat(i).dealtIn) {
            return i;
        }
    }
    return -1;
}

bool canAct(const SeatState& seat) { return seat.dealtIn && !seat.folded && !seat.allIn; }

bool needsAction(const HandState& s, int i) {
    const SeatState& seat = s.seat(i);
    if (!canAct(seat)) {
        return false;
    }
    if (seat.streetCommitted < s.currentBet) {
        return true;
    }
    // Owes nothing: acts only if it has not acted yet and someone else could still respond.
    return !seat.hasActed && s.playersAbleToAct() >= 2;
}

bool postingComplete(const HandState& s) { return s.requiredPosts().empty(); }

// Moves `amount` from the seat's stack into the pot.
void commit(SeatState& seat, Chips amount, bool countsTowardBet) {
    assert(amount >= 0 && amount <= seat.stack);
    seat.stack -= amount;
    seat.handCommitted += amount;
    if (countsTowardBet) {
        seat.streetCommitted += amount;
    }
    if (seat.stack == 0) {
        seat.allIn = true;
    }
}

// If one seat put in more this street than anyone else, the excess goes back to it.
void returnUncalled(HandState& s) {
    int top = -1;
    Chips topAmount = 0;
    Chips second = 0;
    for (int i = 0; i < s.config.seatCount; ++i) {
        const Chips c = s.seat(i).streetCommitted;
        if (c > topAmount) {
            second = topAmount;
            topAmount = c;
            top = i;
        } else if (c > second) {
            second = c;
        }
    }
    if (top < 0 || topAmount == second) {
        return;
    }
    const Chips excess = topAmount - second;
    SeatState& seat = seatAt(s, top);
    seat.stack += excess;
    seat.streetCommitted -= excess;
    seat.handCommitted -= excess;
    seat.allIn = false;
    s.uncalledReturned.push_back({top, excess, s.street});
}

void finishByFold(HandState& s) {
    returnUncalled(s);
    int winner = -1;
    for (int i = 0; i < s.config.seatCount; ++i) {
        if (s.seat(i).dealtIn && !s.seat(i).folded) {
            winner = i;
        }
    }
    const Chips pot = s.pot();
    seatAt(s, winner).stack += pot;
    s.payouts.push_back({winner, pot});
    s.finalPot = pot;
    s.complete = true;
    s.toAct.reset();
    s.bettingClosed = true;
}

void closeRound(HandState& s) {
    s.toAct.reset();
    returnUncalled(s);
    s.bettingClosed = true;
    if (s.street == Street::River) {
        s.street = Street::Showdown;
    }
}

// After an action or post by `from`: end the hand, pass the action on, or close the round.
void advance(HandState& s, int from) {
    if (s.playersRemaining() == 1) {
        finishByFold(s);
        return;
    }
    int i = from;
    for (int step = 0; step < s.config.seatCount; ++step) {
        i = nextSeat(s, i);
        if (needsAction(s, i)) {
            s.toAct = i;
            return;
        }
    }
    closeRound(s);
}

void startBettingIfReady(HandState& s) {
    if (!s.toAct && !s.bettingClosed && !s.actionStarted && postingComplete(s)) {
        advance(s, s.straddleSeat.value_or(s.bigBlindSeat));
    }
}

Error checkSeat(const HandState& s, int seat) {
    if (seat < 0 || seat >= s.config.seatCount) {
        return "seat " + std::to_string(seat + 1) + " is outside the table";
    }
    if (!s.seat(seat).dealtIn) {
        return seatLabel(seat) + " is not dealt in";
    }
    return std::nullopt;
}

Error checkPostingWindow(const HandState& s) {
    if (s.street != Street::Preflop || s.actionStarted || s.complete) {
        return "blinds and antes can only be posted before the action starts";
    }
    return std::nullopt;
}

Error checkTurn(const HandState& s, int seat) {
    if (auto err = checkSeat(s, seat)) {
        return err;
    }
    if (s.complete) {
        return "the hand is over";
    }
    if (!postingComplete(s)) {
        return "blinds and antes must be posted first";
    }
    if (!s.toAct) {
        return "no one is to act";
    }
    if (*s.toAct != seat) {
        return "it is " + seatLabel(*s.toAct) + "'s turn, not " + seatLabel(seat) + "'s";
    }
    return std::nullopt;
}

// Bet or raise to a street total of `to` (also used by AllIn when it raises).
Error betOrRaiseTo(HandState& s, int seat, Chips to) {
    SeatState& me = seatAt(s, seat);
    const Chips maxTo = me.streetCommitted + me.stack;
    if (to > maxTo) {
        return seatLabel(seat) + " has only " + std::to_string(maxTo) + " for this street";
    }
    if (to <= s.currentBet) {
        return "a raise must be above the current bet of " + std::to_string(s.currentBet);
    }
    if (!bettingReopenedFor(s, seat)) {
        return "betting has not been reopened for " + seatLabel(seat) +
               ": a short all-in is not a full raise, so it may only call or fold";
    }
    if (!raisingAllowed(s, seat)) {
        return "no other player can call a raise";
    }
    const bool isAllIn = to == maxTo;
    const Chips minTo =
        s.currentBet == 0 ? s.config.stakes.bigBlind : s.currentBet + s.lastRaiseSize;
    if (to < minTo && !isAllIn) {
        return "the minimum is " + std::to_string(minTo);
    }
    if (to >= minTo) {
        s.lastRaiseSize = to - s.currentBet;  // a full bet or raise
    }
    s.currentBet = to;
    commit(me, to - me.streetCommitted, true);
    return std::nullopt;
}

void markActed(HandState& s, int seat) {
    SeatState& me = seatAt(s, seat);
    me.hasActed = true;
    me.levelAtLastAction = s.currentBet;
    s.actionStarted = true;
}

Error checkNewCards(const HandState& s, std::initializer_list<Card> cards) {
    CardSet seen = s.usedCards();
    for (const Card c : cards) {
        if (!seen.insert(c)) {
            return toString(c) + " is already in use";
        }
    }
    return std::nullopt;
}

Error handle(HandState& s, const PostBlind& e) {
    if (auto err = checkSeat(s, e.seat)) {
        return err;
    }
    if (auto err = checkPostingWindow(s)) {
        return err;
    }
    SeatState& me = seatAt(s, e.seat);
    const Stakes& stakes = s.config.stakes;
    if (e.seat == s.smallBlindSeat && !s.smallBlindPosted && stakes.smallBlind > 0) {
        const Chips required = std::min(stakes.smallBlind, me.stack);
        if (e.amount != required) {
            return "the small blind is " + std::to_string(required);
        }
        commit(me, required, true);
        s.smallBlindPosted = true;
    } else if (e.seat == s.bigBlindSeat && !s.bigBlindPosted) {
        const Chips required = std::min(stakes.bigBlind, me.stack);
        if (e.amount != required) {
            return "the big blind is " + std::to_string(required);
        }
        commit(me, required, true);
        s.bigBlindPosted = true;
        // Others must match a full big blind even if the big blind is short (all-in).
        s.currentBet = std::max(s.currentBet, stakes.bigBlind);
        s.lastRaiseSize = stakes.bigBlind;
    } else if (e.seat == s.smallBlindSeat || e.seat == s.bigBlindSeat) {
        return seatLabel(e.seat) + " has already posted its blind";
    } else {
        return seatLabel(e.seat) + " is not in a blind this hand";
    }
    startBettingIfReady(s);
    return std::nullopt;
}

Error handle(HandState& s, const Ante& e) {
    if (auto err = checkSeat(s, e.seat)) {
        return err;
    }
    if (auto err = checkPostingWindow(s)) {
        return err;
    }
    if (s.config.stakes.ante <= 0) {
        return "this table has no ante";
    }
    SeatState& me = seatAt(s, e.seat);
    if (me.postedAnte) {
        return seatLabel(e.seat) + " has already posted its ante";
    }
    const Chips required = std::min(s.config.stakes.ante, me.stack);
    if (e.amount != required) {
        return "the ante is " + std::to_string(required);
    }
    commit(me, required, false);
    me.postedAnte = true;
    startBettingIfReady(s);
    return std::nullopt;
}

Error handle(HandState& s, const Straddle& e) {
    if (auto err = checkSeat(s, e.seat)) {
        return err;
    }
    if (s.config.stakes.straddle <= 0) {
        return "this table does not allow straddles";
    }
    if (s.playersDealt < 3) {
        return "no straddle heads-up";
    }
    if (s.straddleSeat || s.actionStarted || !s.toAct || s.street != Street::Preflop) {
        return "a straddle must come right after the blinds, before any action";
    }
    if (*s.toAct != e.seat) {
        return "only the first seat after the big blind may straddle";
    }
    SeatState& me = seatAt(s, e.seat);
    const Chips required = std::min(s.config.stakes.straddle, me.stack);
    if (e.amount != required) {
        return "the straddle is " + std::to_string(required);
    }
    commit(me, required, true);
    s.straddleSeat = e.seat;
    if (me.streetCommitted > s.currentBet) {
        if (me.streetCommitted == s.config.stakes.straddle) {
            s.lastRaiseSize = s.config.stakes.straddle;  // next raise is to at least 2 straddles
        }
        s.currentBet = me.streetCommitted;
    }
    advance(s, e.seat);  // the straddler keeps the option (hasActed stays false)
    return std::nullopt;
}

Error handle(HandState& s, const DealHero& e) {
    if (s.heroCards) {
        return "hero's cards are already dealt";
    }
    if (!s.seat(s.config.heroSeat).dealtIn) {
        return "hero is not dealt in this hand";
    }
    if (e.first == e.second) {
        return "hero's two cards must differ";
    }
    if (auto err = checkNewCards(s, {e.first, e.second})) {
        return err;
    }
    s.heroCards = std::array<Card, 2>{e.first, e.second};
    return std::nullopt;
}

Error handle(HandState& s, const Fold& e) {
    if (auto err = checkTurn(s, e.seat)) {
        return err;
    }
    seatAt(s, e.seat).folded = true;
    markActed(s, e.seat);
    advance(s, e.seat);
    return std::nullopt;
}

Error handle(HandState& s, const Check& e) {
    if (auto err = checkTurn(s, e.seat)) {
        return err;
    }
    const Chips toCall = s.amountToCall(e.seat);
    if (toCall > 0) {
        return seatLabel(e.seat) + " cannot check: " + std::to_string(toCall) + " to call";
    }
    markActed(s, e.seat);
    advance(s, e.seat);
    return std::nullopt;
}

Error handle(HandState& s, const Call& e) {
    if (auto err = checkTurn(s, e.seat)) {
        return err;
    }
    const Chips toCall = s.amountToCall(e.seat);
    if (toCall == 0) {
        return "nothing to call: " + seatLabel(e.seat) + " can check";
    }
    commit(seatAt(s, e.seat), toCall, true);
    markActed(s, e.seat);
    advance(s, e.seat);
    return std::nullopt;
}

Error handle(HandState& s, const Bet& e) {
    if (auto err = checkTurn(s, e.seat)) {
        return err;
    }
    if (s.currentBet > 0) {
        return "there is already a bet of " + std::to_string(s.currentBet) + ": raise instead";
    }
    if (auto err = betOrRaiseTo(s, e.seat, e.to)) {
        return err;
    }
    markActed(s, e.seat);
    advance(s, e.seat);
    return std::nullopt;
}

Error handle(HandState& s, const Raise& e) {
    if (auto err = checkTurn(s, e.seat)) {
        return err;
    }
    if (s.currentBet == 0) {
        return "there is no bet to raise: bet instead";
    }
    if (auto err = betOrRaiseTo(s, e.seat, e.to)) {
        return err;
    }
    markActed(s, e.seat);
    advance(s, e.seat);
    return std::nullopt;
}

Error handle(HandState& s, const AllIn& e) {
    if (auto err = checkTurn(s, e.seat)) {
        return err;
    }
    SeatState& me = seatAt(s, e.seat);
    const Chips to = me.streetCommitted + me.stack;
    if (to <= s.currentBet) {
        commit(me, me.stack, true);  // calling all-in for the same or less
    } else if (auto err = betOrRaiseTo(s, e.seat, to)) {
        return err;
    }
    markActed(s, e.seat);
    advance(s, e.seat);
    return std::nullopt;
}

Error handle(HandState& s, const Board& e) {
    if (s.complete) {
        return "the hand is over";
    }
    std::size_t expected = 0;
    switch (s.street) {
        case Street::Preflop: expected = 3; break;
        case Street::Flop:
        case Street::Turn: expected = 1; break;
        case Street::River:
        case Street::Showdown: return "the board is already complete";
    }
    if (!s.bettingClosed) {
        return "the betting on the " + std::string(toString(s.street)) + " is not finished";
    }
    if (e.cards.size() != expected) {
        return "the " + std::string(toString(static_cast<Street>(static_cast<int>(s.street) + 1))) +
               " needs " + std::to_string(expected) + (expected == 1 ? " card" : " cards");
    }
    CardSet seen = s.usedCards();
    for (const Card c : e.cards) {
        if (!seen.insert(c)) {
            return toString(c) + " is already in use";
        }
    }
    s.board.insert(s.board.end(), e.cards.begin(), e.cards.end());
    s.street = static_cast<Street>(static_cast<int>(s.street) + 1);
    for (int i = 0; i < s.config.seatCount; ++i) {
        SeatState& seat = seatAt(s, i);
        seat.streetCommitted = 0;
        seat.hasActed = false;
        seat.levelAtLastAction = 0;
    }
    s.currentBet = 0;
    s.lastRaiseSize = s.config.stakes.bigBlind;
    s.bettingClosed = false;
    advance(s, s.button);  // closes the round at once if fewer than two can bet
    return std::nullopt;
}

}  // namespace

HandState startHand(const TableState& table) {
    HandState s;
    s.config = table.config;
    s.button = table.button;
    for (int i = 0; i < table.config.seatCount; ++i) {
        const Seat& in = table.seats[static_cast<std::size_t>(i)];
        SeatState& out = seatAt(s, i);
        out.name = in.name;
        out.status = in.status;
        out.stack = in.stack;
        out.dealtIn = in.status == SeatStatus::Active && in.stack > 0;
        if (out.dealtIn) {
            ++s.playersDealt;
        }
    }

    if (s.playersDealt == 2) {
        s.smallBlindSeat = s.button;
        s.bigBlindSeat = nextDealtIn(s, s.button);
    } else {
        s.smallBlindSeat = nextDealtIn(s, s.button);
        s.bigBlindSeat = nextDealtIn(s, s.smallBlindSeat);
    }
    if (s.config.stakes.smallBlind == 0) {
        s.smallBlindSeat = -1;
        s.smallBlindPosted = true;
    }

    const std::vector<Position> labels = positionLabels(s.playersDealt);
    int i = s.button;
    for (const Position p : labels) {
        seatAt(s, i).position = p;
        i = nextDealtIn(s, i);
    }

    s.lastRaiseSize = s.config.stakes.bigBlind;
    return s;
}

std::optional<std::string> applyEvent(HandState& state, const Event& event) {
    HandState next = state;
    Error err = std::visit([&](const auto& e) { return handle(next, e); }, event);
    if (!err) {
        state = std::move(next);
    }
    return err;
}

bool bettingReopenedFor(const HandState& state, int seat) {
    const SeatState& me = state.seat(seat);
    if (!me.hasActed) {
        return true;
    }
    return state.currentBet - me.levelAtLastAction >= state.lastRaiseSize;
}

bool raisingAllowed(const HandState& state, int seat) {
    if (!bettingReopenedFor(state, seat)) {
        return false;
    }
    for (int i = 0; i < state.config.seatCount; ++i) {
        if (i != seat && canAct(state.seat(i))) {
            return true;
        }
    }
    return false;
}

}  // namespace poker
