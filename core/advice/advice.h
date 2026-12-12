#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/equity/equity.h"
#include "core/opponent/opponent_stats.h"
#include "core/ranges/range_data.h"
#include "core/random.h"
#include "core/state/events.h"
#include "core/state/table_state.h"
#include "core/strategy/strategy_table.h"

namespace poker {

enum class AdviceAction : std::uint8_t { Fold, Check, Call, Bet, Raise, AllIn };
enum class Confidence : std::uint8_t { Low, Medium, High };
enum class AdviceBasis : std::uint8_t { StrategyTable, EquityHeuristic };

std::string_view toString(AdviceAction action) noexcept;  // "fold", "check", ...
std::string_view toString(Confidence confidence) noexcept;  // "low", "medium", "high"

// One option of a mixed strategy, made legal for this spot.
struct MixOption {
    AdviceAction action;
    Chips amount;  // as in Advice::amount
    double frequency;
    friend bool operator==(const MixOption&, const MixOption&) = default;
};

struct Advice {
    AdviceAction action = AdviceAction::Fold;
    // Call: chips to call. Bet, Raise, AllIn: hero's street total after the action ("to").
    // Fold, Check: 0.
    Chips amount = 0;
    // Chips hero adds with this action divided by the pot before it (0 for fold and check).
    double potFraction = 0.0;
    // From the strategy table, largest frequency first; empty for equity advice.
    std::vector<MixOption> mix;

    std::optional<double> equity;          // hero's equity against the estimated ranges
    std::optional<double> requiredEquity;  // call / (pot + call), when facing a bet
    bool equityExact = false;
    std::uint64_t equityTrials = 0;
    double equityStandardError = 0.0;

    Confidence confidence = Confidence::Low;
    std::vector<std::string> confidenceNotes;  // why confidence is not higher
    std::string reason;                        // one line for the user

    AdviceBasis basis = AdviceBasis::EquityHeuristic;
    std::optional<StrategySource> strategySource;  // set when a strategy table was used
    std::string strategyTable;
    int strategyVersion = 0;
    // True when any placeholder data fed this advice (the action or the opponents' ranges), so
    // the UI must show a "placeholder strategy" label.
    bool placeholder = false;
    // The opponent tendency that changed the advice. Filled by the opponent model (M8).
    std::optional<std::string> tendency;

    friend bool operator==(const Advice&, const Advice&) = default;
};

// HEURISTIC settings for advice that does not come from a strategy table. These are design
// choices, not measured poker statistics; advice that uses them says so in its reason and gets
// Low confidence.
struct AdviceParameters {
    double betEquity = 0.60;           // bet when nobody has bet and equity is at least this
    double raiseEquity = 0.65;         // raise a bet when equity is at least this
    double perExtraOpponent = 0.05;    // added to both thresholds per opponent beyond the first
    double betPotFraction = 0.50;      // bet size as a share of the pot
    double raiseMultiple = 3.0;        // raise to this many times the current bet
    double jamStackToPot = 1.0;        // go all-in instead when stack-to-pot ratio is at most this
    // Added to the equity needed to call a bet after the flop when an opponent's range is the
    // "random" fallback (nothing could narrow it): equity against any two cards is overstated,
    // because players who bet after the flop rarely hold any two cards.
    double randomRangeCallPenalty = 0.10;
    // When advice needs two equity runs (call or check, and the planned bet or raise), each run
    // uses this share of EquityOptions::samples, to keep the time near one run's. Players still to
    // act need Monte Carlo; a run without them may still be exact.
    double twoRunSampleShare = 0.5;
};

struct AdviceInput {
    TableState table;              // the table at the start of the hand
    std::span<const Event> events;  // the hand so far
    OpponentStats stats;            // unused until M8
    const StrategyTable* strategy = nullptr;  // optional
    // Range estimation data (see range_estimate.h); each is optional. Without them opponents
    // the strategy table does not cover keep the "random" fallback.
    const PreflopOrder* preflopOrder = nullptr;
    const PreflopWidths* preflopWidths = nullptr;
    const PostflopActionModel* postflopModel = nullptr;
    EquityOptions equityOptions;
    AdviceParameters parameters;
    // Pick an action from the strategy table's mix at random (with the Rng) instead of the most
    // frequent one, so hero's play stays balanced. The mix is shown either way.
    bool randomPick = false;
};

// Advice for hero's next action, or nullopt when it is not hero's turn, hero's cards are not
// known, or the hand has a conflict to fix first. Pure: the same input and Rng state always give
// the same advice; the Rng is only used for Monte Carlo equity and the random pick.
//
// Preflop, when the spot is in the strategy table, the advice follows the table (most frequent
// action, or a random pick from its mix), with sizes converted to chips and made legal. Otherwise
// (after the flop, no table, or the spot is missing) it compares hero's equity against the
// estimated ranges (see range_estimate.h) with the pot odds and the AdviceParameters.
std::optional<Advice> advise(const AdviceInput& input, Rng& rng);

}  // namespace poker
