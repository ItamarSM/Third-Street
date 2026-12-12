// M5 strategy table tests: hand classes, history keys, the text loader and its errors, and
// lookups in the placeholder chart.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <map>

#include "../state/golden.h"
#include "core/equity/combo.h"
#include "core/state/replay.h"
#include "core/strategy/hand_class.h"
#include "core/strategy/history.h"
#include "core/strategy/strategy_table.h"

using namespace poker;
using namespace poker::testing;
using Catch::Matchers::Equals;

namespace {

const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};
const std::string kPlaceholderPath = std::string(POKER_DATA_DIR) + "/strategy/preflop_placeholder.strategy";

std::array<Card, 2> hand(const char* text) {
    const auto c = parseCards(text);
    REQUIRE(c.has_value());
    return {(*c)[0], (*c)[1]};
}

const std::string kHeader =
    "# PLACEHOLDER: test table\n"
    "format poker-strategy 1\n"
    "name test_placeholder\n"
    "version 3\n"
    "source placeholder\n"
    "buckets 0-30 30-60 60-150 150+\n";

std::unique_ptr<StrategyTable> parse(const std::string& text) {
    return parseTextStrategyTable(text, "test.strategy");
}

}  // namespace

TEST_CASE("hand classes: 169 classes covering all 1,326 combos", "[strategy]") {
    CHECK(allHandClasses().size() == 169);
    std::map<std::string, int> counts;
    for (int i = 0; i < kComboCount; ++i) {
        ++counts[handClass(comboHigh(i), comboLow(i))];
    }
    CHECK(counts.size() == 169);
    for (const auto& [cls, n] : counts) {
        INFO(cls);
        CHECK(isHandClass(cls));
        CHECK(n == (cls.size() == 2 ? 6 : cls[2] == 's' ? 4 : 12));
    }
    CHECK(handClass(card("Kh"), card("Ah")) == "AKs");
    CHECK(handClass(card("2c"), card("7d")) == "72o");
    CHECK(handClass(card("Td"), card("Ts")) == "TT");
    CHECK_FALSE(isHandClass("KAs"));
    CHECK_FALSE(isHandClass("AAs"));
    CHECK_FALSE(isHandClass("aks"));
}

TEST_CASE("preflop history keys", "[strategy][history]") {
    // Seats: 0 BTN, 1 SB, 2 BB, 3 UTG, 4 HJ, 5 CO.
    const TableState table = makeTable({100, 100, 100, 100, 100, 100}, 0, kOneTwo);
    const auto key = [&](std::vector<Event> events) { return preflopHistory(table, events); };
    const Event sb = PostBlind{1, 1};
    const Event bb = PostBlind{2, 2};

    CHECK(key({}) == "-");
    CHECK(key({sb, bb}) == "-");
    CHECK(key({sb, bb, Raise{3, 5}}) == "UTG:open");
    CHECK(key({sb, bb, Raise{3, 5}, Call{4}, Raise{5, 15}}) == "UTG:open HJ:call CO:3bet");
    CHECK(key({sb, bb, Raise{3, 5}, Raise{4, 12}, Raise{5, 30}, Raise{0, 70}, AllIn{1}}) ==
          "UTG:open HJ:3bet CO:4bet BTN:5bet SB:5bet");  // SB all-in to 100: a short raise
    CHECK(key({sb, bb, Call{3}, Raise{4, 8}}) == "UTG:limp HJ:open");
    CHECK(key({sb, bb, Fold{3}, Fold{4}, Raise{5, 5}}) == "CO:open");  // folds left out
    // The big blind's check closes preflop; checks are left out and the flop ends the key.
    CHECK(key({sb, bb, Call{3}, Fold{4}, Fold{5}, Fold{0}, Fold{1}, Check{2}, board("Ks 7d 2c"),
               Bet{2, 4}}) == "UTG:limp");
}

TEST_CASE("history keys: all-ins count by what they do", "[strategy][history]") {
    // The button has 7 chips: all-in to 7 over an open to 5 is a short raise, still a 3-bet.
    TableState table = makeTable({7, 100, 100, 100, 100, 100}, 0, kOneTwo);
    CHECK(preflopHistory(table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5},
                                                   Fold{4}, Fold{5}, AllIn{0}}) ==
          "UTG:open BTN:3bet");
    // With 4 chips it cannot raise an open to 5: the all-in is a call.
    table.seats[0].stack = 4;
    CHECK(preflopHistory(table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5},
                                                   Fold{4}, Fold{5}, AllIn{0}}) ==
          "UTG:open BTN:call");
}

TEST_CASE("history keys follow a corrected button and stop at an illegal event", "[strategy][history]") {
    const TableState table = makeTable({100, 100, 100, 100, 100, 100}, 0, kOneTwo);
    // With the button moved to seat 4, seat 1 is UTG.
    CHECK(preflopHistory(table, std::vector<Event>{SetButton{3}, PostBlind{4, 1}, PostBlind{5, 2},
                                                   Raise{0, 5}}) == "UTG:open");
    // Seat 6 calling out of turn is illegal: nothing after it counts.
    CHECK(preflopHistory(table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5},
                                                   Call{5}, Call{4}}) == "UTG:open");
    // Heads-up: the button limps.
    const TableState headsUp = makeTable({100, 100}, 0, kOneTwo);
    CHECK(preflopHistory(headsUp, std::vector<Event>{PostBlind{0, 1}, PostBlind{1, 2}, Call{0}}) ==
          "BTN:limp");
}

TEST_CASE("the placeholder chart loads and says it is a placeholder", "[strategy]") {
    const auto table = loadStrategyTable(kPlaceholderPath);
    const StrategyTableInfo& info = table->info();
    CHECK(info.name == "preflop_placeholder");
    CHECK(info.version == 1);
    CHECK(info.source == StrategySource::Placeholder);
    CHECK(toString(info.source) == "placeholder");
    CHECK(info.buckets.size() == 4);
    CHECK(table->spots().size() == 7);
}

TEST_CASE("a placeholder table always reports source placeholder", "[strategy]") {
    const auto table = loadStrategyTable(kPlaceholderPath);
    int lookups = 0;
    for (const SpotKey& spot : table->spots()) {
        for (int i = 0; i < kComboCount; ++i) {
            const SpotQuery q{spot.players, spot.position, 100.0, spot.history, {comboHigh(i), comboLow(i)}};
            const auto r = table->lookup(q);
            REQUIRE(r.has_value());  // every spot covers every hand through its '*' line
            CHECK(r->source == StrategySource::Placeholder);
            CHECK(r->tableName == "preflop_placeholder");
            ++lookups;
        }
    }
    CHECK(lookups == 7 * kComboCount);
}

TEST_CASE("placeholder lookups", "[strategy]") {
    const auto table = loadStrategyTable(kPlaceholderPath);
    const auto look = [&](int players, Position pos, double stack, const char* history, const char* cards) {
        return table->lookup({players, pos, stack, history, hand(cards)});
    };

    const auto aces = look(6, Position::UTG, 100, "-", "AhAd");
    REQUIRE(aces.has_value());
    CHECK(aces->actions == std::vector<ActionFrequency>{{StrategyAction::Raise, 2.5, 1.0}});
    CHECK(aces->handClass == "AA");
    CHECK(aces->spot == SpotKey{6, Position::UTG, "60-150", "-"});

    const auto trash = look(6, Position::UTG, 100, "-", "7c2d");
    REQUIRE(trash.has_value());
    CHECK(trash->actions == std::vector<ActionFrequency>{{StrategyAction::Fold, std::nullopt, 1.0}});

    const auto sb = look(6, Position::SB, 100, "-", "KsQs");
    REQUIRE(sb.has_value());
    CHECK(sb->actions == std::vector<ActionFrequency>{{StrategyAction::Raise, 3.0, 1.0}});

    const auto mixed = look(6, Position::BTN, 100, "UTG:open", "As5s");
    REQUIRE(mixed.has_value());
    CHECK(mixed->actions == std::vector<ActionFrequency>{{StrategyAction::Raise, 8.0, 0.5},
                                                         {StrategyAction::Fold, std::nullopt, 0.5}});
    const auto call = look(6, Position::BTN, 100, "UTG:open", "JhJd");
    REQUIRE(call.has_value());
    CHECK(call->actions == std::vector<ActionFrequency>{{StrategyAction::Call, std::nullopt, 1.0}});

    CHECK(look(2, Position::BTN, 100, "-", "AhKd").has_value());
    // Not in the table: other stacks, player counts, positions, histories.
    CHECK_FALSE(look(6, Position::UTG, 20, "-", "AhAd").has_value());
    CHECK_FALSE(look(6, Position::UTG, 200, "-", "AhAd").has_value());
    CHECK_FALSE(look(9, Position::UTG, 100, "-", "AhAd").has_value());
    CHECK_FALSE(look(6, Position::BB, 100, "-", "AhAd").has_value());
    CHECK_FALSE(look(6, Position::CO, 100, "UTG:open", "AhAd").has_value());
}

TEST_CASE("lookup from a real hand: history and position from the event log", "[strategy]") {
    const auto table = loadStrategyTable(kPlaceholderPath);
    const TableState start = makeTable({200, 200, 200, 200, 200, 200}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 5}, Fold{4}, Fold{5}};
    const HandState s = replay(start, events).state;
    REQUIRE(s.toAct == 0);
    const SpotQuery q{s.playersDealt, *s.seat(0).position, 100.0, preflopHistory(start, events),
                      hand("Ad5d")};
    const auto r = table->lookup(q);
    REQUIRE(r.has_value());
    CHECK(r->spot.history == "UTG:open");
    CHECK(r->actions.size() == 2);
}

TEST_CASE("stack buckets at their boundaries", "[strategy]") {
    const auto table = parse(kHeader + "spot 6 UTG 0-30 -\n* fold:1\n");
    const StrategyTableInfo& info = table->info();
    CHECK(bucketFor(info, 0.0) == "0-30");
    CHECK(bucketFor(info, 29.99) == "0-30");
    CHECK(bucketFor(info, 30.0) == "30-60");
    CHECK(bucketFor(info, 60.0) == "60-150");
    CHECK(bucketFor(info, 149.5) == "60-150");
    CHECK(bucketFor(info, 150.0) == "150+");
    CHECK(bucketFor(info, 10'000.0) == "150+");
    CHECK_FALSE(bucketFor(info, -1.0).has_value());
}

TEST_CASE("a table with the wrong format version fails with a clear error", "[strategy]") {
    CHECK_THROWS_WITH(parse("format poker-strategy 3\nname x\n"),
                      Equals("test.strategy:1: the table uses format version 3; this app reads versions 1 to 2"));
    CHECK_THROWS_WITH(parse("# PLACEHOLDER\n\nformat poker-strategy 7\n"),
                      Equals("test.strategy:3: the table uses format version 7; this app reads versions 1 to 2"));
    CHECK_THROWS_WITH(parse("format other-thing 1\n"),
                      Equals("test.strategy:1: this is not a poker-strategy text table"));
    CHECK_THROWS_WITH(parse("name x\nformat poker-strategy 1\n"),
                      Equals("test.strategy:1: the first setting must be 'format'"));
    CHECK_THROWS_WITH(loadStrategyTable("/nonexistent/none.strategy"),
                      Equals("/nonexistent/none.strategy: cannot open the file"));
}

TEST_CASE("invalid tables fail with the line and the reason", "[strategy]") {
    const auto fails = [](const std::string& text, const char* message) {
        INFO(text);
        CHECK_THROWS_WITH(parse(text), Equals(message));
    };
    fails(kHeader + "spot 6 UTG 60-150 -\nAA raise:2.5bb:0.6 call:0.3\n",
          "test.strategy:8: frequencies add up to 0.9, not 1");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA fold:1\nspot 6 UTG 60-150 -\nAA fold:1\n",
          "test.strategy:9: this spot is already in the table");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA fold:1\nAA call:1\n", "test.strategy:9: AA is given twice in this spot");
    fails(kHeader + "spot 6 UTG 60-150 -\nAKx fold:1\n",
          "test.strategy:8: 'AKx' is not a hand class like AKs, TT or 72o");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA raise:1\n",
          "test.strategy:8: a raise is raise:<size>bb:<frequency>, not 'raise:1'");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA raise:big:1\n",
          "test.strategy:8: raise size in 'raise:big:1' must be like 2.5bb");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA call:1.5\n", "test.strategy:8: frequency in 'call:1.5' must be from 0 to 1");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA shove:1\n", "test.strategy:8: unknown action in 'shove:1'");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA fold:1:1\n", "test.strategy:8: 'fold:1:1' should be fold:<frequency>");
    fails(kHeader + "spot 6 UTG 60-150 -\nAA\n", "test.strategy:8: no actions given");
    fails(kHeader + "spot 2 UTG 60-150 -\n* fold:1\n", "test.strategy:7: UTG does not exist with 2 players");
    fails(kHeader + "spot 6 XX 60-150 -\n* fold:1\n", "test.strategy:7: unknown position 'XX'");
    fails(kHeader + "spot 6 UTG 60-100 -\n* fold:1\n", "test.strategy:7: unknown bucket '60-100'");
    fails(kHeader + "spot 10 UTG 60-150 -\n* fold:1\n", "test.strategy:7: players must be 2 to 9");
    fails(kHeader + "spot 6 UTG 60-150\n", "test.strategy:7: a spot is: spot <players> <position> <bucket> <history>");
    fails(kHeader + "spot 6 UTG 60-150 -\nspot 6 HJ 60-150 -\n* fold:1\n", "test.strategy:7: the spot has no hands");
    fails(kHeader + "AA fold:1\n", "test.strategy:7: unknown setting 'AA', or a hand line before the first spot");
    fails(kHeader + "spot 6 UTG 60-150 -\n* fold:1\nversion 2\n",
          "test.strategy:9: 'version' must come before the first spot");
    fails(kHeader, "test.strategy: the table has no spots");
    fails("# PLACEHOLDER\nformat poker-strategy 1\nname x\nversion 1\nsource placeholder\nbuckets 10-30\n",
          "test.strategy:6: buckets must start at 0 and follow each other without gaps");
    fails("# PLACEHOLDER\nformat poker-strategy 1\nname x\nversion 1\nsource placeholder\nbuckets 0-30 40-60\n",
          "test.strategy:6: buckets must start at 0 and follow each other without gaps");
    fails("# PLACEHOLDER\nformat poker-strategy 1\nname x\nsource placeholder\nbuckets 0+\nspot 6 UTG 0+ -\n* fold:1\n",
          "test.strategy:6: the header has no 'version'");
}

TEST_CASE("placeholder labelling is enforced by the loader", "[strategy]") {
    // A placeholder table must say so on its first line.
    CHECK_THROWS_WITH(parse("format poker-strategy 1\nname x\nversion 1\nsource placeholder\nbuckets 0+\nspot 6 UTG 0+ -\n* fold:1\n"),
                      Equals("test.strategy:6: a placeholder table must start with a '# PLACEHOLDER' line"));
    // A table named like a placeholder cannot claim to be solver data.
    CHECK_THROWS_WITH(parse("format poker-strategy 1\nname preflop_placeholder\nversion 1\nsource solver\nbuckets 0+\nspot 6 UTG 0+ -\n* fold:1\n"),
                      Equals("test.strategy:6: a table named 'preflop_placeholder' must have source placeholder"));
    // A solver table carries source solver on every lookup.
    const auto solver = parse("format poker-strategy 1\nname test_solver\nversion 2\nsource solver\nbuckets 0+\nspot 6 UTG 0+ -\n* fold:1\n");
    const auto r = solver->lookup({6, Position::UTG, 50, "-", hand("AhAd")});
    REQUIRE(r.has_value());
    CHECK(r->source == StrategySource::Solver);
    CHECK(r->tableVersion == 2);
}
