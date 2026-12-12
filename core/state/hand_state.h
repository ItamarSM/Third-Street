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
    std::optional<std::array<Card, 2>> shown;  // cards shown at showdown

    // Table changes made after the hand started; startNextHand() applies them.
    bool leaving = false;     // stood up: the seat is empty next hand
    Chips pendingChips = 0;   // rebuys and add-ons
    int pendingMoveTo = -1;   // MoveSeat target
    std::optional<SeatStatus> pendingStatus;  // SitOut / SitIn after the hand started

    // From the table: the blinds passed this seat while it sat out (a hint only, M9).
    bool missedBlind = false;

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

// A main or side pot and the seats that can win it (ascending seat order).
struct Pot {
    Chips amount = 0;
    std::vector<int> eligible;
    friend bool operator==(const Pot&, const Pot&) = default;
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

struct BlindSeats {
    int smallBlind;  // -1: dead small blind
    int bigBlind;
    friend bool operator==(const BlindSeats&, const BlindSeats&) = default;
};

// Corrections to the hand's setup from SetButton / SetBlinds events (see replay.h).
struct SetupOverrides {
    std::optional<int> button;
    std::optional<BlindSeats> blinds;
    friend bool operator==(const SetupOverrides&, const SetupOverrides&) = default;
};

// Why the hand cannot start as set up, and which kind of event can fix it.
struct SetupProblem {
    enum class Source : std::uint8_t { Table, Button, Blinds };
    Source source;
    std::string message;
    friend bool operator==(const SetupProblem&, const SetupProblem&) = default;
};

// Derived state of one hand. Only produced by startHand() and applyEvent() (see rules.h);
// never edit it directly.
struct HandState {
    TableConfig config;
    int tableButton = 0;  // the button from the TableState
    SetupOverrides overrides;
    std::optional<SetupProblem> setupProblem;  // checked when the first blind or ante is posted

    int button = 0;
    int smallBlindSeat = -1;  // -1: no small blind this hand
    int bigBlindSeat = -1;
    std::array<SeatState, kMaxSeats> seats{};
    int playersDealt = 0;  // fixed once action starts; picks the strategy tables

    std::optional<std::array<Card, 2>> heroCards;
    std::vector<Card> board;

    Street street = Street::Preflop;
    bool started = false;  // the first blind or ante has been posted
    bool smallBlindPosted = false;
    bool bigBlindPosted = false;
    std::optional<int> straddleSeat;
    bool actionStarted = false;  // a voluntary action has happened

    std::optional<int> toAct;
    bool bettingClosed = false;  // current street's betting is over
    Chips currentBet = 0;        // the street total every seat must match
    Chips lastRaiseSize = 0;     // size of the last full bet or raise on this street

    // Set when the hand reaches showdown: the pots then, and each pot's winners once known.
    std::vector<Pot> showdownPots;
    std::vector<std::optional<std::vector<int>>> potWinners;

    bool complete = false;  // all pots awarded
    Chips finalPot = 0;
    std::vector<Payout> payouts;  // ascending seat order
    std::vector<UncalledReturn> uncalledReturned;

    friend bool operator==(const HandState&, const HandState&) = default;

    const SeatState& seat(int index) const { return seats[static_cast<std::size_t>(index)]; }

    // Chips in the middle (0 once awarded).
    Chips pot() const;
    // Main pot first, then side pots, from what each seat has put in so far. Mid-round, a seat
    // that is not all-in stays eligible for every pot because it can still match the bet.
    std::vector<Pot> pots() const;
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
    // Like effectiveStack, but with stacks as they were when the hand started (chips behind
    // plus chips put in), while the hand is in progress. Strategy tables are keyed by this.
    Chips startingEffectiveStack(int seat) const;
    // effectiveStack(seat) / pot(); 0 when the pot is empty.
    double stackToPotRatio(int seat) const;
    // Hole cards known for the seat: shown cards, or hero's own cards.
    std::optional<std::array<Card, 2>> knownCards(int seat) const;
    // Hero's cards, the board and every shown hand.
    CardSet usedCards() const;
};

}  // namespace poker
