#include "class_equity.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "core/cards/card_set.h"
#include "core/equity/hand_evaluator.h"
#include "core/strategy/hand_class.h"
#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker::preflop {

namespace {

const std::map<std::string, int>& classNumbers() {
    static const std::map<std::string, int> numbers = [] {
        std::map<std::string, int> m;
        const auto& all = allHandClasses();
        for (std::size_t i = 0; i < all.size(); ++i) m[all[i]] = static_cast<int>(i);
        return m;
    }();
    return numbers;
}

// The four cards of a matchup with suits renamed so that equivalent matchups get the same key.
std::uint32_t canonicalKey(const std::array<Card, 2>& a, const std::array<Card, 2>& b) {
    std::array<int, 4> perm{0, 1, 2, 3};
    std::uint32_t best = ~0u;
    do {
        const auto map = [&](Card c) { return Card(c.rank(), static_cast<Suit>(perm[static_cast<int>(c.suit())])).index(); };
        int a0 = map(a[0]), a1 = map(a[1]), b0 = map(b[0]), b1 = map(b[1]);
        if (a0 > a1) std::swap(a0, a1);
        if (b0 > b1) std::swap(b0, b1);
        const auto key = static_cast<std::uint32_t>((a1 << 18) | (a0 << 12) | (b1 << 6) | b0);
        best = std::min(best, key);
    } while (std::next_permutation(perm.begin(), perm.end()));
    return best;
}

}  // namespace

int classIndex(Card a, Card b) { return classNumbers().at(handClass(a, b)); }

const std::vector<std::array<Card, 2>>& classCombos(int cls) {
    static const std::vector<std::vector<std::array<Card, 2>>> combos = [] {
        std::vector<std::vector<std::array<Card, 2>>> out(kClasses);
        for (int x = 0; x < 52; ++x) {
            for (int y = x + 1; y < 52; ++y) {
                const Card a = Card::fromIndex(x), b = Card::fromIndex(y);
                out[static_cast<std::size_t>(classIndex(a, b))].push_back({a, b});
            }
        }
        return out;
    }();
    return combos.at(static_cast<std::size_t>(cls));
}

std::vector<double> pairCounts() {
    std::vector<double> w(kClasses * kClasses, 0.0);
    for (int i = 0; i < kClasses; ++i) {
        for (int j = 0; j < kClasses; ++j) {
            int n = 0;
            for (const auto& a : classCombos(i)) {
                const CardSet sa{a[0], a[1]};
                for (const auto& b : classCombos(j)) n += (sa.contains(b[0]) || sa.contains(b[1])) ? 0 : 1;
            }
            w[static_cast<std::size_t>(i * kClasses + j)] = n;
        }
    }
    return w;
}

double exactMatchupEquity(const std::array<Card, 2>& a, const std::array<Card, 2>& b) {
    const CardSet sa{a[0], a[1]}, sb{b[0], b[1]};
    std::array<std::uint64_t, 48> deck{};
    int n = 0;
    (CardSet::all() - sa - sb).forEach([&](Card c) { deck[static_cast<std::size_t>(n++)] = std::uint64_t{1} << c.index(); });
    std::uint64_t score = 0, boards = 0;  // score: 2 per win, 1 per tie
    for (int c1 = 0; c1 < n; ++c1) {
        for (int c2 = c1 + 1; c2 < n; ++c2) {
            const std::uint64_t m2 = deck[c1] | deck[c2];
            for (int c3 = c2 + 1; c3 < n; ++c3) {
                const std::uint64_t m3 = m2 | deck[c3];
                for (int c4 = c3 + 1; c4 < n; ++c4) {
                    const std::uint64_t m4 = m3 | deck[c4];
                    for (int c5 = c4 + 1; c5 < n; ++c5) {
                        const std::uint64_t board = m4 | deck[c5];
                        const HandRank ra = evaluate(CardSet(board | sa.bits()));
                        const HandRank rb = evaluate(CardSet(board | sb.bits()));
                        score += ra > rb ? 2 : ra == rb ? 1 : 0;
                        ++boards;
                    }
                }
            }
        }
    }
    return static_cast<double>(score) / (2.0 * static_cast<double>(boards));
}

std::vector<double> computeClassEquity(int threads, const std::function<void(std::size_t, std::size_t)>& progress,
                                       EquityRunInfo* info) {
    const auto start = std::chrono::steady_clock::now();
    // Distinct matchups for i <= j, and for each class pair the matchups it is made of.
    struct Use {
        int i, j;
        std::size_t job;
        bool swapped;  // the matchup is stored as (b, a)
    };
    std::map<std::uint32_t, std::size_t> jobOf;
    std::vector<std::pair<std::array<Card, 2>, std::array<Card, 2>>> jobs;
    std::vector<Use> uses;
    for (int i = 0; i < kClasses; ++i) {
        for (int j = i; j < kClasses; ++j) {
            for (const auto& a : classCombos(i)) {
                const CardSet sa{a[0], a[1]};
                for (const auto& b : classCombos(j)) {
                    if (sa.contains(b[0]) || sa.contains(b[1])) continue;
                    const std::uint32_t key = canonicalKey(a, b);
                    const std::uint32_t reverse = canonicalKey(b, a);
                    bool swapped = false;
                    auto it = jobOf.find(key);
                    if (it == jobOf.end() && (it = jobOf.find(reverse)) != jobOf.end()) swapped = true;
                    if (it == jobOf.end()) {
                        it = jobOf.emplace(key, jobs.size()).first;
                        jobs.push_back({a, b});
                    }
                    uses.push_back({i, j, it->second, swapped});
                }
            }
        }
    }

    std::vector<double> result(jobs.size(), 0.0);
    std::atomic<std::size_t> next{0}, done{0};
    std::mutex progressMutex;
    std::vector<std::thread> pool;
    for (int t = 0; t < std::max(1, threads); ++t) {
        pool.emplace_back([&] {
            for (std::size_t k; (k = next++) < jobs.size();) {
                result[k] = exactMatchupEquity(jobs[k].first, jobs[k].second);
                const std::size_t d = ++done;
                if (progress && d % 500 == 0) {
                    const std::lock_guard lock(progressMutex);
                    progress(d, jobs.size());
                }
            }
        });
    }
    for (auto& t : pool) t.join();

    std::vector<double> sum(kClasses * kClasses, 0.0), count(kClasses * kClasses, 0.0);
    for (const Use& u : uses) {
        const double e = u.swapped ? 1.0 - result[u.job] : result[u.job];
        const auto k = static_cast<std::size_t>(u.i * kClasses + u.j);
        sum[k] += e;
        count[k] += 1.0;
    }
    std::vector<double> equity(kClasses * kClasses, 0.5);
    for (int i = 0; i < kClasses; ++i) {
        for (int j = i; j < kClasses; ++j) {
            const auto k = static_cast<std::size_t>(i * kClasses + j);
            const double e = count[k] > 0 ? sum[k] / count[k] : 0.5;
            equity[k] = e;
            equity[static_cast<std::size_t>(j * kClasses + i)] = 1.0 - e;
        }
    }
    for (int i = 0; i < kClasses; ++i) equity[static_cast<std::size_t>(i * kClasses + i)] = 0.5;  // exactly, by symmetry
    if (info) {
        info->matchups = jobs.size();
        info->seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }
    return equity;
}

std::string formatClassEquity(const std::vector<double>& equity, const std::string& header) {
    std::ostringstream out;
    out << header;
    out << "format poker-class-equity 1\n";
    const auto& names = allHandClasses();
    char buf[32];
    for (int i = 0; i < kClasses; ++i) {
        out << "row " << names[static_cast<std::size_t>(i)];
        for (int j = 0; j < kClasses; ++j) {
            std::snprintf(buf, sizeof buf, " %.7f", equity[static_cast<std::size_t>(i * kClasses + j)]);
            out << buf;
        }
        out << '\n';
    }
    return out.str();
}

std::vector<double> parseClassEquity(std::string_view text) {
    std::vector<double> equity(kClasses * kClasses, -1.0);
    bool format = false;
    int rows = 0;
    std::size_t pos = 0;
    int lineNo = 0;
    const auto fail = [&](const std::string& m) { throw std::runtime_error("class equity line " + std::to_string(lineNo) + ": " + m); };
    while (pos < text.size()) {
        const std::size_t end = std::min(text.find('\n', pos), text.size());
        const std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        ++lineNo;
        const auto words = splitWords(line);
        if (words.empty() || words[0].front() == '#') continue;
        if (!format) {
            if (words.size() != 3 || words[0] != "format" || words[1] != "poker-class-equity" || words[2] != "1") {
                fail("expected 'format poker-class-equity 1'");
            }
            format = true;
            continue;
        }
        if (words[0] != "row" || words.size() != 2 + kClasses) fail("expected 'row <class>' and 169 numbers");
        if (allHandClasses()[static_cast<std::size_t>(rows)] != words[1]) fail("rows must be in the standard class order");
        for (int j = 0; j < kClasses; ++j) {
            const auto v = parseDecimal(words[static_cast<std::size_t>(2 + j)]);
            if (!v || *v < 0.0 || *v > 1.0) fail("an equity must be a number from 0 to 1");
            equity[static_cast<std::size_t>(rows * kClasses + j)] = *v;
        }
        ++rows;
    }
    if (rows != kClasses) throw std::runtime_error("class equity: expected 169 rows, found " + std::to_string(rows));
    for (int i = 0; i < kClasses; ++i) {
        for (int j = 0; j < kClasses; ++j) {
            const double s = equity[static_cast<std::size_t>(i * kClasses + j)] + equity[static_cast<std::size_t>(j * kClasses + i)];
            if (std::abs(s - 1.0) > 2e-7) throw std::runtime_error("class equity: equity(i, j) + equity(j, i) is not 1");
        }
    }
    return equity;
}

}  // namespace poker::preflop
