// M11 strategy tables: history steps with sizes, format 2 (sizes in the history key, nearest
// size on a log scale), and the approximate source, which can never be reported as solver.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <fstream>
#include <sstream>

#include "../state/golden.h"
#include "app/logic/app_model.h"
#include "core/advice/advice.h"
#include "core/strategy/history.h"
#include "core/strategy/strategy_table.h"

using namespace poker;
using namespace poker::testing;
using Catch::Matchers::Equals;
using Kind = HistoryStep::Kind;

namespace {

const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};

std::array<Card, 2> hand(const char* text) {
    const auto c = parseCards(text);
    REQUIRE(c.has_value());
    return {(*c)[0], (*c)[1]};
}

// Heads-up, 100 big blinds. Not real strategy: only labelled approximate to test the labels.
const std::string kApproximate =
    "# APPROXIMATE: test table\n"
    "format poker-strategy 2\n"
    "name test_approximate\n"
    "version 1\n"
    "source approximate\n"
    "buckets 0-75 75-150 150+\n"
    "spot 2 BTN 75-150 -\n"
    "* raise:2.5bb:1\n"
    "spot 2 BB 75-150 BTN:open:2.5bb\n"
    "* call:1\n"
    "spot 2 BB 75-150 BTN:open:4bb\n"
    "* raise:12bb:1\n"
    "spot 2 BB 75-150 BTN:allin\n"
    "* fold:1\n"
    "spot 2 BB 75-150 BTN:limp\n"
    "* check:1\n"
    "spot 2 BTN 75-150 BTN:open:2.5bb BB:3bet:7.5bb\n"
    "* fold:1\n"
    "spot 2 BTN 75-150 BTN:open:2.5bb BB:allin\n"
    "* call:1\n"
    "spot 2 BTN 75-150 BTN:open:4bb BB:3bet:12bb\n"
    "* allin:1\n";

const StrategyTable& approximate() {
    static const auto table = parseTextStrategyTable(kApproximate, "test_approximate.strategy");
    return *table;
}

std::unique_ptr<StrategyTable> parse(const std::string& text) { return parseTextStrategyTable(text, "test.strategy"); }

HistoryStep raise(const char* position, int level, double to) { return {position, Kind::Raise, level, to}; }

// The spot history a format 2 lookup lands on.
std::string mapped(Position position, std::vector<HistoryStep> steps, double stackBB = 100.0) {
    const auto r = approximate().lookup({2, position, stackBB, "ignored", hand("AhAd"), std::move(steps)});
    return r ? r->spot.history : "(none)";
}

}  // namespace

TEST_CASE("history steps carry the raise sizes; the format 1 key stays the same", "[strategy][history]") {
    const TableState headsUp = makeTable({200, 200}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, Raise{0, 5}, Raise{1, 15}, AllIn{0}, Call{1}};
    CHECK(preflopSteps(headsUp, events) == std::vector<HistoryStep>{raise("BTN", 1, 2.5), raise("BB", 2, 7.5),
                                                                    {"BTN", Kind::AllIn, 3, 100.0}, {"BB", Kind::Call, 0, 0.0}});
    CHECK(preflopHistory(headsUp, events) == "BTN:open BB:3bet BTN:4bet BB:call");
    CHECK(preflopSteps(headsUp, events, 3) == std::vector<HistoryStep>{raise("BTN", 1, 2.5)});
    // A limp, and an all-in that only calls.
    const TableState shortBb = makeTable({200, 6}, 0, kOneTwo);
    CHECK(preflopSteps(shortBb, std::vector<Event>{PostBlind{0, 1}, PostBlind{1, 2}, Raise{0, 20}, AllIn{1}}) ==
          std::vector<HistoryStep>{raise("BTN", 1, 10.0), {"BB", Kind::Call, 0, 0.0}});
    CHECK(preflopSteps(headsUp, std::vector<Event>{PostBlind{0, 1}, PostBlind{1, 2}, Call{0}}) ==
          std::vector<HistoryStep>{{"BTN", Kind::Limp, 0, 0.0}});
}

TEST_CASE("format 2 maps a raise to the nearest size on a log scale", "[strategy][v2]") {
    CHECK(approximate().info().format == 2);
    CHECK(mapped(Position::BTN, {}) == "-");
    CHECK(mapped(Position::BB, {raise("BTN", 1, 2.5)}) == "BTN:open:2.5bb");
    // 3bb: ln(3/2.5) = 0.18 is nearer than ln(4/3) = 0.29.
    CHECK(mapped(Position::BB, {raise("BTN", 1, 3.0)}) == "BTN:open:2.5bb");
    // 3.5bb: ln(4/3.5) = 0.13 is nearer than ln(3.5/2.5) = 0.34.
    CHECK(mapped(Position::BB, {raise("BTN", 1, 3.5)}) == "BTN:open:4bb");
    // The table's all-in counts as a raise to the effective stack (100bb): 30bb is nearer to it
    // (ln(100/30) = 1.20) than to 4bb (ln(30/4) = 2.01).
    CHECK(mapped(Position::BB, {raise("BTN", 1, 30.0)}) == "BTN:allin");
    CHECK(mapped(Position::BB, {{"BTN", Kind::AllIn, 1, 100.0}}) == "BTN:allin");
    CHECK(mapped(Position::BB, {raise("BTN", 1, 15.0)}) == "BTN:open:4bb");
    // A limp must match exactly.
    CHECK(mapped(Position::BB, {{"BTN", Kind::Limp, 0, 0.0}}) == "BTN:limp");
    CHECK(mapped(Position::BB, {{"BB", Kind::Limp, 0, 0.0}}) == "(none)");
    // Each later item is matched among the spots left after the items before it.
    CHECK(mapped(Position::BTN, {raise("BTN", 1, 3.0), raise("BB", 2, 9.0)}) == "BTN:open:2.5bb BB:3bet:7.5bb");
    CHECK(mapped(Position::BTN, {raise("BTN", 1, 3.0), raise("BB", 2, 60.0)}) == "BTN:open:2.5bb BB:allin");
    CHECK(mapped(Position::BTN, {raise("BTN", 1, 3.8), raise("BB", 2, 9.0)}) == "BTN:open:4bb BB:3bet:12bb");
    // Nothing for a different number of items or another bucket.
    CHECK(mapped(Position::BTN, {raise("BTN", 1, 3.0)}) == "(none)");
    CHECK(mapped(Position::BB, {raise("BTN", 1, 2.5)}, 50.0) == "(none)");
}

TEST_CASE("format 2 history keys are checked when loading", "[strategy][v2]") {
    const std::string header =
        "# APPROXIMATE\nformat poker-strategy 2\nname x_approximate\nversion 1\nsource approximate\nbuckets 0+\n";
    const auto fails = [&](const std::string& spot, const char* message) {
        INFO(spot);
        CHECK_THROWS_WITH(parse(header + spot + "\n* fold:1\n"), Equals(message));
    };
    fails("spot 2 BB 0+ BTN:open", "test.strategy:7: history item 'BTN:open' needs a size like open:2.5bb");
    fails("spot 2 BB 0+ BTN:call:3bb", "test.strategy:7: history item 'BTN:call:3bb' takes no size");
    fails("spot 2 BB 0+ XX:call", "test.strategy:7: history item 'XX:call' must start with a position");
    fails("spot 2 BB 0+ BTN:shove", "test.strategy:7: unknown action in history item 'BTN:shove'");
    CHECK_NOTHROW(parse(header + "spot 2 BB 0+ BTN:open:2.5bb BB:3bet:7.5bb BTN:allin\n* fold:1\n"));
}

TEST_CASE("format 1 tables still load and match on the history string", "[strategy][v2]") {
    const auto t = parse("format poker-strategy 1\nname t_solver\nversion 1\nsource solver\nbuckets 0+\n"
                         "spot 2 BB 0+ BTN:open\n* call:1\n");
    CHECK(t->info().format == 1);
    const auto r = t->lookup({2, Position::BB, 100.0, "BTN:open", hand("AhAd"), {raise("BTN", 1, 50.0)}});
    REQUIRE(r.has_value());
    CHECK(r->spot.history == "BTN:open");  // sizes are ignored in format 1
}

TEST_CASE("an approximate table can never be reported as solver", "[strategy][v2]") {
    CHECK(toString(StrategySource::Approximate) == "approximate");
    const auto r = approximate().lookup({2, Position::BTN, 100.0, "-", hand("AhAd"), {}});
    REQUIRE(r.has_value());
    CHECK(r->source == StrategySource::Approximate);
    // The name and the source must agree both ways.
    CHECK_THROWS_WITH(parse("format poker-strategy 2\nname hu_approximate\nversion 1\nsource solver\nbuckets 0+\n"
                            "spot 2 BTN 0+ -\n* fold:1\n"),
                      Equals("test.strategy:6: a table named 'hu_approximate' must have source approximate"));
    CHECK_THROWS_WITH(parse("format poker-strategy 2\nname hu_table\nversion 1\nsource approximate\nbuckets 0+\n"
                            "spot 2 BTN 0+ -\n* fold:1\n"),
                      Equals("test.strategy:6: a table with source approximate must have 'approximate' in its name"));
}

TEST_CASE("advice from an approximate table says so and is not high confidence", "[strategy][v2][advice]") {
    // Hero is the big blind (seat 1); the button raises to 3bb, which maps to the 2.5bb spot.
    const TableState t = makeTable({200, 200}, 0, kOneTwo, 1);
    AdviceInput in;
    in.table = t;
    const std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, DealHero{card("Ah"), card("Ad")}, Raise{0, 6}};
    in.events = events;
    in.strategy = &approximate();
    in.equityOptions.samples = 2'000;
    Rng rng(1);
    const auto a = advise(in, rng);
    REQUIRE(a.has_value());
    CHECK(a->strategySource == StrategySource::Approximate);
    CHECK(a->action == AdviceAction::Call);
    CHECK_FALSE(a->placeholder);
    CHECK(a->confidence == Confidence::Medium);
    CHECK(a->reason == "Approximate chart (simplified game: no betting after the flop): call 4 with AA from BB (always).");
    REQUIRE(a->confidenceNotes.size() >= 1);
    CHECK(a->confidenceNotes[0] == "approximate strategy table: solved without betting after the flop");
}

TEST_CASE("the app labels advice from an approximate table", "[strategy][v2][app]") {
    auto data = std::make_shared<app::AdviceData>();
    data->strategy = parseTextStrategyTable(kApproximate, "test_approximate.strategy");
    app::AppModel m{storage::Database::open(":memory:"), data, nullptr};
    TableState t;
    t.config.stakes = kOneTwo;
    t.config.seatCount = 2;
    t.button = 0;
    t.seats[0] = {"You", 200, SeatStatus::Active, false};
    t.seats[1] = {"Ori", 200, SeatStatus::Active, false};
    REQUIRE_FALSE(m.startTable(t, 1000));
    for (const char ch : std::string("ahkd")) m.press({app::KeyPress::Kind::Text, ch});
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    const app::AdviceView v = m.view().advice;
    REQUIRE(v.state == app::AdviceView::State::Ready);
    CHECK(v.placeholderNote == "Approximate chart: solved without betting after the flop, not full solver output.");
    CHECK_THAT(v.reason, Catch::Matchers::StartsWith("Approximate chart (simplified game: no betting after the flop): raise to 5"));
}

namespace {

// The app's advice data, loaded the way the app loads it (placeholder chart + heads-up table).
std::shared_ptr<const app::AdviceData> shippedData() {
    static const auto loaded = app::loadAdviceData([](const std::string& path) -> std::optional<std::string> {
        std::ifstream in(std::string(POKER_DATA_DIR) + "/" + path, std::ios::binary);
        if (!in) return std::nullopt;
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    });
    return loaded;
}

// Advice for hero on the button, first to act, with every seat starting with `stack` chips at 1/2.
Advice buttonAdvice(std::vector<Chips> stacks, const char* cards = "AhAd") {
    const auto c = parseCards(cards);
    REQUIRE(c);
    const TableState t = makeTable(std::move(stacks), 0, kOneTwo, 0);
    std::vector<Event> events;
    if (t.config.seatCount == 2) {
        events = {PostBlind{0, 1}, PostBlind{1, 2}};
    } else {
        events = {PostBlind{1, 1}, PostBlind{2, 2}};
        for (int s = 3; s < t.config.seatCount; ++s) events.push_back(Fold{s});
    }
    events.push_back(DealHero{(*c)[0], (*c)[1]});
    AdviceInput in;
    in.table = t;
    in.events = events;
    in.strategy = shippedData()->strategy.get();
    in.equityOptions.samples = 2'000;
    Rng rng(1);
    const auto a = advise(in, rng);
    REQUIRE(a.has_value());
    return *a;
}

}  // namespace

TEST_CASE("the heads-up approximate table drives advice only heads-up at 10 bb or less", "[strategy][v2][advice]") {
    REQUIRE(shippedData()->errors.empty());
    CHECK(app::kHeadsUpApproximateMaxBB == 10.0);
    const std::string label = "Approximate chart (simplified game: no betting after the flop): ";

    // Heads-up at exactly 10 big blinds (20 chips at 1/2) and below: the approximate table.
    for (const Chips stack : {Chips{20}, Chips{12}, Chips{6}}) {
        INFO(stack << " chips");
        const Advice a = buttonAdvice({stack, stack});
        CHECK(a.strategySource == StrategySource::Approximate);
        CHECK(a.strategyTable == "hu_preflop_approximate");
        CHECK_THAT(a.reason, Catch::Matchers::StartsWith(label));
        CHECK(a.confidence == Confidence::Medium);
        CHECK_FALSE(a.placeholder);
    }
    // The effective stack counts: a short opponent makes a deep hero's spot qualify.
    CHECK(buttonAdvice({200, 20}).strategySource == StrategySource::Approximate);

    // Just above 10 big blinds: not the approximate table (the placeholder chart has no such spot,
    // so the advice is from equity, as before).
    const Advice above = buttonAdvice({21, 21});
    CHECK(above.strategySource != StrategySource::Approximate);
    CHECK_THAT(above.reason, !Catch::Matchers::StartsWith("Approximate"));
    // Deep heads-up: the placeholder chart, as before.
    CHECK(buttonAdvice({200, 200}).strategySource == StrategySource::Placeholder);
    // Three players dealt in at 10 big blinds: never the heads-up table.
    const Advice threeWay = buttonAdvice({20, 20, 20});
    CHECK(threeWay.strategySource != StrategySource::Approximate);
}

TEST_CASE("a combined table falls back to the main table", "[strategy][v2]") {
    auto main = parse("format poker-strategy 1\nname main_solver\nversion 1\nsource solver\nbuckets 0+\n"
                      "spot 2 BB 0+ BTN:limp\n* check:1\n");
    auto combined = combineHeadsUp(std::move(main), parseTextStrategyTable(kApproximate, "a.strategy"), 150.0);
    // The heads-up table has no 'BTN:limp' spot in 0-75: the main table answers.
    const auto r = combined->lookup({2, Position::BB, 50.0, "BTN:limp", hand("AhAd"), {{"BTN", Kind::Limp, 0, 0.0}}});
    REQUIRE(r);
    CHECK(r->source == StrategySource::Solver);
    const auto h = combined->lookup({2, Position::BB, 100.0, "BTN:open", hand("AhAd"), {raise("BTN", 1, 2.5)}});
    REQUIRE(h);
    CHECK(h->source == StrategySource::Approximate);
    // Nothing to combine: the main table itself.
    CHECK(combineHeadsUp(nullptr, nullptr, 10.0) == nullptr);
}
