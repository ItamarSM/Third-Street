// The desktop app's Qt-free logic: keyboard entry, storage and recovery, background advice and
// the text the screen shows.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "app/logic/app_model.h"
#include "app/logic/format.h"
#include "core/storage/database.h"

using namespace poker;
using namespace poker::app;
using Catch::Matchers::ContainsSubstring;

namespace {

Card card(const char* text) { return *parseCard(text); }

std::shared_ptr<const AdviceData> data() {
    static const auto loaded = loadAdviceData([](const std::string& path) -> std::optional<std::string> {
        std::ifstream in(std::string(POKER_DATA_DIR) + "/" + path, std::ios::binary);
        if (!in) return std::nullopt;
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    });
    return loaded;
}

// Six seats: 0 is hero on the button, then Lee (SB), Ori (BB), Mika (UTG), Dana (HJ), Sam (CO).
TableState sixMax(Chips stack = 200) {
    TableState t;
    t.config.stakes = {1, 2, 0, 0};
    t.config.seatCount = 6;
    t.config.heroSeat = 0;
    t.button = 0;
    const char* names[] = {"You", "Lee", "Ori", "Mika", "Dana", "Sam"};
    for (int i = 0; i < 6; ++i) t.seats[static_cast<std::size_t>(i)] = {names[i], stack, SeatStatus::Active, false};
    return t;
}

// Types a string: letters and digits as text, and {enter}, {esc}, {bs}, {left}, {right}, {undo}.
void type(AppModel& m, const std::string& keys) {
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == ' ') continue;
        if (keys[i] == '{') {
            const auto end = keys.find('}', i);
            const std::string name = keys.substr(i + 1, end - i - 1);
            KeyPress k;
            if (name == "enter") k.kind = KeyPress::Kind::Enter;
            else if (name == "esc") k.kind = KeyPress::Kind::Escape;
            else if (name == "bs") k.kind = KeyPress::Kind::Backspace;
            else if (name == "left") k.kind = KeyPress::Kind::Left;
            else if (name == "right") k.kind = KeyPress::Kind::Right;
            else if (name == "undo") k.kind = KeyPress::Kind::Undo;
            else FAIL("unknown key " << name);
            m.press(k);
            i = end;
            continue;
        }
        m.press({KeyPress::Kind::Text, keys[i]});
    }
}

struct Model {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    Model() { REQUIRE_FALSE(m.startTable(sixMax(), 1000)); }
};

std::vector<std::string> timelineTexts(const AppModel& m) {
    std::vector<std::string> out;
    for (const auto& item : m.view().timeline) out.push_back(item.text);
    return out;
}

}  // namespace

TEST_CASE("a full hand is entered with the keyboard only", "[app][keyboard]") {
    Model t;
    AppModel& m = t.m;
    // The blinds are posted when the hand starts; hero's cards come first.
    CHECK(m.input().expectation().kind == Expect::HeroCards);
    type(m, "a h k d");                 // hero: A♥ K♦
    type(m, "r 6 {enter}");             // Mika (UTG) raises to 6: R, then digits type the amount
    type(m, "f");                       // Dana folds
    type(m, "c");                       // Sam calls 6
    type(m, "r 2 4 {enter}");           // hero raises to 24
    type(m, "f f");                     // Lee and Ori fold
    type(m, "c");                       // Mika calls
    type(m, "f");                       // Sam folds
    type(m, "q s 9 d 4 c");             // flop
    type(m, "c");                       // Mika checks
    type(m, "r 3 0 {enter}");           // hero bets 30
    type(m, "c");                       // Mika calls
    type(m, "2 h");                     // turn
    type(m, "c c");                     // both check
    type(m, "7 s");                     // river
    type(m, "c c");                     // both check
    type(m, "j h j d");                 // Mika shows J♥ J♦ and wins
    CHECK(m.input().expectation().kind == Expect::Complete);

    const std::vector<Event> expected{
        PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("Ah"), card("Kd")}, Raise{3, 6}, Fold{4}, Call{5},
        Raise{0, 24},    Fold{1},         Fold{2},                          Call{3},     Fold{5},
        Board{{card("Qs"), card("9d"), card("4c")}}, Check{3}, Bet{0, 30}, Call{3}, Board{{card("2h")}},
        Check{3},        Check{0},        Board{{card("7s")}},              Check{3},    Check{0},
        Showdown{3, card("Jh"), card("Jd")}};
    CHECK(m.session().events() == expected);
    CHECK(m.session().state().complete);
    CHECK_THAT(m.view().action.prompt, ContainsSubstring("Mika wins $117"));

    type(m, "{enter}");  // next hand: the button moves to Lee, blinds are posted
    CHECK(m.session().handNumber() == 2);
    CHECK(m.session().state().button == 1);
    CHECK(m.session().events() == std::vector<Event>{PostBlind{2, 1}, PostBlind{3, 2}});
    CHECK(m.input().expectation().kind == Expect::HeroCards);
}

TEST_CASE("timeline and seat labels read like the mockup", "[app][view]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd  r6{enter}  f  c");
    CHECK(timelineTexts(m) == std::vector<std::string>{"Lee posts $1", "Ori posts $2", "You dealt A♥ K♦",
                                                       "Mika raises to $6", "Dana folds", "Sam calls $6"});
    const ScreenView v = m.view();
    CHECK(v.tableText == "$1 / $2 · 6 players · Hand 1");
    CHECK(v.streetText == "Preflop");
    CHECK(v.potText == "Pot $15");
    CHECK(v.action.header == "Action for: You (BTN)");
    CHECK(v.action.checkCallText == "Call $6");
    CHECK(v.seats[3].action == "Raised to $6");
    CHECK(v.seats[4].action == "Folded");
    CHECK(v.seats[5].action == "Called $6");
    CHECK(v.seats[1].action == "Posted $1");
    CHECK(v.seats[0].cards.size() == 2);
    CHECK(v.seats[0].cards[0].text == "A♥");
    CHECK(v.seats[0].cards[0].red);
    CHECK(v.seats[0].slot == 0);
    CHECK(v.seats[1].slot == 1);
    CHECK(v.picker.inUse == "In use: K♦ A♥");
    CHECK(v.notesTitle == "You · BTN · notes and stats");
}

TEST_CASE("raise entry: digits type the amount, arrows cycle the size chips", "[app][keyboard]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd  r6{enter} f c");  // hero faces a raise to 6
    type(m, "r");
    REQUIRE(m.input().raising());
    std::vector<std::string> chips;
    for (const auto& c : m.view().action.chips) chips.push_back(c.text);
    CHECK(chips == std::vector<std::string>{"Min $10", "3× $18", "4× $24", "All-in $200"});

    // The advice, if it is a raise, may preselect its chip; start from a known place.
    m.selectChip(0);
    CHECK(m.input().amountText() == "10");
    type(m, "{right}");
    CHECK(m.input().amountText() == "18");
    type(m, "{right}{right}");
    CHECK(m.input().amountText() == "200");
    type(m, "{right}");  // wraps around
    CHECK(m.input().amountText() == "10");
    type(m, "{left}");
    CHECK(m.input().amountText() == "200");

    type(m, "7");  // the first digit replaces the chip's amount
    CHECK(m.input().amountText() == "7");
    CHECK(m.input().selectedChip() == -1);
    type(m, "{enter}");  // below the minimum: refused
    CHECK(m.view().message == "The minimum is $10.");
    CHECK(m.session().events().size() == 6);
    type(m, "{bs}9 9 9{enter}");  // above the stack: refused
    CHECK(m.view().message == "The most is $200 (all-in).");
    type(m, "{bs}{bs}{bs} 2 0 0 {enter}");  // the whole stack: all-in
    CHECK(std::holds_alternative<AllIn>(m.session().events().back()));

    type(m, "{undo}");
    type(m, "r {esc}");  // Esc closes raise entry without acting
    CHECK_FALSE(m.input().raising());
    CHECK(m.session().events().size() == 6);
    type(m, "r {right} {enter}");  // Enter takes the selected chip
    CHECK(std::holds_alternative<Raise>(m.session().events().back()));
}

TEST_CASE("size chips: multiples of the bet, or pot shares when nobody has bet", "[app][keyboard]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd");
    std::vector<std::string> chips;
    type(m, "r");
    for (const auto& c : m.view().action.chips) chips.push_back(c.text);
    CHECK(chips == std::vector<std::string>{"Min $4", "3× $6", "4× $8", "All-in $200"});
    // Short stacks: chips above the stack merge into All-in.
    AppModel shortStacks{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(shortStacks.startTable(sixMax(12), 1000));
    type(shortStacks, "ah kd r");
    chips.clear();
    for (const auto& c : shortStacks.view().action.chips) chips.push_back(c.text);
    CHECK(chips == std::vector<std::string>{"Min $4", "3× $6", "4× $8", "All-in $12"});
    type(shortStacks, "{enter} r");  // Mika raised to 4; Dana faces 4: 3x is 12, the whole stack
    chips.clear();
    for (const auto& c : shortStacks.view().action.chips) chips.push_back(c.text);
    CHECK(chips == std::vector<std::string>{"Min $6", "All-in $12"});
}

TEST_CASE("postflop bet chips are shares of the pot", "[app][keyboard]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd  c f f c c c  q s 9 d 4 c  c c c");  // limped pot of 8; Lee, Ori and Mika check
    REQUIRE(m.view().action.header == "Action for: You (BTN)");
    type(m, "r");
    std::vector<std::string> chips;
    for (const auto& c : m.view().action.chips) chips.push_back(c.text);
    CHECK(chips == std::vector<std::string>{"Min $2", "½ pot $4", "Pot $8", "All-in $198"});
    CHECK(m.view().action.amountLabel == "Bet");
}

TEST_CASE("card entry refuses used cards and Esc skips hero's cards", "[app][keyboard]") {
    Model t;
    AppModel& m = t.m;
    type(m, "a h a");
    CHECK_FALSE(m.input().suitAvailable(Suit::Hearts));  // A♥ is pending already
    CHECK(m.input().suitAvailable(Suit::Spades));
    type(m, "h");
    CHECK(m.view().message == "A♥ is already in use.");
    type(m, "{bs} k d");  // Backspace drops the rank
    CHECK(m.session().state().heroCards);
    CHECK(m.view().picker.inUse == "In use: K♦ A♥");
    type(m, "h");  // a suit with no rank first
    CHECK(m.input().expectation().kind == Expect::Action);

    // Esc skips hero's cards: no advice until they are entered; H brings the entry back.
    Model t2;
    type(t2.m, "{esc}");
    CHECK(t2.m.input().expectation().kind == Expect::Action);
    type(t2.m, "f f f");  // to hero
    CHECK_FALSE(t2.m.adviceRequested());
    CHECK(t2.m.view().advice.message == "Enter your cards (press H) to get advice.");
    CHECK_THAT(t2.m.view().action.hint, ContainsSubstring("Press H"));
    type(t2.m, "h");
    CHECK(t2.m.input().expectation().kind == Expect::HeroCards);
    type(t2.m, "a s a c");
    CHECK(t2.m.adviceRequested());
}

TEST_CASE("showdown: shown cards decide the pot, mucked hands need an award", "[app][keyboard]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd  c f f c c c  q s 9 d 4 c  c c c c  2 h  c c c c  7 s  c c c c");
    REQUIRE(m.input().expectation().kind == Expect::ShowCards);
    CHECK(m.input().expectation().seat == 1);
    type(m, "{esc} {esc}");  // Lee and Ori muck
    type(m, "j h j d");      // Mika shows jacks
    // Mucked hands still had a claim, so the shown cards alone cannot decide the pot.
    REQUIRE(m.input().expectation().kind == Expect::AwardPot);
    type(m, "1 {enter}");  // hero's A-K high loses to the shown jacks: refused
    CHECK_THAT(m.view().message, ContainsSubstring("The shown cards beat seat 1"));
    type(m, "{bs} 4 {enter}");
    CHECK(m.session().state().complete);

    // When nobody's cards are known, the pot is awarded by seat number.
    Model t2;
    type(t2.m, "{esc}  c f f c c c  q s 9 d 4 c  c c c c  2 h  c c c c  7 s  c c c c");
    type(t2.m, "{esc} {esc} {esc} {esc}");
    REQUIRE(t2.m.input().expectation().kind == Expect::AwardPot);
    type(t2.m, "7");  // seat 7 does not exist at this table
    CHECK(t2.m.view().message == "Seat 7 cannot win this pot.");
    type(t2.m, "4 {enter}");  // Mika (seat 4)
    CHECK(t2.m.session().state().complete);
    CHECK(timelineTexts(t2.m).back() == "Main pot to Mika");
}

TEST_CASE("every event is saved as entered and an unfinished hand can be resumed", "[app][storage]") {
    const auto path = std::filesystem::temp_directory_path() / "poker_app_logic_test.sqlite";
    std::filesystem::remove(path);
    {
        AppModel m{storage::Database::open(path.string()), data(), nullptr};
        CHECK_FALSE(m.findUnfinishedHand());
        REQUIRE_FALSE(m.startTable(sixMax(), 1000));
        type(m, "ah kd r6{enter} f");
        // Saved at once: a second connection sees every event.
        const auto other = storage::Database::open(path.string());
        CHECK(other.loadHand(m.session().handId()).events == m.session().events());
    }  // the app closes mid-hand

    AppModel m{storage::Database::open(path.string()), data(), nullptr};
    const auto offer = m.findUnfinishedHand();
    REQUIRE(offer);
    CHECK(offer->handNumber == 1);
    CHECK(offer->eventCount == 5);
    m.resume(offer->handId);
    CHECK(m.view().action.header == "Action for: Sam (CO)");
    type(m, "f f f f");  // Sam, hero, Lee fold; Ori folds and Mika wins
    CHECK(m.session().state().complete);
    CHECK_FALSE(m.findUnfinishedHand());  // a finished hand is not offered
    std::filesystem::remove(path);
}

TEST_CASE("advice runs in the background and follows edits", "[app][advice]") {
    Model t;
    AppModel& m = t.m;
    CHECK(m.data().errors.empty());
    type(m, "ah kd r6{enter} f");

    // The call that makes it hero's turn submits advice and returns at once.
    const auto start = std::chrono::steady_clock::now();
    type(m, "c");
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    CHECK(ms < 16.0);
    REQUIRE(m.adviceRequested());
    CHECK(m.view().advice.state == AdviceView::State::Computing);
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    const ScreenView before = m.view();
    REQUIRE(before.advice.state == AdviceView::State::Ready);
    CHECK_FALSE(before.advice.headline.empty());
    CHECK(before.advice.placeholderNote == "Placeholder data: not solver output.");
    const Advice first = *m.shownAdvice()->advice;

    // Editing an earlier action (Mika raised to 20, not 6) recomputes the advice; until it is
    // ready the old advice stays visible, marked stale.
    const auto generation = m.generation();
    m.replaceEvent(3, Raise{3, 20});
    CHECK(m.generation() == generation + 1);
    CHECK(m.view().advice.stale);
    CHECK(m.view().advice.headline == before.advice.headline);
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    CHECK_FALSE(m.view().advice.stale);
    const Advice second = *m.shownAdvice()->advice;
    CHECK(second != first);
    CHECK(m.view().action.checkCallText == "Call $20");

    // After hero acts there is no advice until hero's next turn.
    type(m, "f");
    CHECK(m.view().advice.state == AdviceView::State::Empty);
    CHECK(m.view().advice.message == "You folded.");
}

TEST_CASE("a burst of jobs computes only the newest", "[app][advice]") {
    std::mutex mutex;
    std::vector<AdviceResult> results;
    {
        AdviceRunner runner(data(), [&](AdviceResult r) {
            std::lock_guard lock(mutex);
            results.push_back(std::move(r));
        });
        const TableState table = sixMax();
        const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("Ah"), card("Kd")},
                                        Call{3},         Call{4},         Call{5}};
        for (std::uint64_t g = 1; g <= 50; ++g) runner.submit({g, table, events, adviceSeed(1, 6)});
        for (int i = 0; i < 1000; ++i) {
            {
                std::lock_guard lock(mutex);
                if (!results.empty() && results.back().generation == 50) break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK(runner.computed() < 50);
    }
    REQUIRE_FALSE(results.empty());
    CHECK(results.back().generation == 50);
    CHECK(results.back().advice);
    CHECK(adviceSeed(1, 6) == adviceSeed(1, 6));
    CHECK(adviceSeed(1, 6) != adviceSeed(1, 7));
}

TEST_CASE("money and card text", "[app][format]") {
    CHECK(formatChips(0) == "$0");
    CHECK(formatChips(1250) == "$1,250");
    CHECK(formatChips(1000000) == "$1,000,000");
    CHECK(formatChips(-84) == "-$84");
    CHECK(displayCard(card("Td")) == "T♦");
    CHECK(displayCards(std::vector<Card>{card("As"), card("2c")}) == "A♠ 2♣");
    CHECK(percent(0.405) == "41%");
}

TEST_CASE("Live mode works like Study and is saved with the session", "[app][storage]") {
    const auto path = std::filesystem::temp_directory_path() / "poker_app_mode_test.sqlite";
    std::filesystem::remove(path);
    {
        AppModel m{storage::Database::open(path.string()), data(), nullptr};
        CHECK(m.mode() == storage::Mode::Study);  // the starting mode
        CHECK_FALSE(m.view().live);
        m.setMode(storage::Mode::Live);           // before the table: the new session starts in Live
        REQUIRE_FALSE(m.startTable(sixMax(), 1000));
        CHECK(m.view().live);
        type(m, "ah kd r6{enter} f c");
        REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
        CHECK(m.view().advice.state == AdviceView::State::Ready);  // advice as in Study
    }
    AppModel m{storage::Database::open(path.string()), data(), nullptr};
    m.resume(m.findUnfinishedHand()->handId);
    CHECK(m.view().live);  // restored with the session
    m.setMode(storage::Mode::Study);
    const auto db = storage::Database::open(path.string());
    CHECK(db.session(m.session().sessionId())->mode == storage::Mode::Study);
    std::filesystem::remove(path);
}
