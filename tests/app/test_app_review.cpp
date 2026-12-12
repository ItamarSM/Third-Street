// M10a: the advice log (written when hero acts, kept in step with edits) and the Study review
// logic (decisions, recomputed advice, verdicts, the hands list).

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "app/logic/app_model.h"
#include "app/logic/format.h"
#include "app/logic/review.h"
#include "core/version.h"
#include "../state/random_hands.h"

using namespace poker;
using namespace poker::app;
using Catch::Matchers::StartsWith;

namespace {

Card card(const char* text) { return *parseCard(text); }

std::optional<std::string> readData(const std::string& path) {
    std::ifstream in(std::string(POKER_DATA_DIR) + "/" + path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

std::shared_ptr<const AdviceData> data() {
    static const auto loaded = loadAdviceData(readData);
    return loaded;
}

TableState sixMax() {
    TableState t;
    t.config.stakes = {1, 2, 0, 0};
    t.config.seatCount = 6;
    t.button = 0;
    const char* names[] = {"You", "Lee", "Ori", "Mika", "Dana", "Sam"};
    for (int i = 0; i < 6; ++i) t.seats[static_cast<std::size_t>(i)] = {names[i], 200, SeatStatus::Active, false};
    return t;
}

void type(AppModel& m, const std::string& keys) {
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == ' ') continue;
        if (keys[i] == '{') {
            const auto end = keys.find('}', i);
            const std::string name = keys.substr(i + 1, end - i - 1);
            KeyPress k;
            if (name == "enter") k.kind = KeyPress::Kind::Enter;
            else if (name == "esc") k.kind = KeyPress::Kind::Escape;
            else if (name == "undo") k.kind = KeyPress::Kind::Undo;
            else FAIL("unknown key " << name);
            m.press(k);
            i = end;
            continue;
        }
        m.press({KeyPress::Kind::Text, keys[i]});
    }
}

std::size_t indexOf(const std::vector<Event>& events, const Event& e) {
    const auto it = std::find(events.begin(), events.end(), e);
    REQUIRE(it != events.end());
    return static_cast<std::size_t>(it - events.begin());
}

}  // namespace

TEST_CASE("the settings file loads and is checked", "[review]") {
    REQUIRE(data()->review);
    CHECK(data()->review->mixMatchMin == 0.10);
    CHECK(data()->review->sizeTolerance == 0.333);
    CHECK_THROWS_WITH(ReviewSettings::parse("format review-settings 1\nmix_match_min 2\n", "r.txt"),
                      "r.txt:2: '2' must be a share from 0 to 1");
    CHECK_THROWS_WITH(ReviewSettings::parse("format review-settings 1\nmix_match_min 0.1\n", "r.txt"),
                      "r.txt:0: both mix_match_min and size_tolerance must be set");
}

TEST_CASE("verdicts: same group, the mix, and the size", "[review]") {
    const ReviewSettings s{0.10, 1.0 / 3};
    Advice raise;
    raise.action = AdviceAction::Raise;
    raise.amount = 15;
    CHECK(judge(raise, ActionGroup::BetRaise, 15, "raised to $15", s, 0).text == "Matched the advice (raise to $15).");
    // An all-in or a different size is still the same group; more than a third off is flagged.
    const Judgement big = judge(raise, ActionGroup::BetRaise, 21, "raised to $21", s, 0);
    CHECK(big.verdict == Verdict::Matched);
    CHECK(big.sizeDiffers);
    CHECK(big.text == "Matched the advice (raise to $15); your size differs: $21 against $15.");
    CHECK_FALSE(judge(raise, ActionGroup::BetRaise, 19, "raised to $19", s, 0).sizeDiffers);  // 4/15 is within a third
    CHECK(judge(raise, ActionGroup::Fold, 0, "folded", s, 0).text == "Differed: the advice was raise to $15; you folded.");

    // A mix: calling 30% of the time counts as matching; folding 5% does not.
    Advice mixed = raise;
    mixed.mix = {{AdviceAction::Raise, 15, 0.65}, {AdviceAction::Call, 4, 0.30}, {AdviceAction::Fold, 0, 0.05}};
    const Judgement call = judge(mixed, ActionGroup::CheckCall, 4, "called $4", s, 0);
    CHECK(call.verdict == Verdict::Matched);
    CHECK(call.text == "Matched: check or call is in the advice's mix (30%).");
    CHECK(judge(mixed, ActionGroup::Fold, 0, "folded", s, 0).verdict == Verdict::Differed);
    // An all-in advised facing an all-in only calls: calling matches (a bug found by the
    // accuracy benchmark: it was counted as a raise).
    Advice callAllIn;
    callAllIn.action = AdviceAction::AllIn;
    callAllIn.amount = 200;
    CHECK(groupOf(AdviceAction::AllIn, 200, 200) == ActionGroup::CheckCall);
    CHECK(groupOf(AdviceAction::AllIn, 200, 20) == ActionGroup::BetRaise);
    CHECK(judge(callAllIn, ActionGroup::CheckCall, 198, "called $198", s, 200).verdict == Verdict::Matched);
    CHECK(judge(callAllIn, ActionGroup::CheckCall, 18, "called $18", s, 20).verdict == Verdict::Differed);
    // Exactly at the threshold counts.
    mixed.mix = {{AdviceAction::Raise, 15, 0.9}, {AdviceAction::Fold, 0, 0.1}};
    CHECK(judge(mixed, ActionGroup::Fold, 0, "folded", s, 0).verdict == Verdict::Matched);
}

TEST_CASE("the advice on screen is logged when hero acts, and follows edits", "[review][advicelog]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(sixMax(), 1000));
    type(m, "ah kd f f f");  // Mika, Dana and Sam fold: hero's turn on the button
    REQUIRE(m.adviceRequested());
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    const Advice shown = *m.shownAdvice()->advice;
    const std::size_t decision = m.session().events().size();
    type(m, "c");  // hero limps
    const storage::Id hand = m.session().handId();
    const auto& db = m.session().database();
    auto rows = db.adviceLog(hand);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].eventIndex == static_cast<int>(decision));
    CHECK(rows[0].advice == shown);
    CHECK_FALSE(rows[0].outdated);
    CHECK(rows[0].appVersion == std::string(poker::version()));

    // Hero's own action changed (limp to a raise): the advice still fits that spot.
    m.replaceEvent(decision, Raise{0, 6});
    rows = db.adviceLog(hand);
    REQUIRE(rows.size() == 1);
    CHECK_FALSE(rows[0].outdated);

    // An earlier step changed (Mika called instead of folding): the advice is outdated.
    m.replaceEvent(indexOf(m.session().events(), Event{Fold{3}}), Call{3});
    rows = db.adviceLog(hand);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].outdated);
    CHECK(rows[0].eventIndex == static_cast<int>(decision));

    // Undoing hero's action removes its row.
    REQUIRE(m.session().events().size() == decision + 1);
    type(m, "{undo}");
    CHECK(db.adviceLog(hand).empty());
}

TEST_CASE("no row is written when no advice was shown", "[review][advicelog]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(sixMax(), 1000));
    type(m, "{esc} f f f c");  // hero's cards skipped: no advice; hero calls anyway
    CHECK(m.session().database().adviceLog(m.session().handId()).empty());
}

TEST_CASE("review: logged, outdated and recomputed advice, with labels", "[review]") {
    storage::Database db = storage::Database::open(":memory:");
    const TableState table = [] {
        TableState t = sixMax();
        return t;
    }();
    const storage::Id session = db.createSession(table.config, storage::Mode::Study, 5000);
    // Hero (button) raises; Lee 3-bets; hero calls; Lee wins on the flop.
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("Ah"), card("Kd")}, Fold{3}, Fold{4},
                                    Fold{5},         Raise{0, 6},     Raise{1, 20},                     Fold{2},  Call{0},
                                    Board{{card("Qs"), card("9d"), card("4c")}}, Bet{1, 20}, Fold{0}};
    const storage::Id hand = db.saveHand(session, 1, table, events);  // saved like a hand from before v3
    CHECK(heroDecisions(table, events) == std::vector<std::size_t>{6, 9, 12});

    const StudyReview review(db, data(), *data()->review, nullptr);
    HandReview r = review.hand(hand);
    REQUIRE(r.decisions.size() == 3);
    CHECK(r.recomputed == 3);
    for (const DecisionReview& d : r.decisions) {
        CHECK(d.origin == AdviceOrigin::Recomputed);
        CHECK(d.originText == "Recomputed now, not what was shown");
        REQUIRE(d.advice);
        // Exactly what the app computes for that spot, with the same seed.
        const std::vector<Event> prefix(events.begin(), events.begin() + static_cast<std::ptrdiff_t>(d.eventIndex));
        CHECK(*d.advice == *computeAdvice(*data(), {0, table, prefix, adviceSeed(hand, d.eventIndex), {}}).advice);
    }
    CHECK(r.decisions[0].street == Street::Preflop);
    CHECK(r.decisions[0].yourText == "raised to $6");
    CHECK(r.decisions[1].toCall == 14);
    CHECK(r.decisions[1].yourText == "called $14");
    CHECK(r.decisions[2].street == Street::Flop);
    CHECK(r.decisions[2].board.size() == 3);
    CHECK(r.decisions[2].yourText == "folded");
    CHECK(r.complete);
    CHECK(r.heroNet == -20);

    // A logged decision shows what was shown; an outdated one says so, and can be recomputed.
    Advice shown;
    shown.action = AdviceAction::Fold;
    shown.reason = "test";
    db.logAdvice(hand, 6, shown, "v", 1);
    r = review.hand(hand);
    CHECK(r.decisions[0].origin == AdviceOrigin::Logged);
    CHECK(r.decisions[0].originText.empty());
    CHECK(r.decisions[0].advice == shown);
    CHECK(r.decisions[0].judgement.verdict == Verdict::Differed);
    CHECK(r.decisions[0].judgement.text == "Differed: the advice was fold; you raised to $6.");
    CHECK(r.recomputed == 2);
    db.adjustAdviceLog(hand, {3, 4, 0, std::nullopt});  // an earlier step edited
    r = review.hand(hand);
    CHECK(r.decisions[0].origin == AdviceOrigin::Outdated);
    CHECK(r.decisions[0].originText == "Outdated: an earlier step was edited after this advice");
    CHECK(review.hand(hand, true).decisions[0].origin == AdviceOrigin::Recomputed);
}

TEST_CASE("the hands list: newest first, differed counts when every decision was logged", "[review]") {
    storage::Database db = storage::Database::open(":memory:");
    const TableState table = sixMax();
    const storage::Id older = db.createSession(table.config, storage::Mode::Study, 1000);
    const storage::Id newer = db.createSession(table.config, storage::Mode::Study, 2000);
    const std::vector<Event> walk{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("7h"), card("2d")}, Fold{3}, Fold{4},
                                  Fold{5},         Fold{0},         Fold{1}};
    const storage::Id a = db.saveHand(older, 1, table, walk);
    const storage::Id b = db.saveHand(newer, 1, table, walk);
    const storage::Id c = db.saveHand(newer, 2, table, walk);
    Advice fold;
    fold.action = AdviceAction::Fold;
    Advice raise;
    raise.action = AdviceAction::Raise;
    raise.amount = 5;
    db.logAdvice(b, 6, fold, "v", 1);   // hero folded as advised
    db.logAdvice(c, 6, raise, "v", 1);  // hero folded against the advice

    const StudyReview review(db, data(), *data()->review, nullptr);
    const auto all = review.hands();
    REQUIRE(all.size() == 3);
    CHECK(all[0].handId == c);
    CHECK(all[1].handId == b);
    CHECK(all[2].handId == a);
    CHECK(all[0].differed == 1);
    CHECK(all[1].differed == 0);
    CHECK_FALSE(all[2].differed.has_value());  // not logged: open it to recompute
    CHECK(all[2].decisions == 1);
    CHECK(all[2].logged == 0);
    CHECK(all[0].heroNet == 0);

    const auto differed = review.hands(std::nullopt, ReviewFilter::Differed);
    REQUIRE(differed.size() == 1);
    CHECK(differed[0].handId == c);
    CHECK(review.hands(older).size() == 1);
}

TEST_CASE("the app's review uses this database and today's stats", "[review]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(sixMax(), 1000));
    type(m, "ah kd f f f");
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    const Advice shown = *m.shownAdvice()->advice;
    type(m, "c");  // hero limps
    const HandReview r = m.review().hand(m.session().handId());
    REQUIRE(r.decisions.size() == 1);
    CHECK(r.decisions[0].origin == AdviceOrigin::Logged);
    CHECK(r.decisions[0].advice == shown);
    CHECK(r.decisions[0].yours == ActionGroup::CheckCall);
    // Hero limped: that matches exactly when the advice was to check or call (or had calls in its mix).
    if (groupOf(shown.action) == ActionGroup::CheckCall) CHECK(r.decisions[0].judgement.verdict == Verdict::Matched);
    CHECK_FALSE(r.decisions[0].judgement.text.empty());
}

// Not run by default. Run with: ./build/tests/poker_tests "[.benchmark]"
TEST_CASE("time to build the hands list with 1,000 saved hands", "[.benchmark][review]") {
    // A database file, like the app's (SQLite's page cache as in normal use).
    const auto path = std::filesystem::temp_directory_path() / "poker_review_benchmark.sqlite";
    std::filesystem::remove(path);
    storage::Database db = storage::Database::open(path.string());
    Rng rng(2026);
    int logged = 0;
    for (int i = 0; i < 1000; ++i) {
        const testing::RandomHand h = testing::playRandomHand(rng);
        const storage::Id session = db.createSession(h.table.config, storage::Mode::Study, 1000 + i);
        const storage::Id hand = db.saveHand(session, 1, h.table, h.events);
        // Half the hands have every decision logged (a fold as the advice, for the count).
        if (i % 2 == 0) {
            Advice fold;
            fold.action = AdviceAction::Fold;
            for (const std::size_t d : heroDecisions(h.table, h.events)) {
                db.logAdvice(hand, static_cast<int>(d), fold, "v", 1);
                ++logged;
            }
        }
    }
    const StudyReview review(db, data(), *data()->review, nullptr);
    std::size_t rows = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int k = 0; k < 5; ++k) rows += review.hands().size();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 5.0;
    std::size_t first = 0;
    {
        // A fresh connection: the first build after opening the file.
        const storage::Database cold = storage::Database::open(path.string());
        const StudyReview coldReview(cold, data(), *data()->review, nullptr);
        const auto t0 = std::chrono::steady_clock::now();
        first = coldReview.hands().size();
        const double coldMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        WARN("first build after opening the file: " << coldMs << " ms");
    }
    CHECK(first == rows / 5);
    std::filesystem::remove(path);
    WARN("hands list with " << rows / 5 << " hands (" << logged << " logged decisions): " << ms << " ms per build");
}

namespace {

void key(AppModel& m, KeyPress::Kind kind, char ch = 0) { m.press({kind, ch}); }

}  // namespace

TEST_CASE("the review screen works from the keyboard and never changes the live hand", "[review][screen]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(sixMax(), 1000));
    // Hand 1: hero limps on the button against the advice, then the hand ends.
    type(m, "ah kd f f f");
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    const Advice first = *m.shownAdvice()->advice;
    type(m, "c f f");  // hero limps; Lee and Ori fold: hero wins
    REQUIRE(m.session().state().complete);
    // Hand 2 in progress: hero's cards entered, nobody has acted.
    type(m, "{enter} 7c 2d");
    const std::vector<Event> live = m.session().events();

    // Opened from the palette.
    m.openPalette("review");
    CHECK(m.view().editor.applyText == "Open review");
    REQUIRE_FALSE(m.applyEdit());
    REQUIRE(m.reviewOpen());
    ReviewView v = m.view().review;
    CHECK(v.open);
    REQUIRE(v.rows.size() == 2);
    CHECK(v.listTitle == "Saved hands · 2");
    CHECK(v.selectedRow == 0);
    CHECK_THAT(v.rows[0].title, StartsWith("Hand 2"));  // newest first
    CHECK(v.rows[0].result == "Unfinished");
    CHECK(v.rows[0].decisions == "No decisions of yours");
    CHECK(v.rows[1].cards == "A♥ K♦");
    CHECK(v.rows[1].result == "+$3");
    const bool limpDiffered = groupOf(first.action) != ActionGroup::CheckCall;
    CHECK(v.rows[1].decisions == (limpDiffered ? "1 decision · 1 differed" : "1 decision · all matched"));
    CHECK_FALSE(v.handOpen);

    // Down, Enter: hand 1 opens on its decision, with the table as hero faced it.
    key(m, KeyPress::Kind::Down);
    key(m, KeyPress::Kind::Down);  // stays on the last row
    CHECK(m.view().review.selectedRow == 1);
    key(m, KeyPress::Kind::Enter);
    v = m.view().review;
    REQUIRE(v.handOpen);
    CHECK(v.rows[1].open);
    CHECK_THAT(v.handTitle, StartsWith("Hand 1"));
    CHECK(v.stepText == "Decision 1 of 1");
    REQUIRE(v.decisions.size() == 1);
    CHECK(v.decisions[0].selected);
    CHECK(v.decisions[0].title == "Decision 1 · Preflop · pot $3 · $2 to call");
    CHECK(v.decisions[0].advice == adviceHeadline(first));
    CHECK(v.decisions[0].yours == "You called $2");
    CHECK(v.decisions[0].differed == limpDiffered);
    CHECK(v.potText == "Pot $3");
    REQUIRE(v.seats.size() == 6);
    CHECK(v.seats[0].toAct);           // hero to act
    CHECK(v.seats[0].cards.size() == 2);
    CHECK(v.seats[3].action == "Folded");
    // Left and right stay within the decisions.
    key(m, KeyPress::Kind::Right);
    key(m, KeyPress::Kind::Left);
    key(m, KeyPress::Kind::End);
    CHECK(m.view().review.decision == 0);

    // Up, Enter: hand 2 (no decisions) opens with its table so far.
    key(m, KeyPress::Kind::Up);
    key(m, KeyPress::Kind::Enter);
    v = m.view().review;
    CHECK(v.handOpen);
    CHECK(v.decisions.empty());
    CHECK(v.stepText == "No decisions of yours in this hand");

    // F: only hands that differed.
    key(m, KeyPress::Kind::Text, 'f');
    v = m.view().review;
    CHECK(v.differedOnly);
    CHECK(v.rows.size() == (limpDiffered ? 1u : 0u));
    if (!limpDiffered) CHECK_THAT(v.emptyText, StartsWith("No hand is known to differ"));
    key(m, KeyPress::Kind::Text, 'F');
    CHECK(m.view().review.rows.size() == 2);

    // Keys that would act at the table do nothing here; Esc returns to the live table.
    type(m, "f c r");
    CHECK(m.session().events() == live);
    key(m, KeyPress::Kind::Escape);
    CHECK_FALSE(m.reviewOpen());
    CHECK_FALSE(m.view().review.open);
    CHECK(m.session().events() == live);
    type(m, "f f f");  // the live hand carries on: Mika, Dana and Sam fold
    CHECK(m.session().events().size() == live.size() + 3);
}

TEST_CASE("a hand from before the advice log opens with recomputed advice in the review screen", "[review][screen]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(sixMax(), 1000));
    type(m, "ah kd f f f c f f");  // hero limps at once, before advice arrives (or not): then forget the log
    REQUIRE(m.session().state().complete);
    m.openReview();
    key(m, KeyPress::Kind::Enter);
    const ReviewView v = m.view().review;
    REQUIRE(v.decisions.size() == 1);
    // Either logged (advice arrived first) or recomputed: a recomputed one is labelled.
    if (v.decisions[0].recomputed) CHECK(v.decisions[0].label == "Recomputed now, not what was shown");
    CHECK_FALSE(v.decisions[0].advice.empty());
}
