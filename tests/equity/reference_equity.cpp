#include "reference_equity.h"

#include <algorithm>

#include "../reference_evaluator.h"

namespace poker::testing {

namespace {

bool contains(const std::vector<Card>& cards, Card c) {
    return std::find(cards.begin(), cards.end(), c) != cards.end();
}

struct Walk {
    const std::vector<Range>& opponents;
    std::vector<std::vector<Card>> holes;  // hero first
    std::vector<Card> used;
    std::vector<Card> board;
    ReferenceEquity result;

    void scoreBoard(double weight) {
        std::vector<HandRank> ranks;
        for (const auto& hole : holes) {
            std::vector<Card> seven = hole;
            seven.insert(seven.end(), board.begin(), board.end());
            ranks.push_back(referenceEvaluate(seven));
        }
        const HandRank best = *std::max_element(ranks.begin(), ranks.end());
        const auto winners = static_cast<double>(std::count(ranks.begin(), ranks.end(), best));
        for (std::size_t p = 0; p < ranks.size(); ++p) {
            if (ranks[p] == best) {
                result.equity[p] += weight / winners;
            }
        }
        result.totalWeight += weight;
        ++result.cases;
    }

    // Adds board cards one at a time, each above the previous one, until there are five.
    void completeBoard(int minIndex, double weight) {
        if (board.size() == 5) {
            scoreBoard(weight);
            return;
        }
        for (int i = minIndex; i < 52; ++i) {
            const Card c = Card::fromIndex(i);
            if (contains(used, c)) {
                continue;
            }
            board.push_back(c);
            used.push_back(c);
            completeBoard(i + 1, weight);
            used.pop_back();
            board.pop_back();
        }
    }

    void dealOpponent(std::size_t i, double weight) {
        if (i == opponents.size()) {
            completeBoard(0, weight);
            return;
        }
        for (int a = 0; a < 52; ++a) {
            for (int b = a + 1; b < 52; ++b) {
                const Card ca = Card::fromIndex(a);
                const Card cb = Card::fromIndex(b);
                if (contains(used, ca) || contains(used, cb)) {
                    continue;
                }
                const double w = opponents[i].weight(ca, cb);
                if (w == 0.0) {
                    continue;
                }
                holes.push_back({ca, cb});
                used.push_back(ca);
                used.push_back(cb);
                dealOpponent(i + 1, weight * w);
                used.pop_back();
                used.pop_back();
                holes.pop_back();
            }
        }
    }
};

}  // namespace

ReferenceEquity referenceEquity(const std::array<Card, 2>& hero, const std::vector<Range>& opponents,
                                const std::vector<Card>& board, const std::vector<Card>& dead) {
    Walk walk{opponents, {{hero[0], hero[1]}}, {}, board, {}};
    walk.used = {hero[0], hero[1]};
    walk.used.insert(walk.used.end(), board.begin(), board.end());
    walk.used.insert(walk.used.end(), dead.begin(), dead.end());
    walk.result.equity.assign(opponents.size() + 1, 0.0);
    walk.dealOpponent(0, 1.0);
    for (double& e : walk.result.equity) {
        e /= walk.result.totalWeight;
    }
    return walk.result;
}

}  // namespace poker::testing
