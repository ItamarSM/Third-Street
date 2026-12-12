#include "core/opponent/priors.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker {

namespace {

[[noreturn]] void fail(const std::string& name, int line, const std::string& message) {
    throw PriorsError(line > 0 ? name + ":" + std::to_string(line) + ": " + message : name + ": " + message);
}

double number(const std::string& name, int line, std::string_view text, double lowest, double highest,
              const char* range) {
    const auto v = parseDecimal(text);
    if (!v || *v < lowest || *v > highest) fail(name, line, "'" + std::string(text) + "' must be a number from " + range);
    return *v;
}

}  // namespace

OpponentPriors OpponentPriors::parse(std::string_view text, const std::string& name) {
    OpponentPriors p;
    p.placeholder_ = text.rfind("# PLACEHOLDER", 0) == 0;
    bool format = false;
    std::vector<std::array<bool, kStatCount>> seen;
    forEachLine(text, [&](int n, std::string_view raw) {
        const auto w = splitWords(stripComment(raw));
        if (w.empty()) return;
        if (!format) {
            if (w.size() != 3 || w[0] != "format" || w[1] != "opponent-priors") fail(name, n, "the first line must be 'format opponent-priors 1'");
            if (w[2] != "1") fail(name, n, "the file uses format version " + std::string(w[2]) + "; this app reads version 1");
            format = true;
            return;
        }
        if (w[0] == "max_factor" && w.size() == 2) {
            p.maxFactor_ = number(name, n, w[1], 1.0, 10.0, "1 to 10");
            return;
        }
        if (w[0] == "tendency_min_factor" && w.size() == 2) {
            p.tendencyMinFactor_ = number(name, n, w[1], 1.0, 10.0, "1 to 10");
            return;
        }
        if (w[0] == "tendency_min_chances" && w.size() == 2) {
            const auto v = parseInt(w[1]);
            if (!v || *v < 0 || *v > 100000) fail(name, n, "'" + std::string(w[1]) + "' must be a whole number from 0 to 100000");
            p.tendencyMinChances_ = *v;
            return;
        }
        if (w[0] == "note" && w.size() == 4) {
            const std::optional<NoteStat> stat = w[1] == "river_bluff" ? std::optional(NoteStat::RiverBluff)
                                                 : w[1] == "slow_play" ? std::optional(NoteStat::SlowPlay)
                                                                       : std::nullopt;
            if (!stat) fail(name, n, "unknown note stat '" + std::string(w[1]) + "' (river_bluff or slow_play)");
            p.notePriors_[static_cast<std::size_t>(*stat)] =
                StatPrior{number(name, n, w[2], 0.0, 1.0, "0 to 1"), number(name, n, w[3], 0.0, 10000.0, "0 to 10000")};
            return;
        }
        if (w[0] == "note_half_life" && w.size() == 2) {
            p.noteHalfLife_ = number(name, n, w[1], 1.0, 100000.0, "1 to 100000");
            return;
        }
        if (w[0] == "note_cap" && w.size() == 2) {
            p.noteCap_ = number(name, n, w[1], 0.0, 1.0, "0 to 1");
            return;
        }
        if (w[0] == "band" && w.size() == 2) {
            Band b;
            if (w[1] != "*") {
                const auto limit = parseInt(w[1]);
                if (!limit || *limit <= 0) fail(name, n, "a band limit must be a whole number of chips above 0, or *");
                b.upTo = *limit;
            }
            p.bands_.push_back(b);
            seen.push_back({});
            return;
        }
        if (const auto stat = parseStatKey(w[0]); stat && w.size() == 3) {
            if (p.bands_.empty()) fail(name, n, "a stat line must follow a 'band' line");
            const auto i = static_cast<std::size_t>(*stat);
            p.bands_.back().stats[i] = {number(name, n, w[1], 0.0, 1.0, "0 to 1"), number(name, n, w[2], 0.0, 10000.0, "0 to 10000")};
            seen.back()[i] = true;
            return;
        }
        fail(name, n, "unknown line '" + std::string(stripComment(raw)) + "'");
    });
    if (!format) fail(name, 0, "the file has no 'format' line");
    bool hasDefault = false;
    for (std::size_t b = 0; b < p.bands_.size(); ++b) {
        hasDefault = hasDefault || !p.bands_[b].upTo;
        for (int s = 0; s < kStatCount; ++s) {
            if (!seen[b][static_cast<std::size_t>(s)]) {
                const std::string band = p.bands_[b].upTo ? std::to_string(*p.bands_[b].upTo) : "*";
                fail(name, 0, "band " + band + " has no '" + std::string(statKey(static_cast<Stat>(s))) + "' line");
            }
        }
    }
    if (!hasDefault) fail(name, 0, "a 'band *' default is needed");
    const int noteLines = (p.notePriors_[0] ? 1 : 0) + (p.notePriors_[1] ? 1 : 0) + (p.noteHalfLife_ ? 1 : 0) + (p.noteCap_ ? 1 : 0);
    if (noteLines != 0 && noteLines != 4) {
        fail(name, 0, "note stats need all of 'note river_bluff', 'note slow_play', 'note_half_life' and 'note_cap'");
    }
    return p;
}

OpponentPriors OpponentPriors::load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw PriorsError(path + ": cannot be read");
    std::ostringstream text;
    text << in.rdbuf();
    const auto slash = path.find_last_of("/\\");
    return parse(text.str(), slash == std::string::npos ? path : path.substr(slash + 1));
}

const std::array<StatPrior, kStatCount>& OpponentPriors::forBigBlind(Chips bigBlind) const {
    for (const Band& b : bands_) {
        if (b.upTo && bigBlind <= *b.upTo) return b.stats;
    }
    for (const Band& b : bands_) {
        if (!b.upTo) return b.stats;
    }
    throw PriorsError("no default band");  // parse() guarantees one
}

double OpponentPriors::noteWeight(int handsSince) const {
    if (!noteHalfLife_) return 0.0;
    return std::pow(0.5, static_cast<double>(std::max(0, handsSince)) / *noteHalfLife_);
}

StatsLimits OpponentPriors::limits() const {
    StatsLimits l;
    l.maxFactor = maxFactor_;
    l.tendencyMinFactor = tendencyMinFactor_;
    l.tendencyMinChances = tendencyMinChances_;
    l.placeholderPriors = placeholder_;
    return l;
}

PlayerStats makePlayerStats(std::string name, int hands, const StatCounts& counts, const OpponentPriors& priors,
                            Chips bigBlind, const NoteCounts& noteCounts) {
    PlayerStats s;
    s.name = std::move(name);
    s.hands = hands;
    s.counts = counts;
    const auto& band = priors.forBigBlind(bigBlind);
    for (std::size_t i = 0; i < kStatCount; ++i) {
        s.prior[i] = band[i].value;
        s.shrunk[i] = shrink(counts[i], band[i].value, band[i].k);
    }
    if (priors.hasNoteStats()) {
        s.hasNoteStats = true;
        s.noteCounts = noteCounts;
        for (std::size_t i = 0; i < kNoteStatCount; ++i) {
            const StatPrior& prior = *priors.notePriors()[i];
            const WeightedCount& c = noteCounts[i];
            const double shrunk = c.chances + prior.k > 0.0 ? (c.times + prior.k * prior.value) / (c.chances + prior.k) : prior.value;
            s.notePrior[i] = prior.value;
            s.noteShrunk[i] = std::clamp(shrunk, prior.value - priors.noteCap(), prior.value + priors.noteCap());
        }
    }
    return s;
}

}  // namespace poker
