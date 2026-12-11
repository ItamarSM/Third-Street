#include "core/cards/card.h"

namespace poker {

namespace {

constexpr std::string_view kRankChars = "23456789TJQKA";
constexpr std::string_view kSuitChars = "cdhs";

char toUpper(char c) noexcept { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; }
char toLower(char c) noexcept { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

}  // namespace

char toChar(Rank rank) noexcept { return kRankChars[static_cast<std::size_t>(rank)]; }
char toChar(Suit suit) noexcept { return kSuitChars[static_cast<std::size_t>(suit)]; }

std::optional<Rank> parseRank(char c) noexcept {
    const auto pos = kRankChars.find(toUpper(c));
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    return static_cast<Rank>(pos);
}

std::optional<Suit> parseSuit(char c) noexcept {
    const auto pos = kSuitChars.find(toLower(c));
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    return static_cast<Suit>(pos);
}

std::string toString(Card card) { return {toChar(card.rank()), toChar(card.suit())}; }

std::string toString(std::span<const Card> cards) {
    std::string out;
    for (const Card card : cards) {
        if (!out.empty()) {
            out += ' ';
        }
        out += toString(card);
    }
    return out;
}

std::optional<Card> parseCard(std::string_view text) noexcept {
    if (text.size() != 2) {
        return std::nullopt;
    }
    const auto rank = parseRank(text[0]);
    const auto suit = parseSuit(text[1]);
    if (!rank || !suit) {
        return std::nullopt;
    }
    return Card(*rank, *suit);
}

std::optional<std::vector<Card>> parseCards(std::string_view text) {
    std::vector<Card> cards;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == ' ' || text[i] == ',') {
            ++i;
            continue;
        }
        if (i + 1 >= text.size()) {
            return std::nullopt;
        }
        const auto card = parseCard(text.substr(i, 2));
        if (!card) {
            return std::nullopt;
        }
        cards.push_back(*card);
        i += 2;
    }
    return cards;
}

}  // namespace poker
