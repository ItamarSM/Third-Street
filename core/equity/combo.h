#pragma once

#include <array>
#include <cstdint>

#include "core/cards/card.h"
#include "core/cards/card_set.h"

namespace poker {

// The 1,326 two-card hands (C(52,2)). Combo i holds cards with indexes hi > lo where
// i = hi * (hi - 1) / 2 + lo, so the order of the two cards does not matter.
inline constexpr int kComboCount = 1326;

constexpr int comboIndex(Card a, Card b) noexcept {
    int hi = a.index();
    int lo = b.index();
    if (hi < lo) {
        const int t = hi;
        hi = lo;
        lo = t;
    }
    return hi * (hi - 1) / 2 + lo;
}

namespace detail {
struct ComboCards {
    std::uint8_t hi;
    std::uint8_t lo;
};
inline constexpr std::array<ComboCards, kComboCount> kCombos = [] {
    std::array<ComboCards, kComboCount> table{};
    for (int hi = 1; hi < kCardCount; ++hi) {
        for (int lo = 0; lo < hi; ++lo) {
            table[static_cast<std::size_t>(hi * (hi - 1) / 2 + lo)] =
                ComboCards{static_cast<std::uint8_t>(hi), static_cast<std::uint8_t>(lo)};
        }
    }
    return table;
}();
}  // namespace detail

// The higher-index card of combo i (precondition: 0 <= i < 1326).
constexpr Card comboHigh(int i) noexcept {
    return Card::fromIndex(detail::kCombos[static_cast<std::size_t>(i)].hi);
}
constexpr Card comboLow(int i) noexcept {
    return Card::fromIndex(detail::kCombos[static_cast<std::size_t>(i)].lo);
}
constexpr CardSet comboCards(int i) noexcept { return CardSet{comboHigh(i), comboLow(i)}; }

}  // namespace poker
