#include "core/state/rules.h"

#include <algorithm>
#include <cassert>

#include "core/equity/hand_evaluator.h"

namespace poker {

namespace {

using Error = std::optional<std::string>;

SeatState& seatAt(HandState& s, int i) { return s.seats[static_cast<std::size_t>(i)]; }

bool inTable(const HandState& s, int i) { return i >= 0 && i < s.config.seatCount; }

int nextSeat(const HandState& s, int i) { return (i + 1) % s.config.seatCount; }

int nextDealtIn(const HandState& s, int from) {
    if (from < 0) {
        return -1;
    }
    int i = from;
    for (int step = 0; step < s.config.seatCount; ++step) {
        i = nextSeat(s, i);
        if (s.seat(i).dealtIn) {
            return i;
        }
    }
    return -1;
}

bool dealt(const HandState& s, int i) { return inTable(s, i) && s.seat(i).dealtIn; }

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

// ---------------------------------------------------------------------------------------------
// Setup: who is dealt in, button, blind seats, positions.

void assignPositions(HandState& s) {
    for (int i = 0; i < s.config.seatCount; ++i) {
        seatAt(s, i).position.reset();
    }
    if (dealt(s, s.bigBlindSeat)) {
        seatAt(s, s.bigBlindSeat).position = Position::BB;
    }
    if (dealt(s, s.smallBlindSeat)) {
        // Heads-up the button is the small blind and is labelled BTN.
        seatAt(s, s.smallBlindSeat).position =
            s.smallBlindSeat == s.button ? Position::BTN : Position::SB;
    }
    if (dealt(s, s.button) && !s.seat(s.button).position) {
        seatAt(s, s.button).position = Position::BTN;
    }
    // The rest, clockwise from the seat after the big blind: UTG first, CO last.
    std::vector<int> middle;
    const int start = s.bigBlindSeat >= 0 ? s.bigBlindSeat : s.button;
    int i = start;
    for (int step = 0; step < s.config.seatCount; ++step) {
        i = nextSeat(s, i);
        if (s.seat(i).dealtIn && !s.seat(i).position) {
            middle.push_back(i);
        }
    }
    const int count = std::min(static_cast<int>(middle.size()), 6);
    const std::vector<Position> labels = positionLabels(count + 3);
    for (int k = 0; k < count; ++k) {
        seatAt(s, middle[static_cast<std::size_t>(k)]).position =
            labels[static_cast<std::size_t>(k + 3)];
    }
}

void problem(HandState& s, SetupProblem::Source source, std::string message) {
    if (!s.setupProblem) {
        s.setupProblem = SetupProblem{source, std::move(message)};
    }
}

// Recomputes the setup before the hand starts (initially and after each table event that
// comes before the first post). Problems are recorded, not returned: a later table event may
// still fix them, so they only become errors when the hand starts.
void recomputeSetup(HandState& s) {
    using Source = SetupProblem::Source;
    s.setupProblem.reset();
    const int bbOverride = s.overrides.blinds ? s.overrides.blinds->bigBlind : -1;
    s.playersDealt = 0;
    for (int i = 0; i < s.config.seatCount; ++i) {
        SeatState& seat = seatAt(s, i);
        const bool waitingAtBigBlind = seat.status == SeatStatus::WaitingForBB && i == bbOverride;
        seat.dealtIn = seat.stack > 0 && !seat.leaving &&
                       (seat.status == SeatStatus::Active || waitingAtBigBlind);
        s.playersDealt += seat.dealtIn ? 1 : 0;
    }
    if (s.playersDealt < 2) {
        problem(s, Source::Table, "at least two players with chips must be dealt in");
    }

    s.button = s.overrides.button.value_or(s.tableButton);
    if (s.overrides.blinds) {
        const BlindSeats b = *s.overrides.blinds;
        if (!dealt(s, b.bigBlind)) {
            problem(s, Source::Blinds, seatLabel(b.bigBlind) + " cannot be the big blind: not dealt in");
        } else if (b.smallBlind >= 0 && (!dealt(s, b.smallBlind) || b.smallBlind == b.bigBlind)) {
            problem(s, Source::Blinds,
                    seatLabel(b.smallBlind) + " cannot be the small blind: not dealt in");
        }
        s.smallBlindSeat = b.smallBlind;
        s.bigBlindSeat = b.bigBlind;
    } else {
        if (!s.overrides.button && !dealt(s, s.button)) {
            problem(s, Source::Button,
                    "the button (" + seatLabel(s.button) + ") is not on a player dealt in");
        }
        if (s.playersDealt == 2 && dealt(s, s.button)) {
            s.smallBlindSeat = s.button;  // heads-up: the button posts the small blind
        } else {
            s.smallBlindSeat = nextDealtIn(s, s.button);
        }
        s.bigBlindSeat = nextDealtIn(s, s.smallBlindSeat);
    }
    if (s.config.stakes.smallBlind == 0) {
        s.smallBlindSeat = -1;
    }
    s.smallBlindPosted = s.smallBlindSeat < 0;
    assignPositions(s);
}

// Called by every post: the first one starts the hand, which fixes the setup.
Error startIfNeeded(HandState& s) {
    if (s.started) {
        return std::nullopt;
    }
    if (s.setupProblem) {
        return s.setupProblem->message;
    }
    s.started = true;
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------
// Chips, rounds and payouts.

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

void addPayout(HandState& s, int seat, Chips amount) {
    seatAt(s, seat).stack += amount;
    auto it = std::find_if(s.payouts.begin(), s.payouts.end(),
                           [&](const Payout& p) { return p.seat == seat; });
    if (it != s.payouts.end()) {
        it->amount += amount;
    } else {
        s.payouts.push_back({seat, amount});
        std::sort(s.payouts.begin(), s.payouts.end(),
                  [](const Payout& a, const Payout& b) { return a.seat < b.seat; });
    }
}

void finishHand(HandState& s, Chips pot) {
    s.finalPot = pot;
    s.complete = true;
    s.toAct.reset();
    s.bettingClosed = true;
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
    addPayout(s, winner, pot);
    finishHand(s, pot);
}

// Splits every decided pot. Odd chips go one each to the winners closest to the button's
// left (the first winner clockwise from the button gets the first odd chip).
void payOut(HandState& s) {
    Chips total = 0;
    for (std::size_t p = 0; p < s.showdownPots.size(); ++p) {
        const Pot& pot = s.showdownPots[p];
        std::vector<int> winners = *s.potWinners[p];
        const int n = s.config.seatCount;
        const auto distance = [&](int seat) { return (seat - s.button - 1 + n) % n; };
        std::sort(winners.begin(), winners.end(),
                  [&](int a, int b) { return distance(a) < distance(b); });
        const auto k = static_cast<Chips>(winners.size());
        const Chips share = pot.amount / k;
        Chips odd = pot.amount % k;
        for (const int w : winners) {
            addPayout(s, w, share + (odd > 0 ? 1 : 0));
            odd -= odd > 0 ? 1 : 0;
        }
        total += pot.amount;
    }
    finishHand(s, total);
}

HandRank bestHand(const HandState& s, int seat) {
    const auto cards = *s.knownCards(seat);
    std::vector<Card> seven(s.board.begin(), s.board.end());
    seven.push_back(cards[0]);
    seven.push_back(cards[1]);
    return evaluate(seven);
}

// The winners of a pot if every contender's cards are known (or only one contender is left).
std::optional<std::vector<int>> winnersFromCards(const HandState& s, const Pot& pot) {
    if (pot.eligible.size() == 1) {
        return pot.eligible;
    }
    HandRank best;
    std::vector<int> winners;
    for (const int seat : pot.eligible) {
        if (!s.knownCards(seat)) {
            return std::nullopt;
        }
        const HandRank r = bestHand(s, seat);
        if (winners.empty() || r > best) {
            best = r;
            winners = {seat};
        } else if (r == best) {
            winners.push_back(seat);
        }
    }
    return winners;
}

void decidePots(HandState& s) {
    bool allDecided = true;
    for (std::size_t p = 0; p < s.showdownPots.size(); ++p) {
        if (!s.potWinners[p]) {
            s.potWinners[p] = winnersFromCards(s, s.showdownPots[p]);
        }
        allDecided = allDecided && s.potWinners[p].has_value();
    }
    if (allDecided) {
        payOut(s);
    }
}

// Freezes the pots at showdown (or refreshes them after a stand-up), keeping any decision for
// a pot that did not change, then awards whatever the known cards decide.
void enterShowdown(HandState& s) {
    const std::vector<Pot> pots = s.pots();
    std::vector<std::optional<std::vector<int>>> winners(pots.size());
    for (std::size_t p = 0; p < pots.size() && p < s.showdownPots.size(); ++p) {
        if (pots[p] == s.showdownPots[p]) {
            winners[p] = s.potWinners[p];
        }
    }
    s.showdownPots = pots;
    s.potWinners = std::move(winners);
    decidePots(s);
}

void closeRound(HandState& s) {
    s.toAct.reset();
    returnUncalled(s);
    s.bettingClosed = true;
    if (s.street == Street::River) {
        s.street = Street::Showdown;
        enterShowdown(s);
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
    if (s.started && !s.toAct && !s.bettingClosed && !s.actionStarted && !s.complete &&
        postingComplete(s)) {
        advance(s, s.straddleSeat.value_or(s.bigBlindSeat >= 0 ? s.bigBlindSeat : s.button));
    }
}

// ---------------------------------------------------------------------------------------------
// Checks shared by several events.

Error checkInTable(const HandState& s, int seat) {
    if (!inTable(s, seat)) {
        return "seat " + std::to_string(seat + 1) + " is outside the table";
    }
    return std::nullopt;
}

Error checkSeat(const HandState& s, int seat) {
    if (auto err = checkInTable(s, seat)) {
        return err;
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
    if (!s.started || !postingComplete(s)) {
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

Error checkOccupied(const HandState& s, int seat) {
    if (auto err = checkInTable(s, seat)) {
        return err;
    }
    if (s.seat(seat).status == SeatStatus::Empty) {
        return seatLabel(seat) + " is empty";
    }
    return std::nullopt;
}

bool isPendingMoveTarget(const HandState& s, int seat) {
    for (int i = 0; i < s.config.seatCount; ++i) {
        if (s.seat(i).pendingMoveTo == seat) {
            return true;
        }
    }
    return false;
}

Error checkFreeSeat(const HandState& s, int seat) {
    if (auto err = checkInTable(s, seat)) {
        return err;
    }
    if (s.seat(seat).status != SeatStatus::Empty || isPendingMoveTarget(s, seat)) {
        return seatLabel(seat) + " is taken";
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

// ---------------------------------------------------------------------------------------------
// Posting.

// A WaitingForBB player posts a big blind to join this hand. The post is live.
Error joinWithBigBlind(HandState& s, const PostBlind& e) {
    SeatState& me = seatAt(s, e.seat);
    const Chips required = std::min(s.config.stakes.bigBlind, me.stack);
    if (e.amount != required) {
        return "to join, " + seatLabel(e.seat) + " posts a big blind of " + std::to_string(required);
    }
    me.status = SeatStatus::Active;
    me.dealtIn = true;
    ++s.playersDealt;
    commit(me, required, true);
    assignPositions(s);  // blind seats stay as they are
    return std::nullopt;
}

Error handle(HandState& s, const PostBlind& e) {
    if (auto err = checkInTable(s, e.seat)) {
        return err;
    }
    if (auto err = checkPostingWindow(s)) {
        return err;
    }
    if (auto err = startIfNeeded(s)) {
        return err;
    }
    SeatState& me = seatAt(s, e.seat);
    const Stakes& stakes = s.config.stakes;
    if (!me.dealtIn && me.status == SeatStatus::WaitingForBB && me.stack > 0 && !me.leaving) {
        if (auto err = joinWithBigBlind(s, e)) {
            return err;
        }
        s.toAct.reset();  // recomputed below, so the new player gets a turn in order
        s.bettingClosed = false;
    } else if (auto err = checkSeat(s, e.seat)) {
        return err;
    } else if (e.seat == s.smallBlindSeat && !s.smallBlindPosted) {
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
    if (auto err = startIfNeeded(s)) {
        return err;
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

Error handle(HandState& s, const PostDead& e) {
    if (auto err = checkInTable(s, e.seat)) {
        return err;
    }
    if (auto err = checkPostingWindow(s)) {
        return err;
    }
    if (auto err = startIfNeeded(s)) {
        return err;
    }
    if (auto err = checkSeat(s, e.seat)) {
        return err;
    }
    SeatState& me = seatAt(s, e.seat);
    if (e.amount <= 0) {
        return "a dead post must be more than 0";
    }
    if (e.amount > me.stack) {
        return seatLabel(e.seat) + " has only " + std::to_string(me.stack);
    }
    commit(me, e.amount, false);  // dead: in the pot, not toward the bet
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
        s.currentBet = me.streetCommitted;
        s.lastRaiseSize = minRaiseIncrementAfterStraddle(s.config.stakes, required);
    }
    advance(s, e.seat);  // the straddler keeps the option (hasActed stays false)
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------
// Cards and betting.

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
    if (s.street == Street::Showdown && !s.complete) {
        decidePots(s);
    }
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

// ---------------------------------------------------------------------------------------------
// Showdown.

Error handle(HandState& s, const Showdown& e) {
    if (auto err = checkSeat(s, e.seat)) {
        return err;
    }
    if (s.street != Street::Showdown && !s.complete) {
        return "cards are shown once the betting is over";
    }
    if (s.seat(e.seat).shown) {
        return seatLabel(e.seat) + " has already shown";
    }
    if (e.first == e.second) {
        return "the two cards must differ";
    }
    if (e.seat == s.config.heroSeat && s.heroCards) {
        const auto& h = *s.heroCards;
        const bool same = (h[0] == e.first && h[1] == e.second) || (h[0] == e.second && h[1] == e.first);
        if (!same) {
            return "hero holds " + toString(std::span<const Card>(h));
        }
    } else if (auto err = checkNewCards(s, {e.first, e.second})) {
        return err;
    }
    seatAt(s, e.seat).shown = std::array<Card, 2>{e.first, e.second};
    if (!s.complete) {
        decidePots(s);
    }
    return std::nullopt;
}

Error handle(HandState& s, const AwardPot& e) {
    if (s.complete) {
        return "the pot has already been awarded";
    }
    if (s.street != Street::Showdown) {
        return "pots are awarded at showdown";
    }
    if (e.pot < 0 || static_cast<std::size_t>(e.pot) >= s.showdownPots.size()) {
        return "there is no pot " + std::to_string(e.pot + 1);
    }
    const auto index = static_cast<std::size_t>(e.pot);
    if (s.potWinners[index]) {
        return "pot " + std::to_string(e.pot + 1) + " is already decided";
    }
    const Pot& pot = s.showdownPots[index];
    std::vector<int> winners = e.winners;
    std::sort(winners.begin(), winners.end());
    if (winners.empty() || std::adjacent_find(winners.begin(), winners.end()) != winners.end()) {
        return "name each winner once";
    }
    for (const int w : winners) {
        if (std::find(pot.eligible.begin(), pot.eligible.end(), w) == pot.eligible.end()) {
            return seatLabel(w) + " cannot win pot " + std::to_string(e.pot + 1);
        }
    }
    // Shown cards must not contradict the award: no named winner with shown cards may lose to
    // another shown hand in this pot, and named winners with shown cards must tie.
    std::optional<HandRank> bestShown;
    for (const int seat : pot.eligible) {
        if (s.knownCards(seat)) {
            const HandRank r = bestHand(s, seat);
            bestShown = bestShown ? std::max(*bestShown, r) : r;
        }
    }
    for (const int w : winners) {
        if (s.knownCards(w) && bestHand(s, w) != *bestShown) {
            return "the shown cards beat " + seatLabel(w) + " in pot " + std::to_string(e.pot + 1);
        }
    }
    s.potWinners[index] = winners;
    decidePots(s);
    return std::nullopt;
}

// ---------------------------------------------------------------------------------------------
// Table events.

// After a seat folds out of turn (stand-up): end the hand, or pass the action on if needed.
void afterOutOfTurnFold(HandState& s, int seat) {
    if (s.complete) {
        return;
    }
    if (s.street == Street::Showdown) {
        if (s.playersRemaining() == 1) {
            // Only one contender left: every pot goes to them.
            s.showdownPots.clear();
            s.potWinners.clear();
        }
        enterShowdown(s);
        return;
    }
    if (s.playersRemaining() == 1) {
        finishByFold(s);
        return;
    }
    if (s.toAct) {
        if (*s.toAct == seat) {
            advance(s, seat);
        } else if (!needsAction(s, *s.toAct)) {
            advance(s, *s.toAct);
        }
        return;
    }
    startBettingIfReady(s);
}

Error handle(HandState& s, const SitDown& e) {
    if (auto err = checkFreeSeat(s, e.seat)) {
        return err;
    }
    if (e.stack <= 0) {
        return "a new player needs chips";
    }
    SeatState& me = seatAt(s, e.seat);
    me = SeatState{};
    me.name = e.name;
    me.stack = e.stack;
    me.status = SeatStatus::WaitingForBB;
    if (!s.started) {
        recomputeSetup(s);
    }
    return std::nullopt;
}

Error handle(HandState& s, const StandUp& e) {
    if (auto err = checkOccupied(s, e.seat)) {
        return err;
    }
    SeatState& me = seatAt(s, e.seat);
    if (me.leaving) {
        return seatLabel(e.seat) + " has already stood up";
    }
    if (!s.started) {
        me = SeatState{};  // gone before the hand starts; their chips leave with them
        recomputeSetup(s);
        return std::nullopt;
    }
    me.leaving = true;
    if (me.dealtIn && !me.folded && !s.complete) {
        me.folded = true;  // chips already in stay in the pot
        afterOutOfTurnFold(s, e.seat);
    }
    return std::nullopt;
}

Error handle(HandState& s, const SetButton& e) {
    // The change itself is applied by replay() from the start of the hand.
    return checkInTable(s, e.seat);
}

Error handle(HandState& s, const SetBlinds& e) {
    if (auto err = checkInTable(s, e.bigBlindSeat)) {
        return err;
    }
    if (e.smallBlindSeat != -1) {
        return checkInTable(s, e.smallBlindSeat);
    }
    return std::nullopt;
}

Error handle(HandState& s, const MoveSeat& e) {
    if (auto err = checkOccupied(s, e.from)) {
        return err;
    }
    if (auto err = checkFreeSeat(s, e.to)) {
        return err;
    }
    if (s.seat(e.from).leaving || s.seat(e.from).pendingMoveTo >= 0) {
        return seatLabel(e.from) + " is already leaving or moving";
    }
    if (!s.started) {
        std::swap(seatAt(s, e.from), seatAt(s, e.to));
        recomputeSetup(s);
    } else {
        seatAt(s, e.from).pendingMoveTo = e.to;
    }
    return std::nullopt;
}

Error addChips(HandState& s, int seat, Chips amount) {
    if (auto err = checkOccupied(s, seat)) {
        return err;
    }
    if (amount <= 0) {
        return "the amount must be positive";
    }
    if (!s.started) {
        seatAt(s, seat).stack += amount;
        recomputeSetup(s);
    } else {
        seatAt(s, seat).pendingChips += amount;
    }
    return std::nullopt;
}

// The status a seat will have: the pending one if there is one.
SeatStatus statusAfter(const SeatState& me) { return me.pendingStatus.value_or(me.status); }

Error changeStatus(HandState& s, int seat, SeatStatus to) {
    SeatState& me = seatAt(s, seat);
    if (!s.started) {
        me.status = to;
        me.pendingStatus.reset();
        recomputeSetup(s);
    } else {
        me.pendingStatus = to;
    }
    return std::nullopt;
}

Error handle(HandState& s, const SitOut& e) {
    if (auto err = checkOccupied(s, e.seat)) {
        return err;
    }
    if (statusAfter(s.seat(e.seat)) == SeatStatus::SittingOut) {
        return seatLabel(e.seat) + " is already sitting out";
    }
    return changeStatus(s, e.seat, SeatStatus::SittingOut);
}

Error handle(HandState& s, const SitIn& e) {
    if (auto err = checkOccupied(s, e.seat)) {
        return err;
    }
    const SeatStatus to = e.waitForBigBlind ? SeatStatus::WaitingForBB : SeatStatus::Active;
    const SeatStatus now = statusAfter(s.seat(e.seat));
    if (now == to) {
        return seatLabel(e.seat) + (to == SeatStatus::Active ? " is already in" : " is already waiting for the big blind");
    }
    if (now == SeatStatus::Active && to == SeatStatus::WaitingForBB) {
        return seatLabel(e.seat) + " is not sitting out";
    }
    return changeStatus(s, e.seat, to);
}

Error handle(HandState& s, const Rebuy& e) { return addChips(s, e.seat, e.amount); }
Error handle(HandState& s, const AddOn& e) { return addChips(s, e.seat, e.amount); }

}  // namespace

HandState startHand(const TableState& table, const SetupOverrides& overrides) {
    HandState s;
    s.config = table.config;
    s.tableButton = table.button;
    s.overrides = overrides;
    for (int i = 0; i < table.config.seatCount; ++i) {
        const Seat& in = table.seats[static_cast<std::size_t>(i)];
        SeatState& out = seatAt(s, i);
        out.name = in.name;
        out.status = in.status;
        out.stack = in.stack;
        out.missedBlind = in.missedBlind;
    }
    s.lastRaiseSize = s.config.stakes.bigBlind;
    recomputeSetup(s);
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

Chips minRaiseIncrementAfterStraddle(const Stakes& stakes, Chips posted) {
    return posted == stakes.straddle ? stakes.straddle : stakes.bigBlind;
}

}  // namespace poker
