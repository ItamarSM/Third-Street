#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/equity/range.h"
#include "core/opponent/opponent_stats.h"
#include "core/ranges/range_data.h"
#include "core/state/events.h"
#include "core/state/table_state.h"
#include "core/strategy/strategy_table.h"

namespace poker {

// Where an opponent's range comes from, worst step first:
//   Table      every narrowing step came from the strategy table
//   Heuristic  at least one step came from the heuristic models (preflop widths, postflop
//              likelihoods), or a step was undone as a contradiction
//   Fallback   nothing narrowed the range: any two cards
enum class RangeBasis : std::uint8_t { Table, Heuristic, Fallback };

std::string_view toString(RangeBasis basis) noexcept;  // "table", "heuristic", "fallback"

// One narrowing step, for the UI and tests.
// Appended to a preflop-widths step's action ("open (all-in, size not modelled)") when the raise
// was an all-in: the widths are per number of raises, not per size or stack depth.
inline constexpr std::string_view kAllInBySize = " (all-in, size not modelled)";

struct RangeStep {
    std::size_t eventIndex;
    std::string model;   // "strategy table", "preflop widths", "postflop likelihoods"
    std::string action;  // e.g. "open", "call", "check", "bet_large", "raise"
    double weightKept;   // share of the range's total weight left after the step (0..1)
    bool undone;         // true if the step would have emptied the range and was undone
    friend bool operator==(const RangeStep&, const RangeStep&) = default;
};

// How much one of the player's stats moved a range model (see opponent_stats.h, statFactor).
// For Stat::Vpip the factor is the calling factor (VPIP minus PFR).
struct StatEffect {
    Stat stat;
    double factor;
    friend bool operator==(const StatEffect&, const StatEffect&) = default;
};

struct OpponentRange {
    int seat;
    Range range;
    RangeBasis basis;
    std::optional<StrategySource> tableSource;  // set when a strategy-table step was used
    bool placeholder;  // a placeholder table or placeholder data file was used
    std::vector<RangeStep> steps;
    std::vector<StatEffect> statEffects;  // the player's stats that moved a model, strongest per stat
};

// What the estimator may use. Every part is optional; whatever is missing is skipped.
struct RangeModel {
    const StrategyTable* strategy = nullptr;       // preflop, first choice
    const PreflopOrder* order = nullptr;           // preflop fallback: needs order and widths
    const PreflopWidths* widths = nullptr;
    const PostflopActionModel* postflop = nullptr;  // after the flop
    // Measured stats by seat (M8a). A known player's preflop widths are scaled by their shrunk
    // stat over the prior (PFR for raising first, 3-bet facing one raise, fold to 3-bet for the
    // first raiser facing a re-raise, VPIP minus PFR for calling); after the flop, aggression
    // scales how often the weaker groups (medium made and below) bet and raise, and on the flop
    // fold to c-bet scales folding to a bet; each likelihood row is then renormalised. Every
    // factor is clamped to the limits' max_factor. Without stats for a seat nothing changes.
    const OpponentStats* stats = nullptr;
};

// Estimated ranges of every opponent still in the hand (dealt in, not folded), in seat order, as
// of the end of `events`. Pure and deterministic. Every opponent starts at any two cards (how the
// cards are dealt) and each action they take multiplies every combo's weight by how likely that
// combo is to take that action:
//   Preflop: the strategy table's frequency when the spot is in the table; otherwise the preflop
//   widths model: the hand order for the number of players dealt in, with "raise" taking the top
//   share and "call" (or a limp) the next share below it, edges blended over `softness`. A check
//   keeps the hands outside the raising share. An all-in counts as a raise or a call by what it
//   does.
//   After the flop: the postflop likelihood of the action for the combo's board group
//   (hand_groups.h), never below the floor. Bets and raises are small or large by the chips they
//   add relative to the pot before them; calls by the size of the bet faced.
// A step that would leave less than a millionth of the weight is undone and logged. Known cards
// are not removed here; computeEquity does that.
std::vector<OpponentRange> estimateOpponentRanges(const TableState& table, std::span<const Event> events,
                                                  int heroSeat, const RangeModel& model);

// An opponent who still has to answer a bet, with how likely each hand is to continue (call or
// raise) rather than fold.
struct PendingPlayer {
    int seat;
    std::array<double, kComboCount> stay{};  // 0 to 1 per combo
    // Table: from the strategy table; Heuristic: preflop widths or postflop likelihoods;
    // Fallback: no model covers the spot, so every hand stays (a full opponent).
    RangeBasis basis = RangeBasis::Fallback;
    bool placeholder = false;
    std::vector<StatEffect> statEffects;
};

// Opponents who, after `events`, face a bet they have not answered yet: dealt in, not folded,
// not all-in, with chips still to call. Put hero's planned action at the end of `events` to see
// who will face it (after a call, the blinds still to act; after a raise, everyone left).
// Their chance to continue, per hand:
//   Preflop: 1 minus the strategy table's fold frequency when the spot covers every hand;
//   otherwise the preflop widths for their position and the raises so far, continuing with the
//   hands that would call or raise (the top raise + call share), edges blended over `softness`.
//   After the flop: 1 minus the postflop fold likelihood for the hand's board group, facing a
//   small or large bet by the chips to call relative to the pot before the bet.
// Pure and deterministic; empty if the events conflict.
std::vector<PendingPlayer> playersYetToAct(const TableState& table, std::span<const Event> events, int heroSeat,
                                           const RangeModel& model);

}  // namespace poker
