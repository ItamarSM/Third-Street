// Generates data/ranges/preflop_order.txt: the 169 preflop hand classes ordered by all-in
// equity against N-1 random hands, for N = 2 to 9 players, by Monte Carlo.
//
// Usage: hand_order <output file> [--seed S] [--verify] [--base-samples N] [--max-samples N]
//
// Every class starts with a base number of samples. Neighbouring classes whose equities are
// closer than kSigmas combined standard errors get more samples (doubling) until every gap is
// at least that wide, so a second run cannot swap neighbours except with negligible
// probability. A pair still that close when both classes have reached the sample cap is
// treated as tied: tied neighbours are put in a fixed order (see hand_order_ties.h) and listed
// in the file header. --verify repeats the whole computation with a different seed and fails
// unless every pair that is not tied in either run comes out in the same order. Each
// (players, class, round) has its own seed derived from S, so the result does not depend on
// thread scheduling.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/cards/card_set.h"
#include "core/equity/hand_evaluator.h"
#include "core/random.h"
#include "core/strategy/hand_class.h"
#include "hand_order_ties.h"

using namespace poker;

namespace {

std::uint64_t kBaseSamples = 4'000'000;    // settable for quick test runs
std::uint64_t kMaxSamples = 1'024'000'000;
constexpr double kSigmas = 5.0;

struct Stat {
    double sum = 0.0;
    double sumSquares = 0.0;
    std::uint64_t n = 0;
    double mean() const { return sum / static_cast<double>(n); }
    double standardError() const {
        const double m = mean();
        return std::sqrt(std::max(0.0, sumSquares / static_cast<double>(n) - m * m) / static_cast<double>(n));
    }
};

// One card pair standing for a class (all combos of a class have the same equity against
// uniformly random hands, by suit symmetry).
std::array<Card, 2> representative(const std::string& cls) {
    const Rank hi = *parseRank(cls[0]);
    const Rank lo = *parseRank(cls[1]);
    if (cls.size() == 2) return {Card(hi, Suit::Spades), Card(lo, Suit::Hearts)};
    if (cls[2] == 's') return {Card(hi, Suit::Spades), Card(lo, Suit::Spades)};
    return {Card(hi, Suit::Spades), Card(lo, Suit::Hearts)};
}

std::uint64_t mix(std::uint64_t x) {  // splitmix64 finaliser
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

void sample(const std::array<Card, 2>& hero, int players, std::uint64_t samples, std::uint64_t seed, Stat& stat) {
    Rng rng(seed);
    const CardSet heroSet{hero[0], hero[1]};
    std::vector<int> deck;
    (CardSet::all() - heroSet).forEach([&](Card c) { deck.push_back(c.index()); });
    const std::uint64_t heroMask = heroSet.bits();
    const int opponents = players - 1;
    const std::size_t draw = static_cast<std::size_t>(2 * opponents + 5);
    for (std::uint64_t t = 0; t < samples; ++t) {
        for (std::size_t k = 0; k < draw; ++k) {
            const auto j = k + static_cast<std::size_t>(uniformBelow(rng, deck.size() - k));
            std::swap(deck[k], deck[j]);
        }
        std::uint64_t board = 0;
        for (std::size_t k = 0; k < 5; ++k) board |= std::uint64_t{1} << deck[k];
        const HandRank mine = evaluate(CardSet(heroMask | board));
        int better = 0;
        int tied = 0;
        for (int o = 0; o < opponents; ++o) {
            const std::uint64_t hole = (std::uint64_t{1} << deck[5 + 2 * o]) | (std::uint64_t{1} << deck[6 + 2 * o]);
            const HandRank theirs = evaluate(CardSet(hole | board));
            better += theirs > mine ? 1 : 0;
            tied += theirs == mine ? 1 : 0;
        }
        const double share = better > 0 ? 0.0 : 1.0 / (1 + tied);
        stat.sum += share;
        stat.sumSquares += share * share;
        ++stat.n;
    }
}

struct Tie {
    std::string a, b;
    double difference;
    double sigma;  // combined standard error
};

struct PlayerResult {
    tools::TiedOrder order;
    std::map<std::string, Stat> stats;
    std::vector<Tie> ties;
};

struct Result {
    std::map<int, PlayerResult> byPlayers;
};

Result compute(std::uint64_t seed) {
    const auto& classes = allHandClasses();
    Result result;
    const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    for (int players = 2; players <= 9; ++players) {
        std::vector<Stat> stats(classes.size());
        std::vector<std::uint64_t> want(classes.size(), kBaseSamples);
        for (int round = 0;; ++round) {
            // Bring every class up to its wanted sample count, in parallel.
            std::atomic<std::size_t> next{0};
            std::vector<std::thread> pool;
            for (unsigned w = 0; w < threads; ++w) {
                pool.emplace_back([&] {
                    for (std::size_t i = next++; i < classes.size(); i = next++) {
                        if (stats[i].n < want[i]) {
                            Stat extra;
                            const std::uint64_t s = mix(seed ^ mix(static_cast<std::uint64_t>(players) << 40 |
                                                                    static_cast<std::uint64_t>(i) << 16 |
                                                                    static_cast<std::uint64_t>(round)));
                            sample(representative(classes[i]), players, want[i] - stats[i].n, s, extra);
                            stats[i].sum += extra.sum;
                            stats[i].sumSquares += extra.sumSquares;
                            stats[i].n += extra.n;
                        }
                    }
                });
            }
            for (auto& t : pool) t.join();

            std::vector<std::size_t> order(classes.size());
            for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
                return stats[a].mean() > stats[b].mean();
            });
            int close = 0;
            int growing = 0;
            std::vector<bool> tiedWithNext(order.size(), false);
            std::vector<Tie> ties;
            for (std::size_t k = 0; k + 1 < order.size(); ++k) {
                const Stat& a = stats[order[k]];
                const Stat& b = stats[order[k + 1]];
                const double sigma = std::hypot(a.standardError(), b.standardError());
                if (a.mean() - b.mean() < kSigmas * sigma) {
                    ++close;
                    bool grew = false;
                    for (const std::size_t i : {order[k], order[k + 1]}) {
                        if (stats[i].n * 2 <= kMaxSamples) {
                            want[i] = std::max(want[i], stats[i].n * 2);
                            grew = true;
                        }
                    }
                    if (grew) {
                        ++growing;
                    } else {
                        tiedWithNext[k] = true;  // both at the cap and still this close
                        ties.push_back({classes[order[k]], classes[order[k + 1]], a.mean() - b.mean(), sigma});
                    }
                }
            }
            std::fprintf(stderr, "  %d players, round %d: %d neighbouring pairs closer than %.0f sigma (%d tied)\n",
                         players, round, close, kSigmas, close - growing);
            if (growing == 0) {
                std::vector<tools::RankedClass> ranked;
                for (const std::size_t i : order) ranked.push_back({classes[i], stats[i].mean()});
                PlayerResult& out = result.byPlayers[players];
                out.order = tools::orderWithTies(ranked, tiedWithNext);
                for (std::size_t i = 0; i < classes.size(); ++i) out.stats[classes[i]] = stats[i];
                out.ties = std::move(ties);
                break;
            }
        }
    }
    return result;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: hand_order <output file> [--seed S] [--verify] [--base-samples N] [--max-samples N]\n";
        return 2;
    }
    const std::string path = argv[1];
    std::uint64_t seed = 20261211;
    bool verify = false;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--seed" && i + 1 < argc) {
            seed = std::stoull(argv[++i]);
        } else if (arg == "--base-samples" && i + 1 < argc) {
            kBaseSamples = std::stoull(argv[++i]);
        } else if (arg == "--max-samples" && i + 1 < argc) {
            kMaxSamples = std::stoull(argv[++i]);
        } else if (arg == "--verify") {
            verify = true;
        } else {
            std::cerr << "unknown argument: " << arg << "\n";
            return 2;
        }
    }

    const auto start = std::chrono::steady_clock::now();
    std::cerr << "computing with seed " << seed << "\n";
    const Result result = compute(seed);
    std::size_t tieCount = 0;
    for (const auto& [players, r] : result.byPlayers) tieCount += r.ties.size();
    std::string verified = "not run";
    if (verify) {
        const std::uint64_t seed2 = mix(seed);
        std::cerr << "verifying with seed " << seed2 << "\n";
        const Result check = compute(seed2);
        bool sameExactly = true;
        for (const auto& [players, r] : result.byPlayers) {
            const tools::TiedOrder& other = check.byPlayers.at(players).order;
            if (!tools::sameOrderExceptTies(r.order, other)) {
                std::cerr << "the order for " << players << " players differs outside tied hands\n";
                return 1;
            }
            sameExactly = sameExactly && r.order.order == other.order;
        }
        verified = "a second run with seed " + std::to_string(seed2) + " gave the same order" +
                   (sameExactly ? std::string() : std::string(" (apart from tied hands)"));
    }
    const double minutes =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / 60.0;

    double maxSe = 0.0;
    std::uint64_t minN = ~0ull, maxN = 0;
    for (const auto& [players, r] : result.byPlayers) {
        for (const auto& [cls, s] : r.stats) {
            maxSe = std::max(maxSe, s.standardError());
            minN = std::min(minN, s.n);
            maxN = std::max(maxN, s.n);
        }
    }

    std::ofstream out(path);
    char buf[1024];
    out << "# Preflop hand order: the 169 hand classes ranked by all-in equity against N-1 random\n"
           "# hands, for N = 2 to 9 players. Computed, not hand-written: Monte Carlo by tools/hand_order.\n"
           "# Regenerate with: build/tools/hand_order data/ranges/preflop_order.txt --verify\n";
    out << "# seed " << seed << "\n";
    std::snprintf(buf, sizeof buf, "# samples per class: %llu to %llu (more where neighbours were close)\n",
                  static_cast<unsigned long long>(minN), static_cast<unsigned long long>(maxN));
    out << buf;
    std::snprintf(buf, sizeof buf, "# largest standard error of an equity: %.6f\n", maxSe);
    out << buf;
    if (tieCount == 0) {
        std::snprintf(buf, sizeof buf,
                      "# every pair of neighbours is at least %.0f combined standard errors apart\n", kSigmas);
        out << buf;
    } else {
        std::snprintf(buf, sizeof buf,
                      "# every pair of neighbours is at least %.0f combined standard errors apart, except these\n"
                      "# tied pairs: their equities are equal within the standard error even at the cap of %llu\n"
                      "# samples per class, so they are put in a fixed order instead (pairs, then suited, then\n"
                      "# offsuit, higher ranks first). Their places may swap if regenerated with another seed.\n",
                      kSigmas, static_cast<unsigned long long>(kMaxSamples));
        out << buf;
        for (const auto& [players, r] : result.byPlayers) {
            for (const Tie& tie : r.ties) {
                std::snprintf(buf, sizeof buf, "#   %d players: %s and %s (difference %.6f, combined standard error %.6f)\n",
                              players, tie.a.c_str(), tie.b.c_str(), tie.difference, tie.sigma);
                out << buf;
            }
        }
    }
    out << "# verification: " << verified << "\n";
    std::snprintf(buf, sizeof buf, "# run time: %.1f minutes\n", minutes);
    out << buf;
    out << "# columns: players  place  class  equity  standard_error  samples\n";
    out << "format preflop-order 1\n";
    for (const auto& [players, r] : result.byPlayers) {
        for (std::size_t k = 0; k < r.order.order.size(); ++k) {
            const std::string& cls = r.order.order[k];
            const Stat& s = r.stats.at(cls);
            std::snprintf(buf, sizeof buf, "%d %zu %s %.6f %.6f %llu\n", players, k + 1, cls.c_str(), s.mean(),
                          s.standardError(), static_cast<unsigned long long>(s.n));
            out << buf;
        }
    }
    std::cerr << "wrote " << path << " in " << minutes << " minutes\n";
    return 0;
}
