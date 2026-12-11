// M4 equity tests. Only one outside figure is used: AA against KK preflop is about 82% to 18%
// (from CLAUDE.md). Everything else is checked against the slow reference in
// reference_equity.cpp, against counted outs, or against symmetry.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <cmath>
#include <numeric>

#include "../state/golden.h"
#include "core/equity/equity.h"
#include "reference_equity.h"

using namespace poker;
using poker::testing::card;
using poker::testing::referenceEquity;

namespace {

std::array<Card, 2> hand(const char* text) {
    const auto c = parseCards(text);
    REQUIRE(c.has_value());
    REQUIRE(c->size() == 2);
    return {(*c)[0], (*c)[1]};
}

std::vector<Card> cards(const char* text) {
    const auto c = parseCards(text);
    REQUIRE(c.has_value());
    return *c;
}

Range range(const char* text) {
    const auto r = Range::parse(text);
    REQUIRE(r.range.has_value());
    return *r.range;
}

EquityResult equity(const char* hero, std::vector<Range> opponents, const char* board,
                    EquityOptions options = {}, std::uint64_t seed = 1, const char* dead = "") {
    Rng rng(seed);
    return computeEquity(hand(hero), opponents, cards(board), CardSet(cards(dead)), options, rng);
}

double sum(const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), 0.0); }

constexpr EquityOptions kExact{.method = EquityMethod::Exact};
constexpr EquityOptions kMonteCarlo{.method = EquityMethod::MonteCarlo, .samples = 200'000};

}  // namespace

TEST_CASE("AA against KK preflop is about 82% to 18%, over all 1,712,304 boards",
          "[equity]") {
    const EquityResult r = equity("AsAh", {range("KdKc")}, "");
    CHECK(r.exact);  // Auto picks exact: 2 players x 1,712,304 boards is under the limit
    CHECK(r.trials == 1'712'304);
    CHECK(r.exactWork == 2 * 1'712'304ull);
    CHECK(r.equity[0] > 0.81);
    CHECK(r.equity[0] < 0.83);
    CHECK(std::abs(sum(r.equity) - 1.0) < 1e-12);
    CHECK(std::abs(r.win + r.tie - r.equity[0]) < 1e-12);

    const EquityResult mc = equity("AsAh", {range("KdKc")}, "", kMonteCarlo, 7);
    CHECK_FALSE(mc.exact);
    CHECK(mc.trials == 200'000);
    CHECK(std::abs(mc.equity[0] - r.equity[0]) < 4 * mc.standardError);
}

TEST_CASE("exact heads-up preflop enumerates every board", "[equity]") {
    for (const auto& [hero, villain] : {std::pair{"AhKh", "QsQd"}, std::pair{"7c2d", "AsAd"},
                                        std::pair{"JsTs", "AdKc"}, std::pair{"5h5d", "5s5c"}}) {
        INFO(hero << " vs " << villain);
        const EquityResult r = equity(hero, {range(villain)}, "", kExact);
        CHECK(r.trials == 1'712'304);
        CHECK(std::abs(sum(r.equity) - 1.0) < 1e-12);
        const EquityResult mc = equity(hero, {range(villain)}, "", kMonteCarlo, 11);
        CHECK(std::abs(mc.equity[0] - r.equity[0]) < 4 * mc.standardError + 1e-9);
    }
    // Two pairs of fives split every board that does not make a flush or straight flush for
    // one of them; hero's share from splits is half of each split board.
    CHECK(equity("5h5d", {range("5s5c")}, "", kExact).tie / 0.5 > 0.9);
}

TEST_CASE("counted outs on the turn: a flush draw against a set", "[equity]") {
    // Hero AhKh on 2h 7h Tc 3s against TsTd (a set of tens). 44 rivers are left. Hero wins only
    // with a heart that does not pair the board: 4h 5h 6h 8h 9h Jh Qh = 7. The 3h gives the set
    // a full house and the Th gives it four of a kind; nothing else helps hero.
    const EquityResult r = equity("AhKh", {range("TsTd")}, "2h 7h Tc 3s");
    CHECK(r.exact);
    CHECK(r.trials == 44);
    CHECK(r.equity[0] == 7.0 / 44.0);
    CHECK(r.tie == 0.0);
}

TEST_CASE("river results are fixed", "[equity]") {
    const EquityResult win = equity("AsAd", {range("KsKd")}, "2c 7d 9h Jc 3s");
    CHECK(win.equity == std::vector<double>{1.0, 0.0});
    CHECK(win.trials == 1);
    // Broadway on the board: both play the board and split.
    const EquityResult split = equity("2c3c", {range("4d5d")}, "As Kd Qc Jh Td");
    CHECK(split.equity == std::vector<double>{0.5, 0.5});
    CHECK(split.win == 0.0);
    CHECK(split.tie == 0.5);
}

TEST_CASE("exact equity matches the slow reference on random small spots", "[equity][reference]") {
    Rng rng(2026);
    struct Shape {
        int boardCards;
        int opponents;
        int maxCombos;  // per opponent, kept small so the slow reference stays quick
        int maxDead;
    };
    const Shape shapes[] = {{5, 1, 40, 3}, {5, 2, 12, 2}, {5, 3, 6, 2}, {4, 1, 20, 2},
                            {4, 2, 5, 1},  {3, 1, 3, 1},  {3, 2, 2, 0}};
    const double weights[] = {1.0, 0.5, 0.25, 0.75};
    int spots = 0;
    for (const Shape& shape : shapes) {
        for (int n = 0; n < 25; ++n) {
            // Deal hero, board and dead cards from a shuffled deck.
            std::vector<Card> deck = CardSet::all().toVector();
            for (std::size_t i = 0; i < deck.size(); ++i) {
                std::swap(deck[i], deck[i + uniformBelow(rng, deck.size() - i)]);
            }
            std::size_t next = 0;
            const std::array<Card, 2> hero{deck[next], deck[next + 1]};
            next += 2;
            const std::vector<Card> board(deck.begin() + static_cast<long>(next),
                                          deck.begin() + static_cast<long>(next + shape.boardCards));
            next += static_cast<std::size_t>(shape.boardCards);
            const auto deadCount = static_cast<std::size_t>(uniformBelow(rng, shape.maxDead + 1));
            const std::vector<Card> dead(deck.begin() + static_cast<long>(next),
                                         deck.begin() + static_cast<long>(next + deadCount));
            CardSet known{hero[0], hero[1]};
            for (const Card c : board) known.insert(c);
            for (const Card c : dead) known.insert(c);

            // Random weighted ranges; some combos may clash with known cards or each other.
            std::vector<Range> opponents;
            for (int o = 0; o < shape.opponents; ++o) {
                Range r;
                const int count = 1 + static_cast<int>(uniformBelow(rng, shape.maxCombos));
                for (int k = 0; k < count; ++k) {
                    const int combo = static_cast<int>(uniformBelow(rng, kComboCount));
                    r.setWeight(combo, weights[uniformBelow(rng, 4)]);
                }
                if (r.without(known).empty()) {
                    r.setWeight(comboIndex(deck[40 + 2 * o], deck[41 + 2 * o]), 1.0);
                }
                opponents.push_back(r);
            }

            const auto ref = referenceEquity(hero, opponents, board, dead);
            if (ref.totalWeight == 0.0) {
                continue;  // every deal has two opponents sharing a card
            }
            INFO("hero " << toString(std::span<const Card>(hero)) << ", board " << toString(board)
                         << ", dead " << toString(dead) << ", opponents " << shape.opponents);
            Rng unused(0);
            const EquityResult r =
                computeEquity(hero, opponents, board, CardSet(dead), kExact, unused);
            REQUIRE(r.equity.size() == ref.equity.size());
            for (std::size_t p = 0; p < r.equity.size(); ++p) {
                CHECK(std::abs(r.equity[p] - ref.equity[p]) < 1e-9);
            }
            CHECK(r.trials == static_cast<std::uint64_t>(ref.cases));
            CHECK(std::abs(sum(r.equity) - 1.0) < 1e-12);

            // Monte Carlo agrees within 4 standard errors (plus 5/N for outcomes so rare that a
            // sample may miss them entirely and report no spread).
            Rng mcRng(static_cast<std::uint64_t>(spots) + 100);
            const EquityOptions mcOptions{.method = EquityMethod::MonteCarlo, .samples = 20'000};
            const EquityResult mc = computeEquity(hero, opponents, board, CardSet(dead), mcOptions, mcRng);
            CHECK(std::abs(mc.equity[0] - ref.equity[0]) < 4 * mc.standardError + 5.0 / 20'000);
            CHECK(std::abs(sum(mc.equity) - 1.0) < 1e-12);
            ++spots;
        }
    }
    CHECK(spots >= 150);
}

TEST_CASE("symmetry: identical hands get identical equity", "[equity]") {
    // Two opponents with the same range share equally.
    const Range same = range("QQ, JJ, AKo, T9s:0.5");
    const EquityResult r = equity("AhKh", {same, same}, "Qd 7c 2s 9h", kExact);
    CHECK(std::abs(r.equity[1] - r.equity[2]) < 1e-12);
    CHECK(std::abs(sum(r.equity) - 1.0) < 1e-12);

    // Hero's AhKh and AsKs face a suit-symmetric range the same way preflop.
    const EquityResult hearts = equity("AhKh", {range("QQ")}, "", kExact);
    const EquityResult spades = equity("AsKs", {range("QQ")}, "", kExact);
    CHECK(std::abs(hearts.equity[0] - spades.equity[0]) < 1e-12);

    // The same hand on both sides splits exactly in half.
    const EquityResult mirror = equity("AhKd", {range("AsKc")}, "Qh Jd 2c");
    CHECK(std::abs(mirror.equity[0] - mirror.equity[1]) < 1e-12);
}

TEST_CASE("Auto picks exact or Monte Carlo by the work, with a settable limit", "[equity]") {
    // 2 players x 1,081 opponent combos (C(47,2)) x 990 turn-river pairs (C(45,2)).
    const EquityResult wide = equity("AhKh", {Range::random()}, "Qh Jd 3c");
    CHECK(wide.exact);
    CHECK(wide.exactWork == 2ull * 1081 * 990);

    EquityOptions tight;
    tight.exactLimit = wide.exactWork - 1;
    tight.samples = 1000;
    const EquityResult sampled = equity("AhKh", {Range::random()}, "Qh Jd 3c", tight);
    CHECK_FALSE(sampled.exact);
    CHECK(sampled.trials == 1000);

    CHECK_FALSE(equity("AhKh", {Range::random()}, "", {.samples = 1000}).exact);  // preflop vs random
}

TEST_CASE("the same seed gives the same Monte Carlo result", "[equity]") {
    const std::vector<Range> opponents{range("22+, ATs+, KQo"), Range::random()};
    const EquityOptions options{.method = EquityMethod::MonteCarlo, .samples = 5000};
    const EquityResult a = equity("AhKh", opponents, "Qh Jd 3c", options, 42);
    const EquityResult b = equity("AhKh", opponents, "Qh Jd 3c", options, 42);
    const EquityResult c = equity("AhKh", opponents, "Qh Jd 3c", options, 43);
    CHECK(a.equity == b.equity);
    CHECK(a.standardError == b.standardError);
    CHECK(a.equity != c.equity);
}

TEST_CASE("dead cards are removed from boards and ranges", "[equity]") {
    // With all four remaining hearts dead, hero's flush draw has no outs left.
    const EquityResult r = equity("AhKh", {range("TsTd")}, "2h 7h Tc 3s", {}, 1, "4h 5h 6h 8h 9h Jh Qh");
    CHECK(r.trials == 37);
    CHECK(r.equity[0] == 0.0);
    // A dead card removes the opponent combos that use it.
    const EquityResult blocked = equity("2c2d", {range("AA")}, "", {}, 1, "As Ah");
    const EquityResult only = equity("2c2d", {range("AcAd")}, "", {}, 1, "As Ah");
    CHECK(blocked.exact);
    CHECK(blocked.equity == only.equity);
}

TEST_CASE("invalid equity input is rejected", "[equity]") {
    using Catch::Matchers::Equals;
    CHECK_THROWS_WITH(equity("AhAh", {range("KK")}, ""), Equals("Ah is used twice"));
    CHECK_THROWS_WITH(equity("AhKh", {range("KK")}, "Kh 2c 3d"), Equals("Kh is used twice"));
    CHECK_THROWS_WITH(equity("AhKh", {range("KK")}, "2c 3d"),
                      Equals("the board must have 0, 3, 4 or 5 cards"));
    CHECK_THROWS_WITH(equity("AhKh", {}, ""), Equals("equity needs 1 to 8 opponents"));
    CHECK_THROWS_WITH(equity("AhKh", std::vector<Range>(9, Range::random()), ""),
                      Equals("equity needs 1 to 8 opponents"));
    CHECK_THROWS_WITH(equity("AhKh", {range("AhKh")}, ""),
                      Equals("opponent 1's range has no hand left once known cards are removed"));
    CHECK_THROWS_WITH(equity("2c2d", {range("AsAh"), range("AsAd")}, "", kExact),
                      Equals("the ranges leave no deal where opponents hold different cards"));
    CHECK_THROWS_WITH(equity("2c2d", {range("AsAh"), range("AsAd")}, "", kMonteCarlo),
                      Equals("the ranges almost never leave opponents holding different cards"));
    CHECK_THROWS_WITH(equity("AhKh", {range("KK")}, "", {.method = EquityMethod::MonteCarlo, .samples = 0}),
                      Equals("Monte Carlo needs at least one sample"));
}

// Not run by default. Run with: ./build/tests/poker_tests "[.benchmark]"
TEST_CASE("equity query times", "[.benchmark]") {
    const auto time = [](const char* label, auto&& query) {
        const auto start = std::chrono::steady_clock::now();
        const EquityResult r = query();
        const std::chrono::duration<double, std::milli> ms = std::chrono::steady_clock::now() - start;
        WARN(label << ": " << ms.count() << " ms (" << (r.exact ? "exact" : "Monte Carlo") << ", "
                   << r.trials << " trials, hero equity " << r.equity[0] << ")");
    };
    time("heads-up preflop AsAh vs KdKc, all boards", [] {
        return equity("AsAh", {range("KdKc")}, "");
    });
    time("heads-up preflop AhKh vs random, 100k samples", [] {
        return equity("AhKh", {Range::random()}, "");
    });
    time("3-way flop, range vs two ranges, 100k samples", [] {
        return equity("AhKh", {range("22+, A2s+, KTs+, QTs+, JTs, ATo+, KJo+"), Range::random()},
                      "Qh Jd 3c");
    });
    time("heads-up turn vs random, exact", [] {
        return equity("AhKh", {Range::random()}, "Qh Jd 3c 7s");
    });
    time("heads-up flop vs random, exact", [] {
        return equity("AhKh", {Range::random()}, "Qh Jd 3c");
    });
}
