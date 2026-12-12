#pragma once

// Counting one hand's stat chances and actions per seat. Pure: stats for a player are the sum
// over their hands, so editing a hand and counting it again reverses and reapplies its stats.
//
// Definitions (each counted at most once per hand, except Aggression):
//   VPIP, PFR      chance: the seat had a preflop decision (a big blind who is folded to has
//                  none: a walk). VPIP: it called, bet or raised preflop (posting does not
//                  count); PFR: it raised.
//   3-bet          chance: its first decision facing exactly one raise, not its own; did: raised.
//   Fold to 3-bet  chance: it made the first raise and then faced a re-raise; did: folded.
//   C-bet          chance: it made the last preflop raise and, on the flop, nobody had bet
//                  before its first decision; did: bet.
//   Fold to c-bet  chance: its first flop decision facing that c-bet (no raise since); did: folded.
//   Aggression     after the flop, every bet or raise (did) among bets, raises, calls and folds
//                  (chances); checks are not counted.
//   WTSD           chance: it saw the flop and the hand is complete; did: it reached the showdown.
// Events after a conflict are not counted.

#include <array>
#include <span>

#include "core/opponent/opponent_stats.h"
#include "core/state/events.h"
#include "core/state/table_state.h"

namespace poker {

struct HandCounts {
    std::array<StatCounts, kMaxSeats> seats{};
    std::array<bool, kMaxSeats> dealtIn{};
};

HandCounts countHand(const TableState& table, std::span<const Event> events);

}  // namespace poker
