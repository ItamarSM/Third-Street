#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/cards/card.h"
#include "core/cards/card_set.h"
#include "core/equity/range.h"
#include "core/random.h"

namespace poker {

enum class EquityMethod : std::uint8_t {
    Auto,        // exact if the estimated work is within exactLimit, else Monte Carlo
    Exact,       // always enumerate every case
    MonteCarlo,  // always sample
};

struct EquityOptions {
    EquityMethod method = EquityMethod::Auto;
    // Most hand evaluations an exact answer may take before Auto switches to Monte Carlo.
    // At about 10 ns per 7-card hand, 20 million is roughly a fifth of a second.
    std::uint64_t exactLimit = 20'000'000;
    std::uint64_t samples = 100'000;  // Monte Carlo trials
};

struct EquityResult {
    // Share of the pot each player wins on average: [0] is hero, then the opponents in the
    // order given. Sums to 1. Ties split evenly between the tied players.
    std::vector<double> equity;
    double win = 0.0;  // hero's share from winning outright
    double tie = 0.0;  // hero's share from split pots (equity[0] == win + tie)
    bool exact = false;
    // Exact: cases enumerated (opponent hands x boards, unweighted). Monte Carlo: samples.
    std::uint64_t trials = 0;
    double standardError = 0.0;  // of equity[0]; 0 when exact
    // Hand evaluations an exact answer would need (opponent combos x boards x players), the
    // number Auto compares with exactLimit.
    std::uint64_t exactWork = 0;
};

// Thrown for invalid input: duplicate cards, a board that is not 0, 3, 4 or 5 cards, no
// opponents or more than 8, or a range with no possible hand once known cards are removed.
class EquityError : public std::invalid_argument {
public:
    explicit EquityError(const std::string& message) : std::invalid_argument(message) {}
};

// Hero's equity against opponents' ranges. Each opponent's hand is drawn from their range in
// proportion to its weights; cards held by hero, on the board or dead are removed, and
// opponents never share a card (deals where they would are left out, for exact and Monte
// Carlo alike). Pure: the only randomness is `rng`, which Monte Carlo uses and exact ignores.
EquityResult computeEquity(const std::array<Card, 2>& hero, std::span<const Range> opponents,
                           std::span<const Card> board, CardSet dead, const EquityOptions& options,
                           Rng& rng);

}  // namespace poker
