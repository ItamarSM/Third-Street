#include "core/equity/hand_evaluator.h"

#include <array>
#include <bit>
#include <cassert>

namespace poker {

namespace {

// Bit-mask evaluator. Each of the four suits gets a 13-bit mask of the ranks held in it;
// the rank multiplicities (pairs, trips, quads) come from AND/OR combinations of those
// masks, so no sorting or per-rank counting is needed.

using Mask = std::uint32_t;  // 13 bits used, bit r = Rank r

constexpr Mask kWheel = 0b1'0000'0000'1111;  // A, 5, 4, 3, 2

// kStraightHigh[mask] = high-card rank of the best straight in `mask`, or -1.
constexpr std::array<std::int8_t, 1 << kRankCount> kStraightHigh = [] {
    std::array<std::int8_t, 1 << kRankCount> table{};
    for (Mask m = 0; m < table.size(); ++m) {
        std::int8_t high = -1;
        for (int top = kRankCount - 1; top >= 4; --top) {
            const Mask window = Mask{0b11111} << (top - 4);
            if ((m & window) == window) {
                high = static_cast<std::int8_t>(top);
                break;
            }
        }
        if (high < 0 && (m & kWheel) == kWheel) {
            high = static_cast<std::int8_t>(Rank::Five);
        }
        table[m] = high;
    }
    return table;
}();

constexpr int highestBit(Mask m) noexcept { return 31 - std::countl_zero(m); }

constexpr std::uint32_t encode(HandCategory cat, std::uint32_t slots) noexcept {
    return (static_cast<std::uint32_t>(cat) << 20) | slots;
}

// Packs the `n` highest ranks of `m` into the top n 4-bit slots of a 5-slot field,
// starting at slot `first` (0 = most significant).
constexpr std::uint32_t topRanks(Mask m, int n, int first) noexcept {
    std::uint32_t out = 0;
    for (int i = 0; i < n && m != 0; ++i) {
        const int r = highestBit(m);
        m &= ~(Mask{1} << r);
        out |= static_cast<std::uint32_t>(r) << (4 * (4 - (first + i)));
    }
    return out;
}

constexpr std::uint32_t slot(int index, int rank) noexcept {
    return static_cast<std::uint32_t>(rank) << (4 * (4 - index));
}

std::uint32_t evaluateMasks(Mask c, Mask d, Mask h, Mask s) noexcept {
    // Flush: with at most 7 cards, at most one suit can hold five or more.
    for (const Mask suited : {c, d, h, s}) {
        if (std::popcount(suited) >= 5) {
            const int sfHigh = kStraightHigh[suited];
            if (sfHigh >= 0) {
                return encode(HandCategory::StraightFlush, slot(0, sfHigh));
            }
            return encode(HandCategory::Flush, topRanks(suited, 5, 0));
        }
    }

    const Mask ranks = c | d | h | s;
    const Mask quads = c & d & h & s;
    const Mask tripsPlus = (c & d & h) | (c & d & s) | (c & h & s) | (d & h & s);
    const Mask pairsPlus = (c & d) | (c & h) | (c & s) | (d & h) | (d & s) | (h & s);

    if (quads != 0) {
        const int q = highestBit(quads);
        const Mask rest = ranks & ~(Mask{1} << q);
        return encode(HandCategory::FourOfAKind, slot(0, q) | topRanks(rest, 1, 1));
    }

    if (tripsPlus != 0) {
        const int t = highestBit(tripsPlus);
        const Mask otherPairs = pairsPlus & ~(Mask{1} << t);  // includes a second set of trips
        if (otherPairs != 0) {
            return encode(HandCategory::FullHouse, slot(0, t) | slot(1, highestBit(otherPairs)));
        }
    }

    const int straightHigh = kStraightHigh[ranks];
    if (straightHigh >= 0) {
        return encode(HandCategory::Straight, slot(0, straightHigh));
    }

    if (tripsPlus != 0) {
        const int t = highestBit(tripsPlus);
        const Mask rest = ranks & ~(Mask{1} << t);
        return encode(HandCategory::ThreeOfAKind, slot(0, t) | topRanks(rest, 2, 1));
    }

    if (std::popcount(pairsPlus) >= 2) {
        const int p1 = highestBit(pairsPlus);
        const int p2 = highestBit(pairsPlus & ~(Mask{1} << p1));
        const Mask rest = ranks & ~(Mask{1} << p1) & ~(Mask{1} << p2);  // a third pair can kick
        return encode(HandCategory::TwoPair, slot(0, p1) | slot(1, p2) | topRanks(rest, 1, 2));
    }

    if (pairsPlus != 0) {
        const int p = highestBit(pairsPlus);
        const Mask rest = ranks & ~(Mask{1} << p);
        return encode(HandCategory::OnePair, slot(0, p) | topRanks(rest, 3, 1));
    }

    return encode(HandCategory::HighCard, topRanks(ranks, 5, 0));
}

}  // namespace

std::string_view toString(HandCategory category) noexcept {
    switch (category) {
        case HandCategory::HighCard: return "High card";
        case HandCategory::OnePair: return "One pair";
        case HandCategory::TwoPair: return "Two pair";
        case HandCategory::ThreeOfAKind: return "Three of a kind";
        case HandCategory::Straight: return "Straight";
        case HandCategory::Flush: return "Flush";
        case HandCategory::FullHouse: return "Full house";
        case HandCategory::FourOfAKind: return "Four of a kind";
        case HandCategory::StraightFlush: return "Straight flush";
    }
    return "Unknown";
}

HandRank evaluate(CardSet cards) noexcept {
    assert(cards.size() >= 5 && cards.size() <= 7);
    std::array<Mask, kSuitCount> suits{};
    for (std::uint64_t b = cards.bits(); b != 0; b &= b - 1) {
        const int index = std::countr_zero(b);
        suits[static_cast<std::size_t>(index % kSuitCount)] |= Mask{1} << (index / kSuitCount);
    }
    return HandRank(evaluateMasks(suits[0], suits[1], suits[2], suits[3]));
}

HandRank evaluate(std::span<const Card> cards) noexcept {
    const CardSet set(cards);
    assert(static_cast<std::size_t>(set.size()) == cards.size() && "duplicate cards");
    return evaluate(set);
}

}  // namespace poker
