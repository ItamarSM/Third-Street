#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "core/cards/card.h"
#include "core/cards/card_set.h"
#include "core/state/chips.h"
#include "core/state/position.h"
#include "core/state/table_config.h"
#include "core/state/table_state.h"

namespace poker {

// Showdown means the betting is over and the board is complete.
enum class Street : std::uint8_t { Preflop, Flop, Turn, River, Showdown };

std::string_view toString(Street street) noexcept;

struct SeatState {
    std::string name;
    SeatStatus status = SeatStatus::Empty;
    Chips stack = 0;            // chips behind (not yet committed)
    Chips streetCommitted = 0;  // put in on the current street (blinds and straddle count)
    Chips handCommitted = 0;    // put in during the whole hand, antes included
    bool dealtIn = false;
    bool folded = false;
    bool allIn = false;
    bool postedAnte = false;
    bool hasActed = false;        // acted voluntarily on this street (posting does not count)
    Chips levelAtLastAction = 0;  // the bet level right after this seat last acted
    std::optional<Position> position;

    friend bool operator==(const SeatState&, const SeatState&) = default;
};

struct UncalledReturn {
    int seat;
    Chips amount;
    Street street;
    friend bool operator==(const UncalledReturn&, const UncalledReturn&) = default;
};

struct Payout {
    int seat;
    Chips amount;
    friend bool operator==(const Payout&, const Payout&) = default;
};

// A post the hand still needs before voluntary action can start.
struct RequiredPost {
    enum class Kind : std::uint8_t { Ante, SmallBlind, BigBlind };
    int seat;
    Kind kind;
    Chips amount;
    friend bool operator==(const RequiredPost&, const RequiredPost&) = default;
};

// What the seat to act may do. Amounts for bet and raise are street totals ("to").
struct LegalActions {
    std::optional<int> seat;  // nullopt: nobody is to act
    bool fold = false;
    bool check = false;
    bool call = false;
    Chips callAmount = 0;  // capped at the stack
    bool bet = false;
    bool raise = false;
    Chips minTo = 0;  // smallest legal bet/raise total (all-in may be less, see allIn)
    Chips maxTo = 0;  // the seat's whole stack as a street total
    bool allIn = false;
    bool straddle = false;

    friend bool operator==(const LegalActions&, const LegalActions&) = default;
};

// Compact form for tests and logs, e.g. "fold call 4 raise 8..100 allin", or "none".
std::string describe(const LegalActions& legal);

// Derived state of one hand. Only produced by startHand() and applyEvent() (see rules.h); never
// edit it directly.
struct HandState {
    TableConfig config;
    int button = 0;
    int smallBlindSeat = -1;  // -1: no small blind this hand
    int bigBlindSeat = -1;
    std::array<SeatState, kMaxSeats> seats{};
    int playersDealt = 0;  // fixed when the hand starts; picks the strategy tables

    std::optional<std::array<Card, 2>> heroCards;
    std::vector<Card> board;

    Street street = Street::Preflop;
    bool smallBlindPosted = false;
    bool bigBlindPosted = false;
    std::optional<int> straddleSeat;
    bool actionStarted = false;  // a voluntary action has happened

    std::optional<int> toAct;
    bool bettingClosed = false;  // current street's betting is over
    Chips currentBet = 0;        // the street total every seat must match
    Chips lastRaiseSize = 0;     // size of the last full bet or raise on this street

    bool complete = false;  // pot awarded
    Chips finalPot = 0;
    std::vector<Payout> payouts;
    std::vector<UncalledReturn> uncalledReturned;

    friend bool operator==(const HandState&, const HandState&) = default;

    const SeatState& seat(int index) const { return seats[static_cast<std::size_t>(index)]; }

    // Chips in the middle (0 once awarded).
    Chips pot() const;
    // Dealt in and not folded.
    int playersRemaining() const;
    // Dealt in, not folded, not all-in.
    int playersAbleToAct() const;
    Chips amountToCall(int seat) const;
    LegalActions legalActions() const;
    // Posts still missing before action can start (antes, then blinds).
    std::vector<RequiredPost> requiredPosts() const;
    // The seat's stack, capped at the largest stack among other players still in the hand.
    Chips effectiveStack(int seat) const;
    // effectiveStack(seat) / pot(); 0 when the pot is empty.
    double stackToPotRatio(int seat) const;
    // Hero's cards and the board.
    CardSet usedCards() const;
};

}  // namespace poker
