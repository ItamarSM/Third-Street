#pragma once

// Measured opponent tendencies, shrunk toward a stake-level prior (see docs/architecture.md,
// "Opponent modeling"). Counting is in hand_stats.h, priors in priors.h.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/state/table_config.h"

namespace poker {

enum class Stat : std::uint8_t {
    Vpip,            // put chips in voluntarily preflop
    Pfr,             // raised preflop
    ThreeBet,        // re-raised when facing exactly one raise preflop
    FoldToThreeBet,  // folded after raising first and facing a re-raise
    CBet,            // bet the flop as the last preflop raiser, when no one bet first
    FoldToCBet,      // folded to the preflop raiser's flop bet
    Aggression,      // bets and raises among bets, raises, calls and folds after the flop
    Wtsd,            // went to showdown after seeing the flop
};
inline constexpr int kStatCount = 8;

std::string_view statLabel(Stat stat) noexcept;  // "VPIP", "PFR", "3-bet", ...
std::string_view statKey(Stat stat) noexcept;    // "vpip", "pfr", "three_bet", ... (data files)
std::optional<Stat> parseStatKey(std::string_view key) noexcept;

// How often a player had the chance to do something, and how often they did it.
struct StatCount {
    int chances = 0;
    int times = 0;
    double share() const { return chances == 0 ? 0.0 : static_cast<double>(times) / chances; }
    StatCount& operator+=(const StatCount& o) {
        chances += o.chances;
        times += o.times;
        return *this;
    }
    friend bool operator==(const StatCount&, const StatCount&) = default;
};
using StatCounts = std::array<StatCount, kStatCount>;

// Small samples shrink toward the prior: (n * observed + k * prior) / (n + k), with n the
// chances seen. With no chances this is the prior; as n grows it approaches the observed share.
double shrink(const StatCount& count, double prior, double k);

struct PlayerStats {
    std::string name;
    int hands = 0;                        // hands dealt in
    StatCounts counts{};                  // what was seen
    std::array<double, kStatCount> prior{};   // the stake-level prior used
    std::array<double, kStatCount> shrunk{};  // what the advice uses
    friend bool operator==(const PlayerStats&, const PlayerStats&) = default;
};

// Bounds on how far stats may move the range models, from the priors file.
struct StatsLimits {
    double maxFactor = 1.0;          // a width or likelihood moves by at most this factor either way
    double tendencyMinFactor = 1.0;  // a stat must move a model at least this much to be named
    int tendencyMinChances = 10;     // ...and rest on at least this many chances
    bool placeholderPriors = false;
    friend bool operator==(const StatsLimits&, const StatsLimits&) = default;
};

// Stats of the players at the table, by seat. Empty seats and players with no record have none.
struct OpponentStats {
    std::array<std::optional<PlayerStats>, kMaxSeats> seats{};
    StatsLimits limits;
    const PlayerStats* forSeat(int seat) const {
        return seat >= 0 && seat < kMaxSeats && seats[static_cast<std::size_t>(seat)] ? &*seats[static_cast<std::size_t>(seat)]
                                                                                       : nullptr;
    }
    friend bool operator==(const OpponentStats&, const OpponentStats&) = default;
};

// How much a player's stat moves a model: shrunk / prior, clamped to [1/maxFactor, maxFactor].
// 1 when the prior is 0.
double statFactor(const PlayerStats& stats, Stat stat, const StatsLimits& limits);
// The same for calling preflop (VPIP minus PFR).
double callFactor(const PlayerStats& stats, const StatsLimits& limits);

}  // namespace poker
