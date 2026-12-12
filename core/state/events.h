#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/cards/card.h"
#include "core/state/chips.h"

namespace poker {

// A hand is an ordered list of these events; the hand state is always recomputed by
// replaying them (see replay.h). Seats are 0-based indexes.

// Small or big blind. Which one is decided by the seat; amount must equal the blind, or the
// whole stack if the seat has less.
struct PostBlind {
    int seat;
    Chips amount;
    friend bool operator==(const PostBlind&, const PostBlind&) = default;
};
// Dead money: counts toward the pot but not toward the bet to match.
struct Ante {
    int seat;
    Chips amount;
    friend bool operator==(const Ante&, const Ante&) = default;
};
// Optional live straddle by the first seat after the big blind, before any action.
struct Straddle {
    int seat;
    Chips amount;
    friend bool operator==(const Straddle&, const Straddle&) = default;
};
// Dead money posted by hand, for example a blind a returning player owes (M9). It goes into
// the pot but is not a bet: it does not count toward the amount to call, and is not voluntary.
// Allowed for a seat dealt in, from before the first post until the action starts.
struct PostDead {
    int seat;
    Chips amount;
    friend bool operator==(const PostDead&, const PostDead&) = default;
};
// Hero's hole cards; hero's seat comes from the TableConfig.
struct DealHero {
    Card first;
    Card second;
    friend bool operator==(const DealHero&, const DealHero&) = default;
};
struct Fold {
    int seat;
    friend bool operator==(const Fold&, const Fold&) = default;
};
struct Check {
    int seat;
    friend bool operator==(const Check&, const Check&) = default;
};
// Matches the current bet, capped at the seat's stack. Carries no amount on purpose, so the
// amount follows any edit to earlier events.
struct Call {
    int seat;
    friend bool operator==(const Call&, const Call&) = default;
};
// First bet on a street. `to` is the seat's total for this street.
struct Bet {
    int seat;
    Chips to;
    friend bool operator==(const Bet&, const Bet&) = default;
};
// Raise to a street total of `to`.
struct Raise {
    int seat;
    Chips to;
    friend bool operator==(const Raise&, const Raise&) = default;
};
// Puts the whole stack in: a call, bet or raise depending on the amount.
struct AllIn {
    int seat;
    friend bool operator==(const AllIn&, const AllIn&) = default;
};
// Flop (3 cards), turn (1) or river (1).
struct Board {
    std::vector<Card> cards;
    friend bool operator==(const Board&, const Board&) = default;
};

// A seat shows its hole cards once the betting is over (at showdown, or after winning
// uncontested). Hero's own cards are already known from DealHero.
struct Showdown {
    int seat;
    Card first;
    Card second;
    friend bool operator==(const Showdown&, const Showdown&) = default;
};
// Awards pot `pot` (0 = main pot, then side pots in order) to `winners` (more than one splits
// it). Only needed when the shown cards cannot decide the pot, for example when a hand is
// mucked unseen.
struct AwardPot {
    int pot;
    std::vector<int> winners;
    friend bool operator==(const AwardPot&, const AwardPot&) = default;
};

// Table events: allowed at any time. Before the first blind or ante is posted they change
// this hand; after that, chip and seat changes wait for the next hand (see next_hand.h).

// A new player takes an empty seat. They wait for the big blind, or post one to join.
struct SitDown {
    int seat;
    std::string name;
    Chips stack;
    friend bool operator==(const SitDown&, const SitDown&) = default;
};
// The player leaves. Mid-hand their cards fold and their chips already in stay in the pot.
struct StandUp {
    int seat;
    friend bool operator==(const StandUp&, const StandUp&) = default;
};
// Corrects the button for this hand. replay() applies the latest SetButton from the start of
// the hand and revalidates every event.
struct SetButton {
    int seat;
    friend bool operator==(const SetButton&, const SetButton&) = default;
};
// Corrects the blind seats for this hand, like SetButton. smallBlindSeat -1 means a dead
// small blind (nobody posts it).
struct SetBlinds {
    int smallBlindSeat;
    int bigBlindSeat;
    friend bool operator==(const SetBlinds&, const SetBlinds&) = default;
};
struct MoveSeat {
    int from;
    int to;
    friend bool operator==(const MoveSeat&, const MoveSeat&) = default;
};
struct Rebuy {
    int seat;
    Chips amount;
    friend bool operator==(const Rebuy&, const Rebuy&) = default;
};
struct AddOn {
    int seat;
    Chips amount;
    friend bool operator==(const AddOn&, const AddOn&) = default;
};
// The player sits out: not dealt in until they come back (M9). Before the first post it
// changes this hand; after that, from the next hand.
struct SitOut {
    int seat;
    friend bool operator==(const SitOut&, const SitOut&) = default;
};
// The player comes back: dealt in again (Active), or, with waitForBigBlind, waiting for the
// big blind like a new player. Nothing is posted automatically; a missed blind is posted by
// hand with PostDead or PostBlind if the game needs it. Timing as SitOut.
struct SitIn {
    int seat;
    bool waitForBigBlind = false;
    friend bool operator==(const SitIn&, const SitIn&) = default;
};

using Event = std::variant<PostBlind, Ante, Straddle, DealHero, Fold, Check, Call, Bet, Raise,
                           AllIn, Board, Showdown, AwardPot, SitDown, StandUp, SetButton,
                           SetBlinds, MoveSeat, Rebuy, AddOn, PostDead, SitOut, SitIn>;

// True for SitDown, StandUp, SetButton, SetBlinds, MoveSeat, Rebuy, AddOn, SitOut and SitIn.
bool isTableEvent(const Event& event);

// The seat an event belongs to, if any.
std::optional<int> seatOf(const Event& event);

// Human-readable form, e.g. "seat 4 raises to 12", "flop Qh Jd 3c".
std::string describe(const Event& event);

}  // namespace poker
