#include "push_fold.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "core/strategy/hand_class.h"
#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker::preflop {

namespace {


double combosOf(int cls) { return static_cast<double>(classCombos(cls).size()); }

}  // namespace

PushFoldSolve solvePushFold(const Game& game, double stack, double targetBB, int maxIterations) {
    const Tree tree = buildPushFoldTree(stack);
    Solver solver(tree, game);
    double exploitability = std::numeric_limits<double>::infinity();
    while (solver.iterations() < maxIterations) {
        solver.iterate(50);
        exploitability = solver.exploitability();
        if (exploitability < targetBB) break;
    }
    PushFoldSolve out;
    out.stack = stack;
    out.iterations = solver.iterations();
    out.exploitability = exploitability;
    out.valueSmallBlind = solver.valueSmallBlind();
    // Root: [fold, allin]; the big blind's node after the all-in: [fold, call].
    const Node& root = tree.nodes[0];
    const int bbNode = root.children[1];
    out.push = solver.strategy(0)[1];
    out.call = solver.strategy(bbNode)[1];
    const auto sb = solver.actionValues(0);
    const auto bb = solver.actionValues(bbNode);
    out.pushGain.resize(kClasses);
    out.callGain.resize(kClasses);
    for (std::size_t i = 0; i < static_cast<std::size_t>(kClasses); ++i) {
        out.pushGain[i] = sb[1][i] - sb[0][i];
        out.callGain[i] = bb[1][i] - bb[0][i];
    }
    return out;
}

PushFoldComparison comparePushFold(const Game& game, const PushFoldReference& reference, double low, double high,
                                   double step, double targetBB, int maxIterations) {
    const auto start = std::chrono::steady_clock::now();
    PushFoldComparison c;
    const int steps = static_cast<int>(std::lround((high - low) / step));
    for (int k = 0; k <= steps; ++k) c.stacks.push_back(std::round((low + k * step) * 1000.0) / 1000.0);
    std::array<bool, kClasses> pushOk{}, callOk{};
    pushOk.fill(true);
    callOk.fill(true);
    double agreePush = 0.0, agreeCall = 0.0, total = 0.0;
    for (const double s : c.stacks) {
        PushFoldSolve solve = solvePushFold(game, s, targetBB, maxIterations);
        c.maxExploitability = std::max(c.maxExploitability, solve.exploitability);
        for (int i = 0; i < kClasses; ++i) {
            const auto k = static_cast<std::size_t>(i);
            const double weight = combosOf(i);
            total += weight;
            for (const bool caller : {false, true}) {
                const auto& chart = caller ? reference.call[k] : reference.push[k];
                const double f = caller ? solve.call[k] : solve.push[k];
                const bool ours = f > 0.5;
                const bool theirs = inChart(chart, s);
                if (ours == theirs) {
                    (caller ? agreeCall : agreePush) += weight;
                    continue;
                }
                const bool near = inChart(chart, s - step) != theirs || inChart(chart, s + step) != theirs;
                c.disagreements.push_back({allHandClasses()[k], caller, s, f, caller ? solve.callGain[k] : solve.pushGain[k], near});
                if (!near) (caller ? callOk : pushOk)[k] = false;
            }
        }
        c.solves.push_back(std::move(solve));
    }
    c.cellAgreementPush = agreePush / total;
    c.cellAgreementCall = agreeCall / total;
    for (int i = 0; i < kClasses; ++i) {
        c.classesMatchingPush += pushOk[static_cast<std::size_t>(i)] ? 1 : 0;
        c.classesMatchingCall += callOk[static_cast<std::size_t>(i)] ? 1 : 0;
    }
    c.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return c;
}

}  // namespace poker::preflop
