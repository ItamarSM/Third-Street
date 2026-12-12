#pragma once

// Writes solved heads-up trees as a format 2 strategy table with source approximate (M11).

#include <string>
#include <vector>

#include "cfr.h"

namespace poker::preflop {

struct SolvedDepth {
    std::string bucket;
    const Solver* solver;
    double exploitabilityMbb;
};

// `notes` are extra comment lines for the header (each without the leading "# ").
std::string writeApproximateTable(const std::vector<SolvedDepth>& depths, const std::vector<std::string>& bucketLabels,
                                  const std::vector<std::string>& notes);

// Frequencies rounded to thousandths that still add up to exactly 1: actions below one half of
// a thousandth are dropped and the rounding error goes to the most frequent action.
std::vector<int> roundedThousandths(const std::vector<double>& frequencies);

}  // namespace poker::preflop
