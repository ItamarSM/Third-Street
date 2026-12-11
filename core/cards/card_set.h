#pragma once

#include <bit>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

#include "core/cards/card.h"

namespace poker {

// A set of distinct cards as a 52-bit mask (bit i = Card::fromIndex(i)).
class CardSet {
public:
    constexpr CardSet() noexcept = default;
    constexpr explicit CardSet(std::uint64_t bits) noexcept : bits_(bits & kAllBits) {}
    constexpr CardSet(std::initializer_list<Card> cards) noexcept {
        for (const Card c : cards) {
            insert(c);
        }
    }
    explicit CardSet(std::span<const Card> cards) noexcept {
        for (const Card c : cards) {
            insert(c);
        }
    }

    static constexpr CardSet all() noexcept { return CardSet(kAllBits); }

    constexpr bool contains(Card c) const noexcept { return (bits_ & bit(c)) != 0; }
    // Returns true if the card was not already in the set.
    constexpr bool insert(Card c) noexcept {
        const bool added = !contains(c);
        bits_ |= bit(c);
        return added;
    }
    // Returns true if the card was in the set.
    constexpr bool erase(Card c) noexcept {
        const bool removed = contains(c);
        bits_ &= ~bit(c);
        return removed;
    }

    constexpr int size() const noexcept { return std::popcount(bits_); }
    constexpr bool empty() const noexcept { return bits_ == 0; }
    constexpr std::uint64_t bits() const noexcept { return bits_; }

    // Calls f(Card) for each card in ascending index order.
    template <class F>
    constexpr void forEach(F&& f) const {
        for (std::uint64_t b = bits_; b != 0; b &= b - 1) {
            f(Card::fromIndex(std::countr_zero(b)));
        }
    }

    std::vector<Card> toVector() const {
        std::vector<Card> out;
        out.reserve(static_cast<std::size_t>(size()));
        forEach([&](Card c) { out.push_back(c); });
        return out;
    }

    friend constexpr CardSet operator|(CardSet a, CardSet b) noexcept {
        return CardSet(a.bits_ | b.bits_);
    }
    friend constexpr CardSet operator&(CardSet a, CardSet b) noexcept {
        return CardSet(a.bits_ & b.bits_);
    }
    friend constexpr CardSet operator-(CardSet a, CardSet b) noexcept {
        return CardSet(a.bits_ & ~b.bits_);
    }
    friend constexpr bool operator==(CardSet, CardSet) noexcept = default;

private:
    static constexpr std::uint64_t kAllBits = (std::uint64_t{1} << kCardCount) - 1;
    static constexpr std::uint64_t bit(Card c) noexcept { return std::uint64_t{1} << c.index(); }

    std::uint64_t bits_ = 0;
};

}  // namespace poker
