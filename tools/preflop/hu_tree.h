#pragma once

// The heads-up preflop game tree (M11). Player 0 is the small blind, who has the button
// (position BTN) and acts first; player 1 is the big blind. Blinds are 0.5 and 1 big blind, no
// antes. Both players start with the same stack, counted before the blinds are posted.
//
// Sizes come from an editable file (data/strategy/hu_preflop_tree.txt); they are abstraction
// choices, not statistics:
//   stacks 6 10 15 20 30 50 100 200     stack depths to solve, in big blinds
//   buckets 0-8 8-12.5 ... 150+         the table bucket for each depth, in the same order
//   open 2.5                            the small blind's first raise, raise-to in big blinds
//   limp_raise 4                        the big blind's raise after a limp
//   reraise 3 2.2                       later raises: multiples of the raise faced (3-bet, 4-bet)
//   allin_below 0.333                   a raise leaving less than this share of the stack behind
//                                       becomes all-in
// Every player may also go all-in at any decision while the opponent is not all-in. After the
// last sized raise, only fold, call and all-in remain.
//
// Terminals: a fold; an all-in called (showdown, exact); and a call that is not all-in, or a
// check after a limp. The last kind is the shortcut: no betting after the flop, and the pot is
// split by all-in equity (optionally tilted, see Game::realization).

#include <string>
#include <string_view>
#include <vector>

namespace poker::preflop {

struct TreeConfig {
    std::vector<double> stacks;
    std::vector<std::string> buckets;  // one label per stack
    double open = 2.5;
    double limpRaise = 4.0;
    std::vector<double> reraise{3.0, 2.2};
    double allinBelow = 1.0 / 3.0;
};

TreeConfig parseTreeConfig(std::string_view text);  // throws std::runtime_error

enum class Terminal { None, Fold, AllIn, Shortcut };

struct TreeAction {
    enum class Kind { Fold, Check, Call, Raise, AllIn } kind;
    double toBB = 0.0;  // Raise and AllIn: the raise-to total
};

struct Node {
    int player = -1;  // 0: small blind (BTN), 1: big blind; -1 at a terminal
    Terminal terminal = Terminal::None;
    int folder = -1;
    double commit[2] = {0.0, 0.0};
    std::vector<TreeAction> actions;
    std::vector<int> children;
    std::string history = "-";  // format 2 history key of the actions before this node
    double pot() const { return commit[0] + commit[1]; }
};

struct Tree {
    double stack = 0.0;
    std::vector<Node> nodes;  // nodes[0] is the root
    int decisionNodes() const;
    int terminals(Terminal kind) const;
};

Tree buildTree(const TreeConfig& config, double stack);
// The push/fold game: the small blind folds or goes all-in; the big blind folds or calls.
Tree buildPushFoldTree(double stack);

// "2.5", "4", "26.4": a size as written in history keys and tables.
std::string sizeText(double bb);

}  // namespace poker::preflop
