#pragma once

#include <compare>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>

#include "core/cards/card.h"
#include "core/cards/card_set.h"

namespace poker {

enum class HandCategory : std::uint8_t {
    HighCard,
    OnePair,
    TwoPair,
    ThreeOfAKind,
    Straight,
    Flush,
    FullHouse,
    FourOfAKind,
    StraightFlush
};

std::string_view toString(HandCategory category) noexcept;

// Strength of the best five-card hand. Larger is better; equal means a tie (split pot).
//
// Encoding: bits 20..23 hold the category, then five 4-bit rank slots (bits 16..19 down to
// 0..3) hold the ranks that decide ties, most significant first, unused slots zero:
//   StraightFlush, Straight: [high card]           (wheel A-2-3-4-5 has high card Five)
//   FourOfAKind:             [quad, kicker]
//   FullHouse:               [trips, pair]
//   Flush, HighCard:         [5 ranks, high to low]
//   ThreeOfAKind:            [trips, kicker, kicker]
//   TwoPair:                 [high pair, low pair, kicker]
//   OnePair:                 [pair, kicker, kicker, kicker]
class HandRank {
public:
    constexpr HandRank() noexcept = default;
    constexpr explicit HandRank(std::uint32_t value) noexcept : value_(value) {}

    // Builds a rank from its parts (up to five tie-break ranks, most significant first).
    static constexpr HandRank fromParts(HandCategory category,
                                        std::initializer_list<Rank> ranks) noexcept {
        return fromParts(category, std::span<const Rank>(ranks.begin(), ranks.size()));
    }

    static constexpr HandRank fromParts(HandCategory category,
                                        std::span<const Rank> ranks) noexcept {
        std::uint32_t v = static_cast<std::uint32_t>(category);
        int slots = 0;
        for (const Rank r : ranks) {
            if (slots == 5) {
                break;
            }
            v = (v << 4) | static_cast<std::uint32_t>(r);
            ++slots;
        }
        for (; slots < 5; ++slots) {
            v <<= 4;
        }
        return HandRank(v);
    }

    constexpr HandCategory category() const noexcept {
        return static_cast<HandCategory>(value_ >> 20);
    }
    constexpr std::uint32_t value() const noexcept { return value_; }

    friend constexpr auto operator<=>(HandRank, HandRank) noexcept = default;

private:
    std::uint32_t value_ = 0;
};

// Best five-card hand from 5 to 7 distinct cards.
// Precondition: 5 <= cards.size() <= 7 (checked by assert in debug builds).
HandRank evaluate(CardSet cards) noexcept;

// Same as above. Precondition: 5 to 7 cards, no duplicates (checked by assert in debug builds).
HandRank evaluate(std::span<const Card> cards) noexcept;

}  // namespace poker
