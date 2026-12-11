#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>

#include "core/cards/card.h"
#include "core/cards/card_set.h"
#include "core/cards/deck.h"

using namespace poker;

TEST_CASE("card stores rank and suit", "[cards]") {
    const Card ah(Rank::Ace, Suit::Hearts);
    CHECK(ah.rank() == Rank::Ace);
    CHECK(ah.suit() == Suit::Hearts);
    CHECK(Card::fromIndex(ah.index()) == ah);
    CHECK(Card(Rank::Two, Suit::Clubs).index() == 0);
    CHECK(Card(Rank::Ace, Suit::Spades).index() == 51);
}

TEST_CASE("cards print in canonical form", "[cards]") {
    CHECK(toString(Card(Rank::Ace, Suit::Hearts)) == "Ah");
    CHECK(toString(Card(Rank::Ten, Suit::Diamonds)) == "Td");
    CHECK(toString(Card(Rank::Two, Suit::Clubs)) == "2c");
    CHECK(toString(Card(Rank::King, Suit::Spades)) == "Ks");
}

TEST_CASE("every card round-trips through text", "[cards]") {
    std::set<std::string> seen;
    for (int i = 0; i < kCardCount; ++i) {
        const Card c = Card::fromIndex(i);
        const std::string text = toString(c);
        seen.insert(text);
        const auto parsed = parseCard(text);
        REQUIRE(parsed.has_value());
        CHECK(*parsed == c);
    }
    CHECK(seen.size() == 52);
}

TEST_CASE("card parsing is case-insensitive for keyboard entry", "[cards]") {
    CHECK(parseCard("ah") == Card(Rank::Ace, Suit::Hearts));
    CHECK(parseCard("AH") == Card(Rank::Ace, Suit::Hearts));
    CHECK(parseCard("td") == Card(Rank::Ten, Suit::Diamonds));
    CHECK(parseRank('q') == Rank::Queen);
    CHECK(parseSuit('S') == Suit::Spades);
}

TEST_CASE("malformed cards are rejected", "[cards]") {
    for (const char* bad : {"", "A", "Ahh", "1h", "Ax", "hA", "10h", " A", "Xs"}) {
        INFO("input: '" << bad << "'");
        CHECK_FALSE(parseCard(bad).has_value());
    }
    CHECK_FALSE(parseRank('1').has_value());
    CHECK_FALSE(parseSuit('x').has_value());
}

TEST_CASE("card lists parse with or without separators", "[cards]") {
    const std::vector<Card> expected{Card(Rank::Ace, Suit::Hearts), Card(Rank::King, Suit::Diamonds)};
    CHECK(parseCards("AhKd") == expected);
    CHECK(parseCards("Ah Kd") == expected);
    CHECK(parseCards(" Ah, Kd ") == expected);
    CHECK(parseCards("") == std::vector<Card>{});
    CHECK_FALSE(parseCards("AhK").has_value());
    CHECK_FALSE(parseCards("Ah Kx").has_value());
    CHECK(toString(expected) == "Ah Kd");
}

TEST_CASE("card set tracks membership", "[cards]") {
    const Card ah(Rank::Ace, Suit::Hearts);
    const Card kd(Rank::King, Suit::Diamonds);
    CardSet s;
    CHECK(s.empty());
    CHECK(s.insert(ah));
    CHECK_FALSE(s.insert(ah));
    CHECK(s.contains(ah));
    CHECK_FALSE(s.contains(kd));
    CHECK(s.size() == 1);
    CHECK(s.erase(ah));
    CHECK_FALSE(s.erase(ah));
    CHECK(s.empty());

    const CardSet a{ah, kd};
    const CardSet b{kd};
    CHECK((a - b) == CardSet{ah});
    CHECK((a & b) == b);
    CHECK((CardSet{ah} | b) == a);
    CHECK(CardSet::all().size() == 52);
    CHECK(a.toVector() == std::vector<Card>{kd, ah});  // ascending index order
}

TEST_CASE("deck starts full and removes known cards", "[cards]") {
    Deck deck;
    CHECK(deck.size() == 52);
    const auto all = deck.cards();
    CHECK(std::set<Card>(all.begin(), all.end()).size() == 52);

    const Card ah(Rank::Ace, Suit::Hearts);
    CHECK(deck.remove(ah));
    CHECK_FALSE(deck.remove(ah));
    CHECK_FALSE(deck.contains(ah));
    CHECK(deck.size() == 51);

    deck.reset();
    CHECK(deck.size() == 52);

    const Deck withDead(CardSet{ah, Card(Rank::Ace, Suit::Spades)});
    CHECK(withDead.size() == 50);
    CHECK_FALSE(withDead.contains(ah));
}
