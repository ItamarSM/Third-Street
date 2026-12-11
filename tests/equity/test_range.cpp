#include <catch2/catch_test_macros.hpp>

#include "../state/golden.h"
#include "core/equity/combo.h"
#include "core/equity/range.h"

using namespace poker;
using poker::testing::card;

namespace {

Range parsed(const char* text) {
    const RangeParseResult r = Range::parse(text);
    INFO("range '" << text << "': " << r.error);
    REQUIRE(r.range.has_value());
    return *r.range;
}

std::string parseError(const char* text) {
    const RangeParseResult r = Range::parse(text);
    REQUIRE_FALSE(r.range.has_value());
    return r.error;
}

}  // namespace

TEST_CASE("combo indexes cover all 1,326 two-card hands once", "[equity][range]") {
    std::vector<int> seen(kComboCount, 0);
    for (int a = 0; a < 52; ++a) {
        for (int b = 0; b < 52; ++b) {
            if (a == b) continue;
            const int i = comboIndex(Card::fromIndex(a), Card::fromIndex(b));
            REQUIRE(i >= 0);
            REQUIRE(i < kComboCount);
            CHECK(i == comboIndex(Card::fromIndex(b), Card::fromIndex(a)));
            if (a > b) ++seen[static_cast<std::size_t>(i)];
            CHECK(comboCards(i) == (CardSet{Card::fromIndex(a), Card::fromIndex(b)}));
        }
    }
    CHECK(std::count(seen.begin(), seen.end(), 1) == kComboCount);
}

TEST_CASE("range text: hand classes, spans, plus and random", "[equity][range]") {
    CHECK(parsed("AA").comboCount() == 6);
    CHECK(parsed("AKs").comboCount() == 4);
    CHECK(parsed("AKo").comboCount() == 12);
    CHECK(parsed("AK").comboCount() == 16);
    CHECK(parsed("KA").comboCount() == 16);  // order of ranks does not matter
    CHECK(parsed("QQ+").comboCount() == 18);
    CHECK(parsed("22+").comboCount() == 78);
    CHECK(parsed("ATs+").comboCount() == 16);  // ATs AJs AQs AKs
    CHECK(parsed("ATo+").comboCount() == 48);
    CHECK(parsed("A2s-A5s").comboCount() == 16);
    CHECK(parsed("A5s-A2s") == parsed("A2s-A5s"));
    CHECK(parsed("22-55").comboCount() == 24);
    CHECK(parsed("T9s").comboCount() == 4);
    CHECK(parsed("AhKh").comboCount() == 1);
    CHECK(parsed("AhKh").weight(card("Kh"), card("Ah")) == 1.0);
    CHECK(parsed("random") == Range::random());
    CHECK(parsed("RANDOM").comboCount() == kComboCount);
    CHECK(parsed("qq, aks").comboCount() == 10);  // case-insensitive, spaces allowed
    CHECK(parsed("AA,KK,").comboCount() == 12);    // trailing comma
    CHECK(parsed("QQ+,AKs") == parsed("AKs,AA,KK,QQ"));
}

TEST_CASE("range text: weights, and later items override earlier ones", "[equity][range]") {
    const Range r = parsed("QQ:0.5, AKs");
    CHECK(r.weight(card("Qh"), card("Qd")) == 0.5);
    CHECK(r.weight(card("Ah"), card("Kh")) == 1.0);
    CHECK(r.totalWeight() == 6 * 0.5 + 4);
    CHECK(parsed("random:0.25").totalWeight() == kComboCount * 0.25);
    CHECK(parsed("random, AA:0").comboCount() == kComboCount - 6);
    CHECK(parsed("AA:.75").weight(card("As"), card("Ad")) == 0.75);
    CHECK(parsed("AA:1").weight(card("As"), card("Ad")) == 1.0);
    CHECK(parsed("AA:0.1").weight(card("As"), card("Ad")) == 0.1);
    CHECK(parsed("AA:1.0").weight(card("As"), card("Ad")) == 1.0);
    CHECK_FALSE(Range::parse("AA:1.01").range.has_value());
    CHECK_FALSE(Range::parse("AA:0.5.5").range.has_value());
}

TEST_CASE("range text: invalid input is rejected with a reason", "[equity][range]") {
    CHECK(parseError("") == "the range text is empty");
    CHECK(parseError("AAA") == "'AAA' is not a hand, a combo or 'random'");
    CHECK(parseError("AAs") == "'AAs' is not a hand, a combo or 'random'");
    CHECK(parseError("QQ:1.5") == "'QQ:1.5': the weight must be a number from 0 to 1");
    CHECK(parseError("QQ:abc") == "'QQ:abc': the weight must be a number from 0 to 1");
    CHECK(parseError("QQ:") == "'QQ:': the weight must be a number from 0 to 1");
    CHECK(parseError("AKs-KQs") == "'AKs-KQs': a span needs two pairs, or the same top card and suitedness");
    CHECK(parseError("AhAh") == "'AhAh' uses the same card twice");
    CHECK(parseError("AA,,KK") == "empty item in range");
}

TEST_CASE("removing known cards", "[equity][range]") {
    Range r = parsed("AA, AKs");
    r.removeCards(CardSet{card("Ah")});
    CHECK(r.comboCount() == 3 + 3);
    CHECK(r.weight(card("Ah"), card("Ad")) == 0.0);
    CHECK(Range::random().without(CardSet{card("Ah"), card("Kd")}).comboCount() == 1225);
    CHECK(Range::single(card("Ah"), card("Ah")).empty());
}
