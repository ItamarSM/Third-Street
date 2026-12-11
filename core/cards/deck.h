#pragma once

#include <vector>

#include "core/cards/card_set.h"

namespace poker {

// The cards still available to be dealt. Starts full; known cards (hero's, the board,
// shown hands) are removed. Random dealing arrives with the equity module, which passes
// in a seeded generator.
class Deck {
public:
    Deck() noexcept : remaining_(CardSet::all()) {}
    explicit Deck(CardSet dead) noexcept : remaining_(CardSet::all() - dead) {}

    // Returns true if the card was still in the deck.
    bool remove(Card c) noexcept { return remaining_.erase(c); }
    void reset() noexcept { remaining_ = CardSet::all(); }

    bool contains(Card c) const noexcept { return remaining_.contains(c); }
    int size() const noexcept { return remaining_.size(); }
    CardSet remaining() const noexcept { return remaining_; }
    std::vector<Card> cards() const { return remaining_.toVector(); }

private:
    CardSet remaining_;
};

}  // namespace poker
