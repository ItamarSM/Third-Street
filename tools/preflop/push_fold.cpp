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

int classNumber(std::string_view name) {
    const auto& all = allHandClasses();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i] == name) return static_cast<int>(i);
    }
    return -1;
}

double combosOf(int cls) { return static_cast<double>(classCombos(cls).size()); }

}  // namespace

PushFoldReference parsePushFoldReference(std::string_view text) {
    PushFoldReference ref;
    std::array<bool, kClasses> havePush{}, haveCall{};
    bool format = false;
    std::size_t pos = 0;
    int lineNo = 0;
    const auto fail = [&](const std::string& m) { throw std::runtime_error("push/fold reference line " + std::to_string(lineNo) + ": " + m); };
    while (pos < text.size()) {
        const std::size_t end = std::min(text.find('\n', pos), text.size());
        const std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        ++lineNo;
        if (line.rfind("# Source:", 0) == 0 || line.rfind("# URL:", 0) == 0) ref.source += line.substr(2) + "\n";
        const auto words = splitWords(line);
        if (words.empty() || words[0].front() == '#') continue;
        if (!format) {
            if (words.size() != 3 || words[0] != "format" || words[1] != "hu-push-fold-reference" || words[2] != "1") {
                fail("expected 'format hu-push-fold-reference 1'");
            }
            format = true;
            continue;
        }
        if (words.size() < 3 || (words[0] != "push" && words[0] != "call")) fail("expected 'push|call <class> <stacks>'");
        const int cls = classNumber(words[1]);
        if (cls < 0) fail("unknown class '" + std::string(words[1]) + "'");
        auto& intervals = (words[0] == "push" ? ref.push : ref.call)[static_cast<std::size_t>(cls)];
        auto& seen = (words[0] == "push" ? havePush : haveCall)[static_cast<std::size_t>(cls)];
        if (seen) fail(std::string(words[1]) + " is given twice");
        seen = true;
        for (std::size_t w = 2; w < words.size(); ++w) {
            const std::string_view item = words[w];
            if (item == "20+") {
                intervals.push_back({0.0, std::numeric_limits<double>::infinity()});
                continue;
            }
            const auto parts = splitOn(item, '-');
            if (parts.size() == 1) {
                const auto v = parseDecimal(parts[0]);
                if (!v) fail("cannot read '" + std::string(item) + "'");
                intervals.push_back({0.0, *v});
            } else if (parts.size() == 2) {
                const auto lo = parseDecimal(parts[0]), hi = parseDecimal(parts[1]);
                if (!lo || !hi || *hi < *lo) fail("cannot read '" + std::string(item) + "'");
                intervals.push_back({*lo, *hi});
            } else {
                fail("cannot read '" + std::string(item) + "'");
            }
        }
    }
    for (int i = 0; i < kClasses; ++i) {
        if (!havePush[static_cast<std::size_t>(i)] || !haveCall[static_cast<std::size_t>(i)]) {
            throw std::runtime_error("push/fold reference: " + allHandClasses()[static_cast<std::size_t>(i)] + " is missing");
        }
    }
    return ref;
}

bool inChart(const std::vector<std::pair<double, double>>& intervals, double stack) {
    for (const auto& [lo, hi] : intervals) {
        if (stack >= lo - 1e-9 && stack <= hi + 1e-9) return true;
    }
    return false;
}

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
