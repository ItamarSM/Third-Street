#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace poker {

// Ranks in ascending order; the numeric value (0..12) is used directly by the evaluator.
enum class Rank : std::uint8_t {
    Two,
    Three,
    Four,
    Five,
    Six,
    Seven,
    Eight,
    Nine,
    Ten,
    Jack,
    Queen,
    King,
    Ace
};

enum class Suit : std::uint8_t { Clubs, Diamonds, Hearts, Spades };

inline constexpr int kRankCount = 13;
inline constexpr int kSuitCount = 4;
inline constexpr int kCardCount = 52;

// A single playing card, stored as index = rank * 4 + suit (0..51).
class Card {
public:
    constexpr Card(Rank rank, Suit suit) noexcept
        : index_(static_cast<std::uint8_t>(static_cast<int>(rank) * kSuitCount +
                                           static_cast<int>(suit))) {}

    // Precondition: 0 <= index < 52.
    static constexpr Card fromIndex(int index) noexcept {
        return Card(static_cast<Rank>(index / kSuitCount), static_cast<Suit>(index % kSuitCount));
    }

    constexpr Rank rank() const noexcept { return static_cast<Rank>(index_ / kSuitCount); }
    constexpr Suit suit() const noexcept { return static_cast<Suit>(index_ % kSuitCount); }
    constexpr int index() const noexcept { return index_; }

    friend constexpr auto operator<=>(Card, Card) noexcept = default;

private:
    std::uint8_t index_;
};

// Character forms: ranks "23456789TJQKA", suits "cdhs". Parsing is case-insensitive
// (so keyboard entry `a` then `h` works); printing is canonical, e.g. "Ah", "Td".
char toChar(Rank rank) noexcept;
char toChar(Suit suit) noexcept;
std::optional<Rank> parseRank(char c) noexcept;
std::optional<Suit> parseSuit(char c) noexcept;

std::string toString(Card card);
// Cards separated by single spaces, e.g. "Ah Kd".
std::string toString(std::span<const Card> cards);

// Parses exactly one card, e.g. "Ah" or "td". Returns nullopt on anything else.
std::optional<Card> parseCard(std::string_view text) noexcept;

// Parses a list such as "AhKd", "Ah Kd" or "Ah,Kd". Spaces and commas between cards are
// ignored. Does not reject duplicates. Returns nullopt if any card is malformed.
std::optional<std::vector<Card>> parseCards(std::string_view text);

}  // namespace poker
