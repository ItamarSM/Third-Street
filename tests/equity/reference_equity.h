#pragma once

#include <array>
#include <vector>

#include "core/cards/card.h"
#include "core/equity/range.h"

namespace poker::testing {

struct ReferenceEquity {
    std::vector<double> equity;  // hero, then opponents; ties split evenly
    double totalWeight = 0.0;
    long long cases = 0;  // opponent hands x boards, unweighted
};

// Deliberately slow, obvious equity used only to check computeEquity. It shares no code with
// it: every opponent hand comes from a plain double loop over all pairs of the 52 cards (weight
// read from the range), every board from plain nested loops over the remaining cards, and each
// hand is scored with the slow reference evaluator from M1. A deal's weight is the product of
// the opponents' weights; deals where two players would share a card are skipped.
ReferenceEquity referenceEquity(const std::array<Card, 2>& hero, const std::vector<Range>& opponents,
                                const std::vector<Card>& board, const std::vector<Card>& dead);

}  // namespace poker::testing
