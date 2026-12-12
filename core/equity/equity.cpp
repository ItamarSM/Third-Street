#include "core/equity/equity.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/equity/hand_evaluator.h"

namespace poker {

namespace {

constexpr std::size_t kMaxOpponents = 8;

struct WeightedCombo {
    std::uint64_t mask;  // the combo's two cards as CardSet bits
    double weight;
};

// An opponent's possible hands once known cards are removed.
struct PreparedRange {
    std::vector<WeightedCombo> combos;
    std::vector<double> stay;  // per combo, chance to stay in; empty: always stays
    std::vector<double> cumulative;  // running total of weights, for sampling
    double total = 0.0;
};

std::uint64_t choose(std::uint64_t n, std::uint64_t k) {
    if (k > n) {
        return 0;
    }
    std::uint64_t r = 1;
    for (std::uint64_t i = 1; i <= k; ++i) {
        r = r * (n - k + i) / i;
    }
    return r;
}

std::uint64_t saturatingMul(std::uint64_t a, std::uint64_t b) {
    if (a != 0 && b > std::numeric_limits<std::uint64_t>::max() / a) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return a * b;
}

// Adds one finished deal to the totals: who has the best hand, and how the pot splits.
struct Tally {
    std::vector<double> share;  // weighted pot share per player
    double heroWin = 0.0;
    double heroTie = 0.0;
    double weight = 0.0;

    explicit Tally(std::size_t players) : share(players, 0.0) {}

    // Returns hero's share of this deal (0..1).
    double add(std::span<const std::uint64_t> holes, std::uint64_t boardMask, double w,
               std::span<HandRank> ranks) {
        HandRank best;
        int winners = 0;
        for (std::size_t p = 0; p < holes.size(); ++p) {
            ranks[p] = evaluate(CardSet(holes[p] | boardMask));
            if (p == 0 || ranks[p] > best) {
                best = ranks[p];
                winners = 1;
            } else if (ranks[p] == best) {
                ++winners;
            }
        }
        const double each = 1.0 / winners;
        double heroShare = 0.0;
        for (std::size_t p = 0; p < holes.size(); ++p) {
            if (ranks[p] == best) {
                share[p] += w * each;
                if (p == 0) {
                    heroShare = each;
                }
            }
        }
        if (heroShare > 0.0) {
            (winners == 1 ? heroWin : heroTie) += w * heroShare;
        }
        weight += w;
        return heroShare;
    }
};

class Calculator {
public:
    Calculator(const std::array<Card, 2>& hero, std::span<const Range> opponents,
               std::span<const Card> board, CardSet dead) {
        if (opponents.empty() || opponents.size() > kMaxOpponents) {
            throw EquityError("equity needs 1 to 8 opponents");
        }
        if (board.size() != 0 && board.size() != 3 && board.size() != 4 && board.size() != 5) {
            throw EquityError("the board must have 0, 3, 4 or 5 cards");
        }
        CardSet known;
        const auto addKnown = [&](Card c) {
            if (!known.insert(c)) {
                throw EquityError(toString(c) + " is used twice");
            }
        };
        addKnown(hero[0]);
        addKnown(hero[1]);
        for (const Card c : board) {
            addKnown(c);
        }
        dead.forEach(addKnown);

        heroMask_ = CardSet{hero[0], hero[1]}.bits();
        boardMask_ = CardSet(board).bits();
        known_ = known.bits();
        missing_ = 5 - board.size();
        (CardSet::all() - known).forEach([&](Card c) { deck_.push_back(c.index()); });

        for (std::size_t i = 0; i < opponents.size(); ++i) {
            PreparedRange r;
            for (int c = 0; c < kComboCount; ++c) {
                const double w = opponents[i].weight(c);
                const std::uint64_t mask = comboCards(c).bits();
                if (w > 0.0 && (mask & known_) == 0) {
                    r.total += w;
                    r.combos.push_back({mask, w});
                    r.cumulative.push_back(r.total);
                    combo_.push_back(c);
                }
            }
            if (r.combos.empty()) {
                throw EquityError("opponent " + std::to_string(i + 1) +
                                  "'s range has no hand left once known cards are removed");
            }
            comboIndex_.push_back(std::move(combo_));
            combo_.clear();
            ranges_.push_back(std::move(r));
        }
    }

    // Marks opponent `i` as pending: it stays in with stay[combo] (see computeEquityWithPending).
    void setStay(std::size_t i, const std::array<double, kComboCount>& stay) {
        PreparedRange& r = ranges_[i];
        r.stay.clear();
        for (const int c : comboIndex_[i]) {
            const double p = stay[static_cast<std::size_t>(c)];
            if (!(p >= 0.0 && p <= 1.0)) {
                throw EquityError("a chance to stay in must be from 0 to 1");
            }
            r.stay.push_back(p);
        }
    }

    // Monte Carlo where pending opponents may fold before the showdown.
    EquityResult monteCarloWithFolds(std::uint64_t samples, Rng& rng) {
        if (samples == 0) {
            throw EquityError("Monte Carlo needs at least one sample");
        }
        const std::size_t players = ranges_.size() + 1;
        std::vector<double> share(players, 0.0);
        std::vector<char> in(players, 1);
        std::vector<HandRank> ranks(players);
        holes_.assign(players, 0);
        holes_[0] = heroMask_;
        std::vector<int> available;
        available.reserve(deck_.size());
        double sum = 0.0;
        double sumSquares = 0.0;
        double heroWin = 0.0;
        double heroTie = 0.0;
        for (std::uint64_t t = 0; t < samples; ++t) {
            const std::uint64_t used = drawOpponents(rng);
            for (std::size_t i = 0; i < ranges_.size(); ++i) {
                const PreparedRange& r = ranges_[i];
                in[i + 1] = r.stay.empty() || uniformReal(rng) < r.stay[drawn_[i]] ? 1 : 0;
            }
            available.clear();
            for (const int c : deck_) {
                if ((used & (std::uint64_t{1} << c)) == 0) {
                    available.push_back(c);
                }
            }
            std::uint64_t boardMask = boardMask_;
            for (std::size_t k = 0; k < missing_; ++k) {
                const auto j = k + static_cast<std::size_t>(uniformBelow(rng, available.size() - k));
                std::swap(available[k], available[j]);
                boardMask |= std::uint64_t{1} << available[k];
            }
            HandRank best;
            int winners = 0;
            for (std::size_t p = 0; p < players; ++p) {
                if (!in[p]) continue;
                ranks[p] = evaluate(CardSet(holes_[p] | boardMask));
                if (winners == 0 || ranks[p] > best) {
                    best = ranks[p];
                    winners = 1;
                } else if (ranks[p] == best) {
                    ++winners;
                }
            }
            double heroShare = 0.0;
            for (std::size_t p = 0; p < players; ++p) {
                if (in[p] && ranks[p] == best) {
                    share[p] += 1.0 / winners;
                    if (p == 0) heroShare = 1.0 / winners;
                }
            }
            if (heroShare > 0.0) (winners == 1 ? heroWin : heroTie) += heroShare;
            sum += heroShare;
            sumSquares += heroShare * heroShare;
        }
        const double n = static_cast<double>(samples);
        EquityResult r;
        for (const double s : share) r.equity.push_back(s / n);
        r.win = heroWin / n;
        r.tie = heroTie / n;
        r.trials = samples;
        r.exactWork = exactWork();
        const double mean = sum / n;
        r.standardError = std::sqrt(std::max(0.0, sumSquares / n - mean * mean) / n);
        return r;
    }

    std::uint64_t exactWork() const {
        std::uint64_t work = ranges_.size() + 1;
        for (const PreparedRange& r : ranges_) {
            work = saturatingMul(work, r.combos.size());
        }
        const std::uint64_t left = deck_.size() - std::min<std::size_t>(deck_.size(), 2 * ranges_.size());
        return saturatingMul(work, choose(left, missing_));
    }

    EquityResult exact() {
        Tally tally(ranges_.size() + 1);
        holes_.assign(ranges_.size() + 1, 0);
        holes_[0] = heroMask_;
        ranks_.assign(ranges_.size() + 1, HandRank{});
        std::uint64_t cases = 0;
        dealOpponents(0, known_, 1.0, tally, cases);
        if (tally.weight == 0.0) {
            throw EquityError("the ranges leave no deal where opponents hold different cards");
        }
        EquityResult r = finish(tally);
        r.exact = true;
        r.trials = cases;
        return r;
    }

    EquityResult monteCarlo(std::uint64_t samples, Rng& rng) {
        if (samples == 0) {
            throw EquityError("Monte Carlo needs at least one sample");
        }
        Tally tally(ranges_.size() + 1);
        holes_.assign(ranges_.size() + 1, 0);
        holes_[0] = heroMask_;
        ranks_.assign(ranges_.size() + 1, HandRank{});
        std::vector<int> available;
        available.reserve(deck_.size());
        double sum = 0.0;
        double sumSquares = 0.0;
        for (std::uint64_t t = 0; t < samples; ++t) {
            const std::uint64_t used = drawOpponents(rng);
            available.clear();
            for (const int c : deck_) {
                if ((used & (std::uint64_t{1} << c)) == 0) {
                    available.push_back(c);
                }
            }
            std::uint64_t boardMask = boardMask_;
            for (std::size_t k = 0; k < missing_; ++k) {
                const auto j = k + static_cast<std::size_t>(uniformBelow(rng, available.size() - k));
                std::swap(available[k], available[j]);
                boardMask |= std::uint64_t{1} << available[k];
            }
            const double heroShare = tally.add(holes_, boardMask, 1.0, ranks_);
            sum += heroShare;
            sumSquares += heroShare * heroShare;
        }
        EquityResult r = finish(tally);
        r.trials = samples;
        const double n = static_cast<double>(samples);
        const double mean = sum / n;
        r.standardError = std::sqrt(std::max(0.0, sumSquares / n - mean * mean) / n);
        return r;
    }

private:
    void dealOpponents(std::size_t i, std::uint64_t used, double weight, Tally& tally,
                       std::uint64_t& cases) {
        if (i == ranges_.size()) {
            std::vector<int> rest;
            for (const int c : deck_) {
                if ((used & (std::uint64_t{1} << c)) == 0) {
                    rest.push_back(c);
                }
            }
            dealBoard(rest, 0, missing_, boardMask_, weight, tally, cases);
            return;
        }
        for (const WeightedCombo& combo : ranges_[i].combos) {
            if ((combo.mask & used) == 0) {
                holes_[i + 1] = combo.mask;
                dealOpponents(i + 1, used | combo.mask, weight * combo.weight, tally, cases);
            }
        }
    }

    void dealBoard(const std::vector<int>& rest, std::size_t from, std::size_t left,
                   std::uint64_t boardMask, double weight, Tally& tally, std::uint64_t& cases) {
        if (left == 0) {
            tally.add(holes_, boardMask, weight, ranks_);
            ++cases;
            return;
        }
        for (std::size_t k = from; k + left <= rest.size(); ++k) {
            dealBoard(rest, k + 1, left - 1, boardMask | (std::uint64_t{1} << rest[k]), weight,
                      tally, cases);
        }
    }

    // Draws one hand per opponent in proportion to the weights, redrawing the whole set when
    // two opponents would share a card. Returns all cards in use.
    std::uint64_t drawOpponents(Rng& rng) {
        drawn_.resize(ranges_.size());
        for (int attempt = 0; attempt < 100'000; ++attempt) {
            std::uint64_t used = known_;
            bool clash = false;
            for (std::size_t i = 0; i < ranges_.size() && !clash; ++i) {
                const PreparedRange& r = ranges_[i];
                const double x = uniformReal(rng) * r.total;
                auto it = std::upper_bound(r.cumulative.begin(), r.cumulative.end(), x);
                if (it == r.cumulative.end()) {
                    --it;  // x rounded up to the total
                }
                const auto picked = static_cast<std::size_t>(it - r.cumulative.begin());
                const std::uint64_t mask = r.combos[picked].mask;
                drawn_[i] = picked;
                clash = (mask & used) != 0;
                used |= mask;
                holes_[i + 1] = mask;
            }
            if (!clash) {
                return used;
            }
        }
        throw EquityError("the ranges almost never leave opponents holding different cards");
    }

    EquityResult finish(const Tally& tally) const {
        EquityResult r;
        for (const double s : tally.share) {
            r.equity.push_back(s / tally.weight);
        }
        r.win = tally.heroWin / tally.weight;
        r.tie = tally.heroTie / tally.weight;
        r.exactWork = exactWork();
        return r;
    }

    std::uint64_t heroMask_ = 0;
    std::uint64_t boardMask_ = 0;
    std::uint64_t known_ = 0;
    std::size_t missing_ = 0;
    std::vector<int> deck_;  // cards not known, by index
    std::vector<PreparedRange> ranges_;
    std::vector<std::uint64_t> holes_;  // hero, then each opponent, during a deal
    std::vector<HandRank> ranks_;
    std::vector<std::vector<int>> comboIndex_;  // per opponent, the combo index of each prepared combo
    std::vector<int> combo_;                    // being filled for the opponent being prepared
    std::vector<std::size_t> drawn_;            // per opponent, the prepared combo drawn this trial
};

}  // namespace

EquityResult computeEquity(const std::array<Card, 2>& hero, std::span<const Range> opponents,
                           std::span<const Card> board, CardSet dead, const EquityOptions& options,
                           Rng& rng) {
    Calculator calc(hero, opponents, board, dead);
    const bool useExact =
        options.method == EquityMethod::Exact ||
        (options.method == EquityMethod::Auto && calc.exactWork() <= options.exactLimit);
    return useExact ? calc.exact() : calc.monteCarlo(options.samples, rng);
}

EquityResult computeEquityWithPending(const std::array<Card, 2>& hero, std::span<const Range> active,
                                      std::span<const PendingOpponent> pending, std::span<const Card> board,
                                      CardSet dead, std::uint64_t samples, Rng& rng) {
    std::vector<Range> all(active.begin(), active.end());
    for (const PendingOpponent& p : pending) all.push_back(p.range);
    Calculator calc(hero, all, board, dead);
    for (std::size_t i = 0; i < pending.size(); ++i) calc.setStay(active.size() + i, pending[i].stay);
    return calc.monteCarloWithFolds(samples, rng);
}

}  // namespace poker
