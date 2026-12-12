#pragma once

// Heads-up all-in equity between the 169 preflop hand classes (M11).
//
// For classes i and j, pairs(i, j) is the number of ordered combo pairs (a in i, b in j) that
// share no card, and equity(i, j) is i's average all-in equity over those pairs, each pair
// enumerated exactly over all 1,712,304 boards (a tie counts half). Because a preflop strategy
// is the same for every combo of a class, these two matrices give exact class-level values for
// any heads-up preflop game: card removal is in pairs(), board run-outs in equity().

#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/cards/card.h"

namespace poker::preflop {

constexpr int kClasses = 169;

// Index into allHandClasses() (pairs AA..22, then suited, then offsuit).
int classIndex(Card a, Card b);
const std::vector<std::array<Card, 2>>& classCombos(int cls);

// pairs(i, j) as a row-major 169 x 169 matrix; the sum of all entries is 1326 x 1225.
std::vector<double> pairCounts();
constexpr double kAllPairs = 1326.0 * 1225.0;

// Exact equity of a against b over all boards (no shared cards).
double exactMatchupEquity(const std::array<Card, 2>& a, const std::array<Card, 2>& b);

struct EquityRunInfo {
    std::size_t matchups = 0;  // distinct combo matchups after suit symmetry, i <= j
    double seconds = 0.0;
};

// The full equity matrix, computed exactly with `threads` threads. `progress` (optional) is
// called now and then with (done, total) matchups.
std::vector<double> computeClassEquity(int threads, const std::function<void(std::size_t, std::size_t)>& progress,
                                       EquityRunInfo* info = nullptr);

// Text file: a comment header, "format poker-class-equity 1", then one "row <class> ..." line per
// class with 169 equities. Parsing checks the shape and that equity(i, j) + equity(j, i) = 1.
std::string formatClassEquity(const std::vector<double>& equity, const std::string& header);
std::vector<double> parseClassEquity(std::string_view text);  // throws std::runtime_error

}  // namespace poker::preflop
