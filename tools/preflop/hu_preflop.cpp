// Heads-up preflop solver pilot (M11). Offline tool; never run by the build or the tests.
//
//   hu_preflop equity <out file> [--threads N]
//       Computes the exact 169 x 169 class equity matrix (data/equity/hu_class_equity.txt).
//   hu_preflop pushfold <equity file> <reference file> [--target-mbb X]
//       Solves push/fold from 1.1 to 20 big blinds in 0.1 steps and compares with the reference.
//   hu_preflop solve <equity file> <tree file> <out table> [--target-mbb X] [--max-iterations N]
//       Solves the full tree at every stack in the tree file, writes the approximate table, and
//       reports run times, convergence, exposure to the shortcut and the sensitivity run.
//
// Reports are Markdown on standard output.

#include <sys/resource.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <thread>

#include "class_equity.h"
#include "cfr.h"
#include "hu_tree.h"
#include "push_fold.h"
#include "table_writer.h"
#include "core/strategy/hand_class.h"

using namespace poker;
using namespace poker::preflop;

namespace {

using Clock = std::chrono::steady_clock;

double seconds(Clock::time_point since) { return std::chrono::duration<double>(Clock::now() - since).count(); }

double peakMemoryMB() {
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
    return static_cast<double>(u.ru_maxrss) / (1024.0 * 1024.0);  // bytes on macOS
#else
    return static_cast<double>(u.ru_maxrss) / 1024.0;  // kilobytes on Linux
#endif
}

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(path + ": cannot open the file");
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

double option(int argc, char** argv, const std::string& name, double fallback) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (argv[i] == name) return std::stod(argv[i + 1]);
    }
    return fallback;
}

Game loadGame(const std::string& equityPath) { return Game(pairCounts(), parseClassEquity(readFile(equityPath))); }

int equityCommand(int argc, char** argv) {
    const std::string out = argv[2];
    const int threads = static_cast<int>(option(argc, argv, "--threads", std::thread::hardware_concurrency()));
    EquityRunInfo info;
    const auto eq = computeClassEquity(threads, [](std::size_t done, std::size_t total) {
        std::fprintf(stderr, "\r%zu / %zu matchups", done, total);
    }, &info);
    std::fprintf(stderr, "\n");
    std::ostringstream header;
    header << "# Heads-up all-in equity between the 169 preflop hand classes, computed by tools/hu_preflop (M11).\n"
           << "# Row class against column class: the average over every pair of combos that share no card, each pair\n"
           << "# enumerated exactly over all 1,712,304 boards (a tie counts half). Computed, not estimated: "
           << info.matchups << " distinct\n# matchups after suit symmetry. Regenerate with: hu_preflop equity <this file>\n";
    std::ofstream(out, std::ios::binary) << formatClassEquity(eq, header.str());
    std::printf("| Step | Result |\n|---|---|\n");
    std::printf("| Distinct matchups (suit symmetry) | %zu |\n", info.matchups);
    std::printf("| Threads | %d |\n", threads);
    std::printf("| Wall time | %.1f s |\n", info.seconds);
    std::printf("| Peak memory | %.0f MB |\n", peakMemoryMB());
    return 0;
}

int pushFoldCommand(int argc, char** argv) {
    const auto start = Clock::now();
    const Game game = loadGame(argv[2]);
    const double loadSeconds = seconds(start);
    const PushFoldReference ref = parsePushFoldReference(readFile(argv[3]));
    const double target = option(argc, argv, "--target-mbb", 0.05) / 1000.0;
    const PushFoldComparison c = comparePushFold(game, ref, 1.1, 20.0, 0.1, target, 200000);
    int iterations = 0, maxIterations = 0;
    for (const auto& s : c.solves) {
        iterations += s.iterations;
        maxIterations = std::max(maxIterations, s.iterations);
    }
    std::printf("## Push/fold check\n\n%s\n", ref.source.c_str());
    std::printf("| Measure | Result |\n|---|---|\n");
    std::printf("| Stacks solved | %zu (%.1f to %.1f bb, step 0.1) |\n", c.stacks.size(), c.stacks.front(), c.stacks.back());
    std::printf("| Time (all stacks) | %.1f s, plus %.2f s to load the equity file |\n", c.seconds, loadSeconds);
    std::printf("| Iterations per stack | %.0f on average, %d at most |\n", static_cast<double>(iterations) / c.stacks.size(), maxIterations);
    std::printf("| Largest exploitability | %.4f mbb per hand |\n", c.maxExploitability * 1000.0);
    std::printf("| Cells agreeing, push (combo-weighted) | %.2f%% |\n", 100.0 * c.cellAgreementPush);
    std::printf("| Cells agreeing, call (combo-weighted) | %.2f%% |\n", 100.0 * c.cellAgreementCall);
    std::printf("| Classes matching, push | %d of 169 (%.1f%%) |\n", c.classesMatchingPush, 100.0 * c.classesMatchingPush / 169.0);
    std::printf("| Classes matching, call | %d of 169 (%.1f%%) |\n", c.classesMatchingCall, 100.0 * c.classesMatchingCall / 169.0);
    std::printf("| Peak memory | %.0f MB |\n\n", peakMemoryMB());
    int near = 0;
    double largestNearGain = 0.0;
    for (const auto& d : c.disagreements) {
        if (d.nearBoundary) {
            ++near;
            largestNearGain = std::max(largestNearGain, std::abs(d.gain));
        }
    }
    std::printf("Disagreements within one 0.1 bb step of a chart boundary: %d (largest EV gap %.4f bb).\n\n", near, largestNearGain);
    std::printf("Disagreements away from a chart boundary:\n\n| Hand | Side | Stack | Our frequency | Our EV gap (bb) |\n|---|---|---|---|---|\n");
    int far = 0;
    for (const auto& d : c.disagreements) {
        if (d.nearBoundary) continue;
        ++far;
        std::printf("| %s | %s | %.1f | %.3f | %+.4f |\n", d.handClass.c_str(), d.caller ? "call" : "push", d.stack, d.frequency, d.gain);
    }
    if (far == 0) std::printf("| none | | | | |\n");
    std::printf("\nSmall blind's value at selected stacks (bb per hand): ");
    for (const auto& s : c.solves) {
        const double x = s.stack;
        if (std::abs(x - 2.0) < 1e-9 || std::abs(x - 5.0) < 1e-9 || std::abs(x - 10.0) < 1e-9 || std::abs(x - 15.0) < 1e-9 ||
            std::abs(x - 20.0) < 1e-9) {
            std::printf("%.0f bb: %+.4f; ", x, s.valueSmallBlind);
        }
    }
    std::printf("\n");
    return 0;
}

std::string mainAction(const Tree& tree, int node, const std::vector<ClassVector>& s, std::size_t cls) {
    std::size_t best = 0;
    for (std::size_t a = 1; a < s.size(); ++a) {
        if (s[a][cls] > s[best][cls]) best = a;
    }
    const TreeAction& a = tree.nodes[static_cast<std::size_t>(node)].actions[best];
    return std::to_string(static_cast<int>(a.kind)) + ":" + sizeText(a.toBB);
}

int solveCommand(int argc, char** argv) {
    const auto loadStart = Clock::now();
    const Game game = loadGame(argv[2]);
    const double loadSeconds = seconds(loadStart);
    const TreeConfig config = parseTreeConfig(readFile(argv[3]));
    const std::string outPath = argv[4];
    const double target = option(argc, argv, "--target-mbb", 0.5) / 1000.0;
    const int maxIterations = static_cast<int>(option(argc, argv, "--max-iterations", 20000));
    const std::vector<double> thresholds{10.0, 5.0, 2.0, 1.0, 0.5};

    Game tilted = game;
    tilted.realization = 0.9;

    struct Depth {
        double stack;
        Tree tree;
        std::unique_ptr<Solver> solver, sensitivity;
        double exploitability = 0.0, sensitivityExploitability = 0.0;
        double seconds = 0.0, sensitivitySeconds = 0.0;
        std::vector<std::pair<int, double>> reached;  // [threshold index] -> iterations, seconds
        std::map<double, std::pair<int, double>> firstBelow;
    };
    std::vector<Depth> depths;
    depths.reserve(config.stacks.size());

    const auto run = [&](Solver& solver, Depth* record) {
        const auto start = Clock::now();
        double e = solver.exploitability();
        while (solver.iterations() < maxIterations) {
            solver.iterate(25);
            e = solver.exploitability();
            if (record) {
                for (const double t : thresholds) {
                    if (e * 1000.0 < t && !record->firstBelow.count(t)) record->firstBelow[t] = {solver.iterations(), seconds(start)};
                }
            }
            if (e < target) break;
        }
        return std::pair{e, seconds(start)};
    };

    for (std::size_t k = 0; k < config.stacks.size(); ++k) {
        Depth d;
        d.stack = config.stacks[k];
        d.tree = buildTree(config, d.stack);
        depths.push_back(std::move(d));
        Depth& depth = depths.back();
        depth.solver = std::make_unique<Solver>(depth.tree, game);
        std::tie(depth.exploitability, depth.seconds) = run(*depth.solver, &depth);
        depth.sensitivity = std::make_unique<Solver>(depth.tree, tilted);
        std::tie(depth.sensitivityExploitability, depth.sensitivitySeconds) = run(*depth.sensitivity, nullptr);
        std::fprintf(stderr, "%.0f bb: %d iterations, %.2f mbb, %.1f s\n", depth.stack, depth.solver->iterations(),
                     depth.exploitability * 1000.0, depth.seconds);
    }

    // The table.
    std::vector<SolvedDepth> solved;
    for (std::size_t k = 0; k < depths.size(); ++k) {
        solved.push_back({config.buckets[k], depths[k].solver.get(), std::round(depths[k].exploitability * 1e6) / 1000.0});
    }
    const std::string table = writeApproximateTable(
        solved, config.buckets,
        {"Simplified game: blinds 0.5/1, no antes, sizes from data/strategy/hu_preflop_tree.txt. A call that is not",
         "all-in, or a check after a limp, ends the hand: no betting after the flop, the pot is split by all-in equity.",
         "Hands that end all-in or with a fold are played exactly. Position, playability, implied odds and rake after",
         "the flop are not modelled; see docs/reports/m11_heads_up_pilot.md for how much of the game that touches.",
         "Solved with CFR+ over the 169 hand classes, exact equities (data/equity/hu_class_equity.txt).",
         "Each stack's table covers its bucket; the stack actually solved is in the section comment."});
    std::ofstream(outPath, std::ios::binary) << table;

    // Report.
    std::printf("## Full tree\n\nEquity file loaded in %.2f s. Target exploitability %.2f mbb per hand, at most %d iterations.\n\n",
                loadSeconds, target * 1000.0, maxIterations);
    std::printf("| Stack | Bucket | Decision nodes | Terminals (fold / all-in / shortcut) | Iterations | Time | Exploitability (mbb/hand) | SB value (bb/hand) |\n");
    std::printf("|---|---|---|---|---|---|---|---|\n");
    double totalSeconds = 0.0;
    for (std::size_t k = 0; k < depths.size(); ++k) {
        const Depth& d = depths[k];
        totalSeconds += d.seconds + d.sensitivitySeconds;
        std::printf("| %s bb | %s | %d | %d / %d / %d | %d | %.1f s | %.3f | %+.4f |\n", sizeText(d.stack).c_str(),
                    config.buckets[k].c_str(), d.tree.decisionNodes(), d.tree.terminals(Terminal::Fold),
                    d.tree.terminals(Terminal::AllIn), d.tree.terminals(Terminal::Shortcut), d.solver->iterations(), d.seconds,
                    d.exploitability * 1000.0, d.solver->valueSmallBlind());
    }
    std::printf("\nConvergence: iterations (and seconds) until the exploitability first fell below each level.\n\n| Stack |");
    for (const double t : thresholds) std::printf(" < %g mbb |", t);
    std::printf("\n|---|");
    for (std::size_t t = 0; t < thresholds.size(); ++t) std::printf("---|");
    std::printf("\n");
    for (const Depth& d : depths) {
        std::printf("| %s bb |", sizeText(d.stack).c_str());
        for (const double t : thresholds) {
            const auto it = d.firstBelow.find(t);
            if (it == d.firstBelow.end()) std::printf(" not reached |");
            else std::printf(" %d (%.1f s) |", it->second.first, it->second.second);
        }
        std::printf("\n");
    }

    std::printf("\n## Exposure to the shortcut\n\nUnder the solved strategies: how often a hand ends at each kind of terminal, and the share of\n"
                "the expected final pot that is decided at shortcut terminals (split by equity instead of played out).\n\n");
    std::printf("| Stack | Ends with a fold | Ends all-in | Ends at the shortcut | Pot share at the shortcut | Average pot (bb) |\n|---|---|---|---|---|---|\n");
    for (const Depth& d : depths) {
        const Exposure e = d.solver->exposure();
        std::printf("| %s bb | %.1f%% | %.1f%% | %.1f%% | %.1f%% | %.2f |\n", sizeText(d.stack).c_str(), 100.0 * e.handsAtFold,
                    100.0 * e.handsAtAllIn, 100.0 * e.handsAtShortcut, 100.0 * e.potShareAtShortcut, e.averagePot);
    }

    std::printf("\n## Sensitivity to the shortcut\n\nRe-solved with the big blind (out of position after the flop) keeping 90%% of its equity at\n"
                "shortcut terminals and the small blind the rest. This is a probe, not a claim about real equity\n"
                "realization. Combos whose most frequent action changes (combo-weighted; all nodes weighted by how\n"
                "often they are reached in the base solution):\n\n");
    std::printf("| Stack | First action (BTN) | BB facing the open | All nodes | SB value change (bb/hand) | Exploitability of the probe (mbb) |\n|---|---|---|---|---|---|\n");
    for (const Depth& d : depths) {
        const auto reach = d.solver->nodeReach();
        double weighted = 0.0, weights = 0.0, root = 0.0, bbOpen = 0.0;
        bool haveOpen = false;
        for (std::size_t n = 0; n < d.tree.nodes.size(); ++n) {
            const Node& node = d.tree.nodes[n];
            if (node.player < 0) continue;
            const auto a = d.solver->strategy(static_cast<int>(n));
            const auto b = d.sensitivity->strategy(static_cast<int>(n));
            double changed = 0.0;
            for (std::size_t i = 0; i < static_cast<std::size_t>(kClasses); ++i) {
                if (mainAction(d.tree, static_cast<int>(n), a, i) != mainAction(d.tree, static_cast<int>(n), b, i)) {
                    changed += static_cast<double>(classCombos(static_cast<int>(i)).size()) / 1326.0;
                }
            }
            weighted += reach[n] * changed;
            weights += reach[n];
            if (n == 0) root = changed;
            if (node.history.rfind("BTN:open:", 0) == 0 && node.history.find(' ') == std::string::npos) {
                bbOpen = changed;
                haveOpen = true;
            }
        }
        char open[32] = "no open";
        if (haveOpen) std::snprintf(open, sizeof open, "%.1f%%", 100.0 * bbOpen);
        std::printf("| %s bb | %.1f%% | %s | %.1f%% | %+.4f | %.3f |\n", sizeText(d.stack).c_str(), 100.0 * root, open,
                    100.0 * weighted / weights, d.sensitivity->valueSmallBlind() - d.solver->valueSmallBlind(),
                    d.sensitivityExploitability * 1000.0);
    }

    std::printf("\n## Full tree against push/fold at short stacks\n\n| Stack | SB value, full tree | SB value, push/fold | SB hands going all-in first | SB hands open-raising | SB hands limping | SB hands folding |\n|---|---|---|---|---|---|---|\n");
    for (const Depth& d : depths) {
        if (d.stack > 20.0) continue;
        const PushFoldSolve pf = solvePushFold(game, d.stack, 0.05 / 1000.0, 200000);
        const auto s = d.solver->strategy(0);
        const Node& root = d.tree.nodes[0];
        double allin = 0.0, raise = 0.0, limp = 0.0, fold = 0.0;
        for (std::size_t a = 0; a < root.actions.size(); ++a) {
            double share = 0.0;
            for (std::size_t i = 0; i < static_cast<std::size_t>(kClasses); ++i) {
                share += s[a][i] * static_cast<double>(classCombos(static_cast<int>(i)).size()) / 1326.0;
            }
            switch (root.actions[a].kind) {
                case TreeAction::Kind::AllIn: allin += share; break;
                case TreeAction::Kind::Raise: raise += share; break;
                case TreeAction::Kind::Call: limp += share; break;
                default: fold += share; break;
            }
        }
        std::printf("| %s bb | %+.4f | %+.4f | %.1f%% | %.1f%% | %.1f%% | %.1f%% |\n", sizeText(d.stack).c_str(),
                    d.solver->valueSmallBlind(), pf.valueSmallBlind, 100.0 * allin, 100.0 * raise, 100.0 * limp, 100.0 * fold);
    }

    std::ifstream written(outPath, std::ios::binary | std::ios::ate);
    std::printf("\n## Resources\n\n| Measure | Result |\n|---|---|\n");
    std::printf("| All solves, base and sensitivity | %.1f s |\n", totalSeconds);
    std::printf("| Peak memory | %.0f MB |\n", peakMemoryMB());
    std::printf("| Table file | %s, %.0f KB |\n", outPath.c_str(), static_cast<double>(written.tellg()) / 1024.0);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const std::string command = argc > 1 ? argv[1] : "";
        if (command == "equity" && argc >= 3) return equityCommand(argc, argv);
        if (command == "pushfold" && argc >= 4) return pushFoldCommand(argc, argv);
        if (command == "solve" && argc >= 5) return solveCommand(argc, argv);
        std::fprintf(stderr,
                     "usage: hu_preflop equity <out> [--threads N]\n"
                     "       hu_preflop pushfold <equity> <reference> [--target-mbb X]\n"
                     "       hu_preflop solve <equity> <tree> <out table> [--target-mbb X] [--max-iterations N]\n");
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
