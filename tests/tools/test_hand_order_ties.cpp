// Tie handling of tools/hand_order (tools/hand_order_ties.h).

#include <catch2/catch_test_macros.hpp>

#include "../../tools/hand_order_ties.h"

using namespace poker::tools;

TEST_CASE("tied neighbours are put in the fixed order and grouped", "[tools][hand_order]") {
    // By equity: K9o, QTo and A2s are within noise of each other; AA and 72o are clear.
    const std::vector<RankedClass> ranked{
        {"AA", 0.85}, {"K9o", 0.501}, {"QTo", 0.5009}, {"A2s", 0.5008}, {"72o", 0.35}};
    const TiedOrder t = orderWithTies(ranked, {false, true, true, false, false});
    // Fixed order: pairs, then suited, then offsuit, higher ranks first.
    CHECK(t.order == std::vector<std::string>{"AA", "A2s", "K9o", "QTo", "72o"});
    CHECK(t.group == std::vector<int>{-1, 0, 0, 0, -1});

    const TiedOrder none = orderWithTies(ranked, {false, false, false, false, false});
    CHECK(none.order == std::vector<std::string>{"AA", "K9o", "QTo", "A2s", "72o"});
    CHECK(none.group == std::vector<int>{-1, -1, -1, -1, -1});
}

TEST_CASE("verification accepts ties but not other swaps", "[tools][hand_order]") {
    const TiedOrder a{{"AA", "KK", "QQ", "JJ"}, {-1, 0, 0, -1}};  // KK and QQ tied in run a
    const TiedOrder swappedTie{{"AA", "QQ", "KK", "JJ"}, {-1, -1, -1, -1}};
    const TiedOrder swappedOther{{"KK", "AA", "QQ", "JJ"}, {-1, -1, -1, -1}};
    CHECK(sameOrderExceptTies(a, a));
    CHECK(sameOrderExceptTies(a, swappedTie));      // tied in run a only: accepted
    CHECK(sameOrderExceptTies(swappedTie, a));      // tied in run b only: accepted
    CHECK_FALSE(sameOrderExceptTies(a, swappedOther));  // AA and KK are not tied
    const TiedOrder different{{"AA", "KK", "QQ", "TT"}, {-1, -1, -1, -1}};
    CHECK_FALSE(sameOrderExceptTies(a, different));
}
