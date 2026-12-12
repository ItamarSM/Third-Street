#pragma once

// Stake-level priors for the opponent stats, and the limits on how far stats move the range
// models (data/opponent/priors_placeholder.txt).
//
//   format opponent-priors 1
//   max_factor 1.6           stats move a width or likelihood by at most this factor either way
//   tendency_min_factor 1.15 the advice names a stat only if it moved a model at least this much
//   tendency_min_chances 10  ...and the player had at least this many chances for it (default 10)
//   band 2                   priors for big blinds up to 2 chips ("band *" is the default, required)
//   vpip 0.28 20             <stat key> <prior share 0 to 1> <k: weight of the prior in hands>
//
// Optional, for the stats fed by automatic notes (all four lines, or none: then notes move
// nothing):
//   note river_bluff 0.30 10 <note stat key> <prior share> <k>
//   note slow_play 0.20 10
//   note_half_life 200       a note's weight halves every this many hands the player plays after it
//   note_cap 0.15            notes alone move a note stat at most this far from its prior
//
// Every band must list all eight stats. Bands are tried in file order; the first whose limit is
// at least the big blind is used, else "*".

#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/opponent/opponent_stats.h"
#include "core/state/chips.h"

namespace poker {

class PriorsError : public std::runtime_error {
public:
    explicit PriorsError(const std::string& message) : std::runtime_error(message) {}
};

struct StatPrior {
    double value = 0.0;
    double k = 0.0;
    friend bool operator==(const StatPrior&, const StatPrior&) = default;
};

class OpponentPriors {
public:
    static OpponentPriors parse(std::string_view text, const std::string& sourceName);
    static OpponentPriors load(const std::string& path);

    const std::array<StatPrior, kStatCount>& forBigBlind(Chips bigBlind) const;
    StatsLimits limits() const;
    bool placeholder() const { return placeholder_; }

private:
    struct Band {
        std::optional<Chips> upTo;  // nullopt: "*"
        std::array<StatPrior, kStatCount> stats{};
    };
    std::vector<Band> bands_;
    double maxFactor_ = 1.0;
    double tendencyMinFactor_ = 1.0;
    int tendencyMinChances_ = 10;
    bool placeholder_ = false;
    std::array<std::optional<StatPrior>, kNoteStatCount> notePriors_{};
    std::optional<double> noteHalfLife_;
    std::optional<double> noteCap_;

public:
    bool hasNoteStats() const { return notePriors_[0] && notePriors_[1] && noteHalfLife_ && noteCap_; }
    // A note's weight after the player has played `handsSince` more hands (1 for a new note).
    double noteWeight(int handsSince) const;
    const std::array<std::optional<StatPrior>, kNoteStatCount>& notePriors() const { return notePriors_; }
    double noteCap() const { return noteCap_.value_or(0.0); }
};

// A player's stats from their counts: each stat shrunk toward the prior for the table's stakes.
// Note stats are shrunk the same way from their weighted counts, then kept within note_cap of
// the prior.
PlayerStats makePlayerStats(std::string name, int hands, const StatCounts& counts, const OpponentPriors& priors,
                            Chips bigBlind, const NoteCounts& noteCounts = {});

}  // namespace poker
