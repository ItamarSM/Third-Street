#pragma once

// The push/fold check (M11): solve the heads-up push/fold game on a grid of stacks and compare
// each class's push and call decisions with a published Nash chart
// (data/reference/hu_push_fold_holdemresources.txt, cited in that file).

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cfr.h"

namespace poker::preflop {

// For each class, the stacks (big blinds, before posting) at which the published chart pushes
// or calls: closed intervals [low, high]; "20+" is [0, infinity).
struct PushFoldReference {
    std::string source;  // the citation lines from the file header
    std::array<std::vector<std::pair<double, double>>, kClasses> push, call;
};
PushFoldReference parsePushFoldReference(std::string_view text);  // throws std::runtime_error
bool inChart(const std::vector<std::pair<double, double>>& intervals, double stack);

struct PushFoldSolve {
    double stack = 0.0;
    ClassVector push, call;          // average frequencies
    ClassVector pushGain, callGain;  // EV(push) - EV(fold), EV(call) - EV(fold), bb per hand of the class
    double exploitability = 0.0;     // bb per hand
    double valueSmallBlind = 0.0;
    int iterations = 0;
};
// Solves until the exploitability is below `targetBB` or `maxIterations` is reached.
PushFoldSolve solvePushFold(const Game& game, double stack, double targetBB, int maxIterations);

struct Disagreement {
    std::string handClass;
    bool caller;  // false: the small blind's push, true: the big blind's call
    double stack;
    double frequency;  // ours
    double gain;       // our EV gap for the action, bb per hand of the class
    bool nearBoundary;  // the chart changes its decision within one grid step of this stack
};

struct PushFoldComparison {
    std::vector<double> stacks;
    double cellAgreementPush = 0.0, cellAgreementCall = 0.0;  // combo-weighted share of (class, stack) cells that agree
    int classesMatchingPush = 0, classesMatchingCall = 0;     // classes whose every disagreement is near a chart boundary
    std::vector<Disagreement> disagreements;                  // all of them
    double maxExploitability = 0.0;                           // bb per hand, over the grid
    double seconds = 0.0;
    std::vector<PushFoldSolve> solves;
};
// Grid: stacks from `low` to `high` in steps of `step`. A cell agrees when the class's average
// frequency is above one half exactly when the chart includes it.
PushFoldComparison comparePushFold(const Game& game, const PushFoldReference& reference, double low, double high,
                                   double step, double targetBB, int maxIterations);

}  // namespace poker::preflop
