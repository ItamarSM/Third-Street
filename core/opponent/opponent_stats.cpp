#include "core/opponent/opponent_stats.h"

#include <algorithm>

namespace poker {

namespace {

struct StatName {
    Stat stat;
    std::string_view label;
    std::string_view key;
};

constexpr std::array<StatName, kStatCount> kNames{{
    {Stat::Vpip, "VPIP", "vpip"},
    {Stat::Pfr, "PFR", "pfr"},
    {Stat::ThreeBet, "3-bet", "three_bet"},
    {Stat::FoldToThreeBet, "Fold to 3-bet", "fold_to_three_bet"},
    {Stat::CBet, "C-bet", "cbet"},
    {Stat::FoldToCBet, "Fold to c-bet", "fold_to_cbet"},
    {Stat::Aggression, "Aggression", "aggression"},
    {Stat::Wtsd, "WTSD", "wtsd"},
}};

double clampFactor(double f, const StatsLimits& limits) {
    const double m = std::max(1.0, limits.maxFactor);
    return std::clamp(f, 1.0 / m, m);
}

}  // namespace

std::string_view statLabel(Stat stat) noexcept { return kNames[static_cast<std::size_t>(stat)].label; }
std::string_view statKey(Stat stat) noexcept { return kNames[static_cast<std::size_t>(stat)].key; }

std::optional<Stat> parseStatKey(std::string_view key) noexcept {
    for (const auto& n : kNames) {
        if (n.key == key) return n.stat;
    }
    return std::nullopt;
}

std::string_view noteStatLabel(NoteStat stat) noexcept { return stat == NoteStat::RiverBluff ? "River bluffs" : "Slow-plays"; }
std::string_view noteStatKey(NoteStat stat) noexcept { return stat == NoteStat::RiverBluff ? "river_bluff" : "slow_play"; }

double noteFactor(const PlayerStats& stats, NoteStat stat, const StatsLimits& limits) {
    const auto i = static_cast<std::size_t>(stat);
    if (!stats.hasNoteStats || stats.notePrior[i] <= 0.0) return 1.0;
    return clampFactor(stats.noteShrunk[i] / stats.notePrior[i], limits);
}

double shrink(const StatCount& count, double prior, double k) {
    const double n = count.chances;
    if (n + k <= 0.0) return prior;
    return (count.times + k * prior) / (n + k);
}

double statFactor(const PlayerStats& stats, Stat stat, const StatsLimits& limits) {
    const auto i = static_cast<std::size_t>(stat);
    if (stats.prior[i] <= 0.0) return 1.0;
    return clampFactor(stats.shrunk[i] / stats.prior[i], limits);
}

double callFactor(const PlayerStats& stats, const StatsLimits& limits) {
    const auto v = static_cast<std::size_t>(Stat::Vpip);
    const auto p = static_cast<std::size_t>(Stat::Pfr);
    const double prior = stats.prior[v] - stats.prior[p];
    if (prior <= 0.0) return 1.0;
    return clampFactor(std::max(0.0, stats.shrunk[v] - stats.shrunk[p]) / prior, limits);
}

}  // namespace poker
