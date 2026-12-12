#include "hu_tree.h"

#include <cmath>
#include <cstdio>
#include <stdexcept>

#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker::preflop {

namespace {

const char* positionOf(int player) { return player == 0 ? "BTN" : "BB"; }

std::string raiseLabel(int level) {
    switch (level) {
        case 1: return "open";
        case 2: return "3bet";
        case 3: return "4bet";
        default: return "5bet";
    }
}

struct Builder {
    const TreeConfig& config;
    double stack;
    bool pushFold;
    Tree tree;

    int terminal(Terminal kind, const double commit[2], int folder = -1) {
        Node n;
        n.terminal = kind;
        n.folder = folder;
        n.commit[0] = commit[0];
        n.commit[1] = commit[1];
        tree.nodes.push_back(n);
        return static_cast<int>(tree.nodes.size()) - 1;
    }

    // A decision for `player` with the given commitments; `raises` sized or all-in raises so far.
    int decision(int player, double c0, double c1, int raises, const std::string& history) {
        const int index = static_cast<int>(tree.nodes.size());
        tree.nodes.emplace_back();
        {
            Node& n = tree.nodes.back();
            n.player = player;
            n.commit[0] = c0;
            n.commit[1] = c1;
            n.history = history.empty() ? "-" : history;
        }
        const double c[2] = {c0, c1};
        const int opp = 1 - player;
        const bool facing = c[opp] > c[player];
        const std::string prefix = (history.empty() ? "" : history + " ") + positionOf(player) + ":";
        std::vector<TreeAction> actions;
        std::vector<int> children;
        const auto add = [&](TreeAction a, int child) {
            actions.push_back(a);
            children.push_back(child);
        };
        if (facing) {
            add({TreeAction::Kind::Fold}, terminal(Terminal::Fold, c, player));
            const double called[2] = {std::max(c0, c1), std::max(c0, c1)};
            const bool opponentAllIn = c[opp] >= stack;
            const bool limp = player == 0 && raises == 0;
            if (opponentAllIn) {
                add({TreeAction::Kind::Call}, terminal(Terminal::AllIn, called));
            } else if (limp && !pushFold) {
                add({TreeAction::Kind::Call}, decision(opp, called[0], called[1], raises, prefix + "limp"));
            } else if (!limp) {
                add({TreeAction::Kind::Call}, terminal(Terminal::Shortcut, called));
            }
        } else {
            add({TreeAction::Kind::Check}, terminal(Terminal::Shortcut, c));
        }
        if (c[opp] < stack) {
            const std::size_t sizedRaises = 1 + config.reraise.size();
            if (!pushFold && static_cast<std::size_t>(raises) < sizedRaises) {
                const double to = raises == 0 ? (player == 0 ? config.open : config.limpRaise)
                                              : config.reraise[static_cast<std::size_t>(raises - 1)] * c[opp];
                const double rounded = std::round(to * 100.0) / 100.0;
                if (stack - rounded >= config.allinBelow * stack && rounded > c[opp]) {
                    double next[2] = {c0, c1};
                    next[player] = rounded;
                    add({TreeAction::Kind::Raise, rounded},
                        decision(opp, next[0], next[1], raises + 1, prefix + raiseLabel(raises + 1) + ":" + sizeText(rounded) + "bb"));
                }
            }
            double next[2] = {c0, c1};
            next[player] = stack;
            add({TreeAction::Kind::AllIn, stack}, decision(opp, next[0], next[1], raises + 1, prefix + "allin"));
        }
        Node& n = tree.nodes[static_cast<std::size_t>(index)];
        n.actions = std::move(actions);
        n.children = std::move(children);
        return index;
    }
};

Tree build(const TreeConfig& config, double stack, bool pushFold) {
    if (stack <= 1.0) throw std::runtime_error("the stack must be more than 1 big blind");
    Builder b{config, stack, pushFold, {}};
    b.tree.stack = stack;
    b.decision(0, 0.5, 1.0, 0, "");
    return std::move(b.tree);
}

}  // namespace

std::string sizeText(double bb) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", bb);
    std::string s = buf;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}

int Tree::decisionNodes() const {
    int n = 0;
    for (const Node& node : nodes) n += node.player >= 0 ? 1 : 0;
    return n;
}

int Tree::terminals(Terminal kind) const {
    int n = 0;
    for (const Node& node : nodes) n += node.terminal == kind ? 1 : 0;
    return n;
}

Tree buildTree(const TreeConfig& config, double stack) { return build(config, stack, false); }
Tree buildPushFoldTree(double stack) { return build(TreeConfig{}, stack, true); }

TreeConfig parseTreeConfig(std::string_view text) {
    TreeConfig c;
    c.reraise.clear();
    bool haveStacks = false, haveBuckets = false;
    std::size_t pos = 0;
    int lineNo = 0;
    const auto fail = [&](const std::string& m) { throw std::runtime_error("tree config line " + std::to_string(lineNo) + ": " + m); };
    const auto number = [&](std::string_view w) {
        const auto v = parseDecimal(w);
        if (!v || *v <= 0.0) fail("'" + std::string(w) + "' is not a positive number");
        return *v;
    };
    while (pos < text.size()) {
        const std::size_t end = std::min(text.find('\n', pos), text.size());
        const std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        ++lineNo;
        const auto words = splitWords(line);
        if (words.empty() || words[0].front() == '#') continue;
        const std::string_view key = words[0];
        if (key == "stacks") {
            for (std::size_t i = 1; i < words.size(); ++i) c.stacks.push_back(number(words[i]));
            haveStacks = true;
        } else if (key == "buckets") {
            for (std::size_t i = 1; i < words.size(); ++i) c.buckets.emplace_back(words[i]);
            haveBuckets = true;
        } else if (key == "open" && words.size() == 2) {
            c.open = number(words[1]);
        } else if (key == "limp_raise" && words.size() == 2) {
            c.limpRaise = number(words[1]);
        } else if (key == "reraise") {
            for (std::size_t i = 1; i < words.size(); ++i) c.reraise.push_back(number(words[i]));
        } else if (key == "allin_below" && words.size() == 2) {
            c.allinBelow = number(words[1]);
            if (c.allinBelow >= 1.0) fail("allin_below must be below 1");
        } else {
            fail("unknown or malformed setting '" + std::string(key) + "'");
        }
    }
    if (!haveStacks || c.stacks.empty()) throw std::runtime_error("tree config: no stacks");
    if (!haveBuckets || c.buckets.size() != c.stacks.size()) {
        throw std::runtime_error("tree config: give one bucket per stack");
    }
    if (c.open <= 1.0 || c.limpRaise <= 1.0) throw std::runtime_error("tree config: raises must be above 1 big blind");
    for (const double m : c.reraise) {
        if (m < 2.0) throw std::runtime_error("tree config: a re-raise multiple below 2 is not a legal min-raise in general");
    }
    return c;
}

}  // namespace poker::preflop
