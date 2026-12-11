#include "reference_evaluator.h"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace poker::testing {

HandRank referenceEvaluate5(std::span<const Card> five) {
    if (five.size() != 5) {
        throw std::invalid_argument("referenceEvaluate5 needs exactly 5 cards");
    }

    // Group ranks as (count, rank), sorted by count then rank, both descending.
    std::vector<std::pair<int, int>> groups;
    for (const Card c : five) {
        const int r = static_cast<int>(c.rank());
        auto it = std::find_if(groups.begin(), groups.end(),
                               [&](const auto& g) { return g.second == r; });
        if (it == groups.end()) {
            groups.emplace_back(1, r);
        } else {
            ++it->first;
        }
    }
    std::sort(groups.begin(), groups.end(), std::greater<>());

    std::vector<Rank> ordered;
    for (const auto& g : groups) {
        ordered.push_back(static_cast<Rank>(g.second));
    }

    const bool flush = std::all_of(five.begin(), five.end(),
                                   [&](Card c) { return c.suit() == five[0].suit(); });

    bool straight = false;
    Rank straightHigh = Rank::Two;
    if (groups.size() == 5) {
        const int hi = groups.front().second;
        const int lo = groups.back().second;
        if (hi - lo == 4) {
            straight = true;
            straightHigh = static_cast<Rank>(hi);
        } else if (hi == static_cast<int>(Rank::Ace) && groups[1].second == static_cast<int>(Rank::Five)) {
            straight = true;  // A-5-4-3-2
            straightHigh = Rank::Five;
        }
    }

    if (straight && flush) {
        return HandRank::fromParts(HandCategory::StraightFlush, {straightHigh});
    }
    if (groups[0].first == 4) {
        return HandRank::fromParts(HandCategory::FourOfAKind, ordered);
    }
    if (groups[0].first == 3 && groups[1].first == 2) {
        return HandRank::fromParts(HandCategory::FullHouse, ordered);
    }
    if (flush) {
        return HandRank::fromParts(HandCategory::Flush, ordered);
    }
    if (straight) {
        return HandRank::fromParts(HandCategory::Straight, {straightHigh});
    }
    if (groups[0].first == 3) {
        return HandRank::fromParts(HandCategory::ThreeOfAKind, ordered);
    }
    if (groups[0].first == 2 && groups[1].first == 2) {
        return HandRank::fromParts(HandCategory::TwoPair, ordered);
    }
    if (groups[0].first == 2) {
        return HandRank::fromParts(HandCategory::OnePair, ordered);
    }
    return HandRank::fromParts(HandCategory::HighCard, ordered);
}

HandRank referenceEvaluate(std::span<const Card> cards) {
    const std::size_t n = cards.size();
    if (n < 5 || n > 7) {
        throw std::invalid_argument("referenceEvaluate needs 5 to 7 cards");
    }
    HandRank best;
    // Choose which (n - 5) cards to leave out.
    std::vector<bool> skip(n, false);
    std::fill(skip.end() - static_cast<std::ptrdiff_t>(n - 5), skip.end(), true);
    do {
        std::vector<Card> five;
        for (std::size_t i = 0; i < n; ++i) {
            if (!skip[i]) {
                five.push_back(cards[i]);
            }
        }
        best = std::max(best, referenceEvaluate5(five));
    } while (std::next_permutation(skip.begin(), skip.end()));
    return best;
}

}  // namespace poker::testing
