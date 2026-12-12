#pragma once

// CFR+ over a heads-up preflop tree (M11), one strategy per hand class at every decision.
//
// Values are exact for the tree: at each terminal, a class's value against the opponent's
// reach is a 169 x 169 matrix product with the combo-pair counts and the class equities
// (class_equity.h), so card removal and every board are included. Iterations alternate
// between the players; regrets are floored at zero (regret matching+) and the average strategy
// is weighted by the iteration number (linear averaging), as in Tammelin's CFR+.
//
// Exploitability is measured exactly: a best response for each player against the other's
// average strategy, (BR0 + BR1) / 2, in big blinds per hand (reported as milli-big-blinds).

#include <cstdint>
#include <vector>

#include "class_equity.h"
#include "hu_tree.h"

namespace poker::preflop {

using ClassVector = std::vector<double>;  // one value per class

struct Game {
    std::vector<double> pairs;   // pairCounts()
    std::vector<double> equity;  // class equity
    // Share of the all-in equity the big blind (out of position after the flop) keeps at a
    // shortcut terminal: 1 is the plain shortcut; the small blind gets the rest of the pot.
    // Only for sensitivity runs; it is not a claim about real equity realization.
    double realization = 1.0;
    Game(std::vector<double> pairs, std::vector<double> equity);
    std::vector<double> pairsTimesEquity;  // pairs(i, j) * equity(i, j)
};

struct Exposure {
    double handsAtShortcut = 0.0;  // probability a hand ends at a shortcut terminal
    double handsAtAllIn = 0.0;     // ... at a called all-in
    double handsAtFold = 0.0;
    double potShareAtShortcut = 0.0;  // expected pot at shortcut terminals / expected pot overall
    double averagePot = 0.0;          // expected final pot, big blinds
};

class Solver {
public:
    Solver(const Tree& tree, const Game& game);

    void iterate(int count);
    int iterations() const { return iterations_; }

    // Average strategy at a decision node: [action][class].
    std::vector<ClassVector> strategy(int node) const;

    double exploitability() const;  // big blinds per hand
    double valueSmallBlind() const;  // the small blind's expected value under the average strategies, bb per hand
    Exposure exposure() const;

    // Each action's value for `player`'s classes at a decision node of theirs, per hand of the
    // class that reaches the node (bb, conditional on the opponent's reach), with both players
    // following the average strategy elsewhere. Only for nodes whose path has no earlier
    // decision of `player` (the root, and the big blind's first decision).
    std::vector<ClassVector> actionValues(int node) const;

    // Probability that each decision node is reached, under the average strategies.
    std::vector<double> nodeReach() const;

    const Tree& tree() const { return tree_; }

private:
    ClassVector terminalValue(const Node& n, int player, const ClassVector& oppReach) const;
    ClassVector cfr(int node, int player, const ClassVector& oppReach, const ClassVector& myReach, double weight);
    ClassVector bestResponse(int node, int player, const ClassVector& oppReach) const;
    ClassVector evaluate(int node, int player, const ClassVector& oppReach) const;
    void reach(int node, const ClassVector& r0, const ClassVector& r1, Exposure& e, std::vector<double>* nodes) const;
    std::vector<ClassVector> current(int node) const;

    const Tree& tree_;
    const Game& game_;
    std::vector<std::vector<ClassVector>> regret_, average_;  // [node][action][class]
    int iterations_ = 0;
};

}  // namespace poker::preflop
