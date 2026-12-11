#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <vector>

#include "core/cards/card.h"
#include "core/equity/hand_evaluator.h"
#include "reference_evaluator.h"

using namespace poker;
using poker::testing::referenceEvaluate;
using poker::testing::referenceEvaluate5;

namespace {

HandRank eval(const char* text) {
    const auto cards = parseCards(text);
    REQUIRE(cards.has_value());
    const HandRank fast = evaluate(*cards);
    CHECK(fast == referenceEvaluate(*cards));
    return fast;
}

}  // namespace

TEST_CASE("every hand category is recognised", "[evaluator]") {
    using C = HandCategory;
    CHECK(eval("As Ks Qs Js Ts 2c 3d").category() == C::StraightFlush);
    CHECK(eval("9h 9d 9s 9c Kd 2c 3d").category() == C::FourOfAKind);
    CHECK(eval("9h 9d 9s Kc Kd 2c 3d").category() == C::FullHouse);
    CHECK(eval("2h 7h 9h Jh Kh Ac 3d").category() == C::Flush);
    CHECK(eval("5c 6d 7h 8s 9c Kd 2h").category() == C::Straight);
    CHECK(eval("9h 9d 9s Kc Qd 2c 3d").category() == C::ThreeOfAKind);
    CHECK(eval("9h 9d Ks Kc Qd 2c 3d").category() == C::TwoPair);
    CHECK(eval("9h 9d As Kc Qd 2c 3d").category() == C::OnePair);
    CHECK(eval("9h Jd As Kc 7d 2c 3d").category() == C::HighCard);
}

TEST_CASE("categories rank in poker order", "[evaluator]") {
    const std::vector<HandRank> ascending{
        eval("9h Jd As Kc 7d 2c 3d"),  // high card
        eval("2h 2d 3s 4c 6d 8c 9d"),  // lowest pair beats ace-high
        eval("2h 2d 3s 3c 5d 6c 7d"),  // two pair
        eval("2h 2d 2s 4c 5d 7c 8d"),  // trips
        eval("Ah 2d 3s 4c 5d 9c Td"),  // wheel straight beats trips
        eval("2h 3h 4h 5h 7h 9c Td"),  // lowest flush beats straight
        eval("2h 2d 2s 3c 3d 9c Td"),  // full house
        eval("2h 2d 2s 2c 3d 4c 5d"),  // quads
        eval("Ah 2h 3h 4h 5h 9c Td"),  // steel wheel
    };
    for (std::size_t i = 1; i < ascending.size(); ++i) {
        INFO("index " << i);
        CHECK(ascending[i - 1] < ascending[i]);
        CHECK(static_cast<int>(ascending[i - 1].category()) + 1 ==
              static_cast<int>(ascending[i].category()));
    }
}

TEST_CASE("exact hand values", "[evaluator]") {
    using C = HandCategory;
    using R = Rank;
    CHECK(eval("As Ks Qs Js Ts 9s 8s") == HandRank::fromParts(C::StraightFlush, {R::Ace}));
    CHECK(eval("9h 9d 9s 9c Kd Kc Ks") == HandRank::fromParts(C::FourOfAKind, {R::Nine, R::King}));
    CHECK(eval("9h 9d 9s Kc Kd Ks 2d") == HandRank::fromParts(C::FullHouse, {R::King, R::Nine}));
    CHECK(eval("2h 7h 9h Jh Kh Ah 3h") ==
          HandRank::fromParts(C::Flush, {R::Ace, R::King, R::Jack, R::Nine, R::Seven}));
    CHECK(eval("9h 9d Ks Kc 4d 4c 3d") ==
          HandRank::fromParts(C::TwoPair, {R::King, R::Nine, R::Four}));
    CHECK(eval("9h 9d Ks Kc 4d 4c Qd") ==
          HandRank::fromParts(C::TwoPair, {R::King, R::Nine, R::Queen}));
}

TEST_CASE("kickers decide hands of the same category", "[evaluator]") {
    // Same pair, better kicker.
    CHECK(eval("Ah Ad Ks 7c 5d 3c 2d") > eval("Ah Ad Qs 7c 5d 3c 2d"));
    // Same pair and top kickers, third kicker decides.
    CHECK(eval("Ah Ad Ks Qc 9d 3c 2d") > eval("Ah Ad Ks Qc 8d 3c 2d"));
    // Two pair: same pairs, kicker decides.
    CHECK(eval("Kh Kd 9s 9c Ad 3c 2d") > eval("Kh Kd 9s 9c Qd 3c 2d"));
    // Quads kicker.
    CHECK(eval("9h 9d 9s 9c Ad 3c 2d") > eval("9h 9d 9s 9c Kd 3c 2d"));
    // Flush is decided by the fifth card.
    CHECK(eval("Ah Kh Qh Jh 9h 2c 3d") > eval("Ah Kh Qh Jh 8h 2c 3d"));
    // Full house: trips first, then pair.
    CHECK(eval("3h 3d 3s Ac Ad 7c 8d") < eval("4h 4d 4s 2c 2d 7c 8d"));
    // Only the best five cards count: a sixth or seventh kicker does not.
    CHECK(eval("Ah Ad Ks Qc Jd 3c 2d") == eval("Ah Ad Ks Qc Jd 4c 2s"));
}

TEST_CASE("ties: identical best five cards split", "[evaluator]") {
    // Board plays: a royal flush on the board.
    CHECK(eval("Ts Js Qs Ks As 2c 3d") == eval("Ts Js Qs Ks As 4h 5h"));
    // Same straight, different suits.
    CHECK(eval("5c 6d 7h 8s 9c 2d 2h") == eval("5h 6h 7d 8c 9s Kd Qh"));
    // Same two pair and kicker from different suits.
    CHECK(eval("Kh Kd 9s 9c Ad 3c 2d") == eval("Ks Kc 9h 9d Ah 4c 2s"));
}

TEST_CASE("wheel straight A-2-3-4-5 is the lowest straight", "[evaluator]") {
    const HandRank wheel = eval("Ah 2d 3s 4c 5d 9c Kd");
    CHECK(wheel == HandRank::fromParts(HandCategory::Straight, {Rank::Five}));
    CHECK(wheel < eval("2h 3d 4s 5c 6d 9c Kd"));
    CHECK(wheel > eval("Ah Ad As Kc Qd 9c 2d"));  // still beats trips
    // A six-high straight is preferred over the wheel when both are present.
    CHECK(eval("Ah 2d 3s 4c 5d 6c Kd") == HandRank::fromParts(HandCategory::Straight, {Rank::Six}));
    // Ace-high straight.
    CHECK(eval("Ah Kd Qs Jc Td 2c 3d") == HandRank::fromParts(HandCategory::Straight, {Rank::Ace}));
    // No wrap-around: Q-K-A-2-3 is not a straight.
    CHECK(eval("Qh Kd As 2c 3d 7c 8d").category() == HandCategory::HighCard);
    // Steel wheel.
    CHECK(eval("Ah 2h 3h 4h 5h Kd Qd") ==
          HandRank::fromParts(HandCategory::StraightFlush, {Rank::Five}));
}

TEST_CASE("seven-card hands use the best five", "[evaluator]") {
    using C = HandCategory;
    // Flush and straight both present: flush wins.
    CHECK(eval("5h 6h 7h 8s 9c Kh 2h").category() == C::Flush);
    // Two sets of trips make a full house, the higher trips on top.
    CHECK(eval("9h 9d 9s 4c 4d 4s Ad") ==
          HandRank::fromParts(C::FullHouse, {Rank::Nine, Rank::Four}));
    // Trips plus two pairs: highest pair completes the boat.
    CHECK(eval("9h 9d 9s 4c 4d Ks Kd") ==
          HandRank::fromParts(C::FullHouse, {Rank::Nine, Rank::King}));
    // Flush with six suited cards uses the top five.
    CHECK(eval("2h 4h 6h 8h Th Qh As") ==
          HandRank::fromParts(C::Flush, {Rank::Queen, Rank::Ten, Rank::Eight, Rank::Six, Rank::Four}));
    // Straight flush beats a higher plain straight in the same seven cards.
    CHECK(eval("5h 6h 7h 8h 9h Td Jc") == HandRank::fromParts(C::StraightFlush, {Rank::Nine}));
}

TEST_CASE("five- and six-card inputs work", "[evaluator]") {
    CHECK(eval("Ah Kh Qh Jh Th").category() == HandCategory::StraightFlush);
    CHECK(eval("2c 3d 4h 5s 7c").category() == HandCategory::HighCard);
    CHECK(eval("2c 2d 4h 4s 7c 7d") ==
          HandRank::fromParts(HandCategory::TwoPair, {Rank::Seven, Rank::Four, Rank::Two}));
}

TEST_CASE("all 2,598,960 five-card hands: category counts and distinct values",
          "[evaluator][exhaustive]") {
    // Standard combinatorial counts for 5-card poker hands out of C(52,5).
    const std::map<HandCategory, int> expected{
        {HandCategory::StraightFlush, 40},    {HandCategory::FourOfAKind, 624},
        {HandCategory::FullHouse, 3'744},     {HandCategory::Flush, 5'108},
        {HandCategory::Straight, 10'200},     {HandCategory::ThreeOfAKind, 54'912},
        {HandCategory::TwoPair, 123'552},     {HandCategory::OnePair, 1'098'240},
        {HandCategory::HighCard, 1'302'540},
    };

    std::map<HandCategory, int> counts;
    std::set<std::uint32_t> distinct;
    int mismatches = 0;
    std::array<Card, 5> hand{Card::fromIndex(0), Card::fromIndex(0), Card::fromIndex(0),
                             Card::fromIndex(0), Card::fromIndex(0)};
    for (int a = 0; a < 52; ++a)
        for (int b = a + 1; b < 52; ++b)
            for (int c = b + 1; c < 52; ++c)
                for (int d = c + 1; d < 52; ++d)
                    for (int e = d + 1; e < 52; ++e) {
                        hand = {Card::fromIndex(a), Card::fromIndex(b), Card::fromIndex(c),
                                Card::fromIndex(d), Card::fromIndex(e)};
                        const HandRank r = evaluate(hand);
                        if (r != referenceEvaluate5(hand)) {
                            ++mismatches;
                        }
                        ++counts[r.category()];
                        distinct.insert(r.value());
                    }

    CHECK(mismatches == 0);
    CHECK(counts == expected);
    // 7,462 distinct 5-card hand values (equivalence classes) exist in standard poker.
    CHECK(distinct.size() == 7'462);
}

TEST_CASE("fast evaluator agrees with the reference on 1,000,000 random 7-card hands",
          "[evaluator][random]") {
    constexpr int kHands = 1'000'000;
    std::mt19937_64 rng(20261211);  // fixed seed: failures are reproducible

    std::vector<Card> deck = CardSet::all().toVector();

    int mismatches = 0;
    std::map<HandCategory, int> seen;
    for (int n = 0; n < kHands; ++n) {
        // Partial Fisher-Yates: the first 7 entries become a uniform random 7-card hand.
        for (std::size_t i = 0; i < 7; ++i) {
            const std::size_t j = i + static_cast<std::size_t>(rng() % (52 - i));
            std::swap(deck[i], deck[j]);
        }
        const std::span<const Card> hand(deck.data(), 7);
        const HandRank fast = evaluate(hand);
        const HandRank slow = referenceEvaluate(hand);
        if (fast != slow) {
            if (++mismatches <= 5) {
                UNSCOPED_INFO("mismatch on " << toString(hand) << ": fast " << fast.value()
                                             << " vs reference " << slow.value());
            }
        }
        ++seen[fast.category()];
    }
    CHECK(mismatches == 0);
    // Every category should appear in a million random hands (straight flush ~0.03%).
    CHECK(seen.size() == 9);
}

// Not run by default. Run with: ./build/tests/poker_tests "[.benchmark]"
TEST_CASE("evaluator throughput", "[.benchmark]") {
    constexpr int kHands = 10'000'000;
    std::mt19937_64 rng(1);
    std::vector<CardSet> hands;
    hands.reserve(1 << 16);
    for (int n = 0; n < (1 << 16); ++n) {
        CardSet s;
        while (s.size() < 7) {
            s.insert(Card::fromIndex(static_cast<int>(rng() % 52)));
        }
        hands.push_back(s);
    }
    std::uint64_t checksum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int n = 0; n < kHands; ++n) {
        checksum += evaluate(hands[static_cast<std::size_t>(n) & 0xFFFF]).value();
    }
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
    WARN("evaluated " << kHands << " 7-card hands in " << elapsed.count() << " s ("
                      << (elapsed.count() / kHands * 1e9) << " ns per hand), checksum "
                      << checksum);
    CHECK(checksum != 0);
}
