#include "cfr.h"

#include <algorithm>
#include <functional>
#include <numeric>
#include <stdexcept>

namespace poker::preflop {

namespace {

constexpr std::size_t kN = kClasses;

// out[i] = sum_j m(i, j) v[j]
void multiply(const std::vector<double>& m, const ClassVector& v, ClassVector& out) {
    for (std::size_t i = 0; i < kN; ++i) {
        const double* row = &m[i * kN];
        double s = 0.0;
        for (std::size_t j = 0; j < kN; ++j) s += row[j] * v[j];
        out[i] = s;
    }
}

}  // namespace

Game::Game(std::vector<double> p, std::vector<double> e) : pairs(std::move(p)), equity(std::move(e)) {
    if (pairs.size() != kN * kN || equity.size() != kN * kN) throw std::runtime_error("game matrices must be 169 x 169");
    pairsTimesEquity.resize(kN * kN);
    for (std::size_t k = 0; k < kN * kN; ++k) pairsTimesEquity[k] = pairs[k] * equity[k];
}

Solver::Solver(const Tree& tree, const Game& game) : tree_(tree), game_(game) {
    regret_.resize(tree.nodes.size());
    average_.resize(tree.nodes.size());
    for (std::size_t n = 0; n < tree.nodes.size(); ++n) {
        const std::size_t actions = tree.nodes[n].actions.size();
        regret_[n].assign(actions, ClassVector(kN, 0.0));
        average_[n].assign(actions, ClassVector(kN, 0.0));
    }
}

ClassVector Solver::terminalValue(const Node& n, int player, const ClassVector& oppReach) const {
    ClassVector w(kN), out(kN);
    multiply(game_.pairs, oppReach, w);
    const double mine = n.commit[player];
    const double theirs = n.commit[1 - player];
    if (n.terminal == Terminal::Fold) {
        const double payoff = n.folder == player ? -mine : theirs;
        for (std::size_t i = 0; i < kN; ++i) out[i] = payoff * w[i];
        return out;
    }
    ClassVector we(kN);
    multiply(game_.pairsTimesEquity, oppReach, we);
    const double pot = n.pot();
    // Share of the pot for class i against j: equity, or at a shortcut terminal with
    // realization r: the big blind gets r * e, the small blind 1 - r * (1 - e) = (1 - r) + r * e.
    double fixedShare = 0.0, equityShare = 1.0;
    if (n.terminal == Terminal::Shortcut) {
        equityShare = game_.realization;
        fixedShare = player == 0 ? 1.0 - game_.realization : 0.0;
    }
    for (std::size_t i = 0; i < kN; ++i) out[i] = pot * (fixedShare * w[i] + equityShare * we[i]) - mine * w[i];
    return out;
}

std::vector<ClassVector> Solver::current(int node) const {
    const auto& r = regret_[static_cast<std::size_t>(node)];
    const std::size_t actions = r.size();
    std::vector<ClassVector> s(actions, ClassVector(kN, 0.0));
    for (std::size_t i = 0; i < kN; ++i) {
        double total = 0.0;
        for (std::size_t a = 0; a < actions; ++a) total += r[a][i];
        for (std::size_t a = 0; a < actions; ++a) s[a][i] = total > 0.0 ? r[a][i] / total : 1.0 / static_cast<double>(actions);
    }
    return s;
}

std::vector<ClassVector> Solver::strategy(int node) const {
    const auto& avg = average_[static_cast<std::size_t>(node)];
    const std::size_t actions = avg.size();
    std::vector<ClassVector> s(actions, ClassVector(kN, 0.0));
    for (std::size_t i = 0; i < kN; ++i) {
        double total = 0.0;
        for (std::size_t a = 0; a < actions; ++a) total += avg[a][i];
        for (std::size_t a = 0; a < actions; ++a) s[a][i] = total > 0.0 ? avg[a][i] / total : 1.0 / static_cast<double>(actions);
    }
    return s;
}

ClassVector Solver::cfr(int node, int player, const ClassVector& oppReach, const ClassVector& myReach, double weight) {
    const Node& n = tree_.nodes[static_cast<std::size_t>(node)];
    if (n.player < 0) return terminalValue(n, player, oppReach);
    const auto sigma = current(node);
    const std::size_t actions = n.actions.size();
    ClassVector value(kN, 0.0);
    if (n.player == player) {
        std::vector<ClassVector> values(actions);
        for (std::size_t a = 0; a < actions; ++a) {
            ClassVector reach(kN);
            for (std::size_t i = 0; i < kN; ++i) reach[i] = myReach[i] * sigma[a][i];
            values[a] = cfr(n.children[a], player, oppReach, reach, weight);
            for (std::size_t i = 0; i < kN; ++i) value[i] += sigma[a][i] * values[a][i];
        }
        auto& regret = regret_[static_cast<std::size_t>(node)];
        auto& average = average_[static_cast<std::size_t>(node)];
        for (std::size_t a = 0; a < actions; ++a) {
            for (std::size_t i = 0; i < kN; ++i) {
                regret[a][i] = std::max(0.0, regret[a][i] + values[a][i] - value[i]);
                average[a][i] += weight * myReach[i] * sigma[a][i];
            }
        }
    } else {
        for (std::size_t a = 0; a < actions; ++a) {
            ClassVector reach(kN);
            for (std::size_t i = 0; i < kN; ++i) reach[i] = oppReach[i] * sigma[a][i];
            const ClassVector v = cfr(n.children[a], player, reach, myReach, weight);
            for (std::size_t i = 0; i < kN; ++i) value[i] += v[i];
        }
    }
    return value;
}

void Solver::iterate(int count) {
    const ClassVector ones(kN, 1.0);
    for (int k = 0; k < count; ++k) {
        ++iterations_;
        for (int player = 0; player < 2; ++player) cfr(0, player, ones, ones, static_cast<double>(iterations_));
    }
}

ClassVector Solver::bestResponse(int node, int player, const ClassVector& oppReach) const {
    const Node& n = tree_.nodes[static_cast<std::size_t>(node)];
    if (n.player < 0) return terminalValue(n, player, oppReach);
    const std::size_t actions = n.actions.size();
    if (n.player == player) {
        ClassVector best(kN, -1e300);
        for (std::size_t a = 0; a < actions; ++a) {
            const ClassVector v = bestResponse(n.children[a], player, oppReach);
            for (std::size_t i = 0; i < kN; ++i) best[i] = std::max(best[i], v[i]);
        }
        return best;
    }
    const auto sigma = strategy(node);
    ClassVector value(kN, 0.0);
    for (std::size_t a = 0; a < actions; ++a) {
        ClassVector reach(kN);
        for (std::size_t i = 0; i < kN; ++i) reach[i] = oppReach[i] * sigma[a][i];
        const ClassVector v = bestResponse(n.children[a], player, reach);
        for (std::size_t i = 0; i < kN; ++i) value[i] += v[i];
    }
    return value;
}

ClassVector Solver::evaluate(int node, int player, const ClassVector& oppReach) const {
    const Node& n = tree_.nodes[static_cast<std::size_t>(node)];
    if (n.player < 0) return terminalValue(n, player, oppReach);
    const auto sigma = strategy(node);
    ClassVector value(kN, 0.0);
    for (std::size_t a = 0; a < n.actions.size(); ++a) {
        if (n.player == player) {
            const ClassVector v = evaluate(n.children[a], player, oppReach);
            for (std::size_t i = 0; i < kN; ++i) value[i] += sigma[a][i] * v[i];
        } else {
            ClassVector reach(kN);
            for (std::size_t i = 0; i < kN; ++i) reach[i] = oppReach[i] * sigma[a][i];
            const ClassVector v = evaluate(n.children[a], player, reach);
            for (std::size_t i = 0; i < kN; ++i) value[i] += v[i];
        }
    }
    return value;
}

double Solver::exploitability() const {
    const ClassVector ones(kN, 1.0);
    double total = 0.0;
    for (int player = 0; player < 2; ++player) {
        const ClassVector v = bestResponse(0, player, ones);
        total += std::accumulate(v.begin(), v.end(), 0.0) / kAllPairs;
    }
    return total / 2.0;
}

double Solver::valueSmallBlind() const {
    const ClassVector ones(kN, 1.0);
    const ClassVector v = evaluate(0, 0, ones);
    return std::accumulate(v.begin(), v.end(), 0.0) / kAllPairs;
}

std::vector<ClassVector> Solver::actionValues(int node) const {
    // Reach of the opponent to this node: walk down from the root along the path.
    std::vector<int> path;
    std::vector<std::size_t> via;
    const std::function<bool(int)> find = [&](int at) {
        if (at == node) return true;
        const Node& n = tree_.nodes[static_cast<std::size_t>(at)];
        for (std::size_t a = 0; a < n.children.size(); ++a) {
            path.push_back(at);
            via.push_back(a);
            if (find(n.children[a])) return true;
            path.pop_back();
            via.pop_back();
        }
        return false;
    };
    if (!find(0)) throw std::runtime_error("node not in tree");
    const Node& target = tree_.nodes[static_cast<std::size_t>(node)];
    const int player = target.player;
    ClassVector oppReach(kN, 1.0);
    for (std::size_t k = 0; k < path.size(); ++k) {
        const Node& n = tree_.nodes[static_cast<std::size_t>(path[k])];
        if (n.player == player) throw std::runtime_error("actionValues: the player already acted on this path");
        const auto sigma = strategy(path[k]);
        for (std::size_t i = 0; i < kN; ++i) oppReach[i] *= sigma[via[k]][i];
    }
    ClassVector norm(kN);
    multiply(game_.pairs, oppReach, norm);
    std::vector<ClassVector> out;
    for (const int child : target.children) {
        ClassVector v = evaluate(child, player, oppReach);
        for (std::size_t i = 0; i < kN; ++i) v[i] = norm[i] > 0.0 ? v[i] / norm[i] : 0.0;
        out.push_back(std::move(v));
    }
    return out;
}

void Solver::reach(int node, const ClassVector& r0, const ClassVector& r1, Exposure& e, std::vector<double>* nodes) const {
    const Node& n = tree_.nodes[static_cast<std::size_t>(node)];
    ClassVector w(kN);
    multiply(game_.pairs, r1, w);
    double p = 0.0;
    for (std::size_t i = 0; i < kN; ++i) p += r0[i] * w[i];
    p /= kAllPairs;
    if (n.player < 0) {
        (n.terminal == Terminal::Shortcut ? e.handsAtShortcut : n.terminal == Terminal::AllIn ? e.handsAtAllIn : e.handsAtFold) += p;
        e.averagePot += p * n.pot();
        if (n.terminal == Terminal::Shortcut) e.potShareAtShortcut += p * n.pot();
        return;
    }
    if (nodes) (*nodes)[static_cast<std::size_t>(node)] = p;
    const auto sigma = strategy(node);
    for (std::size_t a = 0; a < n.actions.size(); ++a) {
        ClassVector a0 = r0, a1 = r1;
        ClassVector& mine = n.player == 0 ? a0 : a1;
        for (std::size_t i = 0; i < kN; ++i) mine[i] *= sigma[a][i];
        reach(n.children[a], a0, a1, e, nodes);
    }
}

Exposure Solver::exposure() const {
    Exposure e;
    const ClassVector ones(kN, 1.0);
    reach(0, ones, ones, e, nullptr);
    if (e.averagePot > 0.0) e.potShareAtShortcut /= e.averagePot;
    return e;
}

std::vector<double> Solver::nodeReach() const {
    Exposure e;
    std::vector<double> nodes(tree_.nodes.size(), 0.0);
    const ClassVector ones(kN, 1.0);
    reach(0, ones, ones, e, &nodes);
    return nodes;
}

}  // namespace poker::preflop
