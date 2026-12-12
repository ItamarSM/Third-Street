// Editing the timeline, table tools and the command palette (app/logic).

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <fstream>
#include <sstream>

#include "app/logic/app_model.h"
#include "app/logic/event_text.h"

using namespace poker;
using namespace poker::app;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;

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
            else if (name == "left") k.kind = KeyPress::Kind::Left;
            else if (name == "right") k.kind = KeyPress::Kind::Right;
            else if (name == "del") k.kind = KeyPress::Kind::Delete;
            else if (name == "palette") k.kind = KeyPress::Kind::Palette;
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

}  // namespace

TEST_CASE("every kind of step round-trips through the command text", "[app][edit]") {
    const std::vector<Event> events{
        Fold{3},          Check{1},       Call{5},   Bet{0, 30},         Raise{3, 20},
        AllIn{2},         PostBlind{1, 1}, Ante{4, 1}, Straddle{3, 4},   DealHero{card("Ah"), card("Kd")},
        Board{{card("Qs"), card("9d"), card("4c")}}, Board{{card("2h")}}, Showdown{3, card("Jh"), card("Jd")},
        AwardPot{0, {3, 5}}, SitDown{6, "Dana Lee", 200}, StandUp{4}, SetButton{2}, SetBlinds{-1, 3},
        SetBlinds{1, 2}, MoveSeat{1, 7}, Rebuy{3, 100}, AddOn{5, 50}, PostDead{4, 1}, SitOut{3},
        SitIn{3, false}, SitIn{3, true}};
    for (const Event& e : events) {
        INFO(commandFor(e));
        const ParsedEvent parsed = parseCommand(commandFor(e));
        REQUIRE(parsed.event);
        CHECK(*parsed.event == e);
        const ParsedEvent fromDraft = eventFromDraft(draftFor(e));
        REQUIRE(fromDraft.event);
        CHECK(*fromDraft.event == e);
    }
    CHECK(commandFor(Raise{3, 20}) == "raise 4 20");
    CHECK(commandFor(SitDown{6, "Dana Lee", 200}) == "sit 7 200 Dana Lee");
    CHECK(commandFor(SetBlinds{-1, 3}) == "blinds 0 4");
    CHECK(commandFor(SitOut{3}) == "sitout 4");
    CHECK(commandFor(SitIn{3, false}) == "back 4");
    CHECK(commandFor(SitIn{3, true}) == "back 4 wait");
    CHECK(commandFor(PostDead{3, 1}) == "dead 4 1");
    CHECK(parseCommand("back 4 later").error == "Type \"wait\" to wait for the big blind, or nothing.");
    CHECK(parseCommand("dead 4").error == "The amount must be a whole number above 0.");
    CHECK(*parseCommand("dealer 3").event == Event{SetButton{2}});
    CHECK(*parseCommand("All-in 2").event == Event{AllIn{1}});

    CHECK(parseCommand("").error == "Type a step, for example \"rebuy 4 100\".");
    CHECK(parseCommand("jump 4").error == "Unknown command \"jump\".");
    CHECK(parseCommand("raise 12 20").error == "Seat must be a number from 1 to 9.");
    CHECK(parseCommand("raise 4").error == "The raise must be a whole number above 0.");
    CHECK(parseCommand("hero Ah").error == "Enter 2 cards, for example \"Ah Kd\".");
    CHECK(parseCommand("board Qs 9d").error == "Enter 3 cards for the flop, or 1 for the turn or river.");
    CHECK(parseCommand("sit 7 200").error == "Enter the player's name.");
    CHECK(parseCommand("award 1").error == "Name at least one winner seat.");
}

TEST_CASE("editing a step previews its effect and then updates the advice", "[app][edit]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd r6{enter} f c");
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    const std::string adviceBefore = m.view().advice.headline;

    // Left selects steps from the newest back; E opens the edit dialog on the selected step.
    type(m, "{left}{left}{left}");
    CHECK(m.view().selectedStep == 3);
    CHECK(m.view().timeline[3].selected);
    type(m, "e");
    REQUIRE(m.editorOpen());
    EditorView ed = m.view().editor;
    CHECK(ed.title == "Edit step 4");
    CHECK(ed.kind == "raise");
    REQUIRE(ed.fields.size() == 2);
    CHECK(ed.fields[0].label == "Seat");
    CHECK(ed.fields[0].value == "4");
    CHECK(ed.fields[1].label == "Raise to ($)");
    CHECK(ed.fields[1].value == "6");

    m.setDraftField("amount", "20");
    ed = m.view().editor;
    CHECK(ed.oldText == "Mika raises to $6");
    CHECK(ed.newText == "Mika raises to $20");
    CHECK(ed.potText == "Pot $15 → $43");
    CHECK(ed.adviceBefore == adviceBefore);
    CHECK(ed.statsText == "Player stats: none recorded yet, so this change moves no stats.");
    CHECK(ed.fixes.empty());
    CHECK(ed.conflictText.empty());
    CHECK(ed.canApply);
    REQUIRE(m.waitForPreviewAdvice(std::chrono::seconds(10)));
    ed = m.view().editor;
    CHECK_FALSE(ed.adviceComputing);
    CHECK_FALSE(ed.adviceAfter.empty());
    CHECK(m.session().events()[3] == Event{Raise{3, 6}});  // nothing applied yet

    type(m, "{enter}");  // apply
    CHECK_FALSE(m.editorOpen());
    CHECK(m.session().events()[3] == Event{Raise{3, 20}});
    CHECK(m.view().action.checkCallText == "Call $20");
    REQUIRE(m.waitForAdvice(std::chrono::seconds(10)));
    CHECK(m.view().advice.state == AdviceView::State::Ready);
}

TEST_CASE("the preview shows automatic fixes and the first illegal later step", "[app][edit]") {
    Model t;
    AppModel& m = t.m;
    // Limped pot; on the flop Lee, Ori, Mika check, hero bets 4, Lee calls, Ori folds, Mika calls.
    type(m, "ah kd  c f f c c c  q s 9 d 4 c  c c c  r4{enter}  c f c");
    REQUIRE(m.session().events().size() == 17);
    REQUIRE(m.session().events()[13] == Event{Bet{0, 4}});

    // Hero checks instead of betting: everyone has checked, so the flop is over and the turn card
    // is expected. Lee's call (step 15) is the first step that no longer fits.
    m.openEditor(EditOp::Replace, 13);
    m.setDraftField("kind", "check");
    EditorView ed = m.view().editor;
    CHECK(ed.newText == "You check");
    CHECK(ed.potText == "Pot $20 → $8");
    CHECK_THAT(ed.conflictText, StartsWith("“Lee calls $0” (step 15 after the change) becomes illegal: "));
    CHECK_THAT(ed.conflictText, ContainsSubstring("It stays in the timeline, highlighted, for you to fix."));
    CHECK(ed.canApply);
    m.closeEditor();

    // Apply it, then insert the turn card: the later calls now face nothing and become checks.
    m.openEditor(EditOp::Replace, 13);
    m.setDraftField("kind", "check");
    m.applyEdit();
    REQUIRE(m.session().replay().conflict);
    CHECK(m.view().selectedStep == 14);  // the illegal step is selected for fixing
    CHECK(m.view().timeline[14].conflict);
    CHECK(m.input().expectation().kind == Expect::Conflict);
    m.openEditor(EditOp::Insert, 14);
    m.setDraftField("kind", "board");
    m.setDraftField("cards", "2h");
    ed = m.view().editor;
    CHECK(ed.title == "Insert a step before step 15");
    CHECK(ed.fixes == std::vector<std::string>{"Step 16: “Lee calls $0” becomes “Lee checks”.",
                                                "Step 18: “Mika calls $0” becomes “Mika checks”.",
                                                "The illegal step is fixed."});
    CHECK(ed.conflictText.empty());
    m.applyEdit();
    CHECK_FALSE(m.session().replay().conflict);
    CHECK(m.session().events()[15] == Event{Check{1}});
    CHECK(m.view().timeline[15].adjusted);
}

TEST_CASE("illegal edits are refused; delete and insert work from the keyboard", "[app][edit]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd r6{enter} f c");

    // Sam (seat 6) cannot fold in Mika's place.
    type(m, "{left}{left}{left} e");
    m.setDraftField("seat", "6");
    m.setDraftField("kind", "fold");
    CHECK(m.view().editor.error == "Not legal here: it is seat 4's turn, not seat 6's.");
    CHECK_FALSE(m.view().editor.canApply);
    type(m, "{enter}");  // Enter does not apply a refused change
    CHECK(m.editorOpen());
    type(m, "{esc}");
    CHECK_FALSE(m.editorOpen());
    CHECK(m.session().events()[3] == Event{Raise{3, 6}});

    // Delete the selected step (Dana's fold): Sam's call is then out of turn and becomes the
    // illegal step.
    type(m, "{right} {del}");
    EditorView ed = m.view().editor;
    CHECK(ed.title == "Delete step 5");
    CHECK(ed.oldText == "Dana folds");
    CHECK(ed.newText == "Removed");
    CHECK_THAT(ed.conflictText, StartsWith("“Sam calls $6” (step 5 after the change) becomes illegal: "));
    type(m, "{esc} {esc}");  // close, then clear the selection
    CHECK(m.view().selectedStep == -1);

    // I inserts before the selected step; with no selection it adds a step at the end.
    type(m, "i");
    CHECK(m.view().editor.op == "append");
    type(m, "{esc}");
}

TEST_CASE("your cards stay editable through the timeline", "[app][edit]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd");
    m.openEditor(EditOp::Replace, 2);
    CHECK(m.view().editor.kind == "hero");
    CHECK(m.view().editor.fields[0].value == "Ah Kd");
    m.setDraftField("cards", "As Ad");
    CHECK(m.view().editor.newText == "You dealt A♠ A♦");
    m.applyEdit();
    CHECK(*m.session().state().heroCards == std::array<Card, 2>{card("As"), card("Ad")});

    // Skipped cards can be added later as a step.
    Model t2;
    type(t2.m, "{esc} r6{enter}");
    t2.m.openEditor(EditOp::Append, std::nullopt, "hero");
    t2.m.setDraftField("cards", "Qh Qd");
    CHECK(t2.m.view().editor.canApply);
    t2.m.applyEdit();
    CHECK(t2.m.session().state().heroCards);
}

TEST_CASE("table tools work mid-hand", "[app][tools]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd r6{enter} f");

    // Rebuy: previewed, applied, and added to the stack at the next hand.
    m.selectSeat(5);
    m.openEditor(EditOp::Append, std::nullopt, "rebuy");
    EditorView ed = m.view().editor;
    CHECK(ed.title == "Rebuy");
    CHECK(ed.fields[0].value == "6");    // the selected seat
    CHECK(ed.fields[1].value == "200");  // 100 big blinds
    m.setDraftField("amount", "100");
    ed = m.view().editor;
    CHECK(ed.newText == "Sam rebuys $100");
    CHECK(ed.note == "This hand is in progress: the change takes effect at the next hand.");
    CHECK(ed.potText == "Pot stays $9");
    m.applyEdit();
    CHECK(m.session().events().back() == Event{Rebuy{5, 100}});

    // Stand up mid-hand: Dana (already folded) leaves; the seat is empty next hand.
    m.openEditor(EditOp::Append, std::nullopt, "stand");
    m.setDraftField("seat", "5");
    CHECK_THAT(m.view().editor.note, StartsWith("Mid-hand, their cards fold now"));
    m.applyEdit();

    type(m, "f f f f f");  // everyone folds to Mika
    REQUIRE(m.session().state().complete);
    type(m, "{enter}");    // next hand
    CHECK(m.session().table().seats[5].stack == 300);
    CHECK(m.session().table().seats[4].status == SeatStatus::Empty);

    // Seat player into the empty seat; Set blinds and Set dealer are corrections to this hand.
    m.openEditor(EditOp::Append, std::nullopt, "sit");
    m.setDraftField("seat", "5");
    m.setDraftField("name", "Kim");
    CHECK(m.view().editor.newText == "Kim sits down in seat 5 with $200");
    CHECK(m.view().editor.canApply);
    m.applyEdit();
    CHECK(std::holds_alternative<SitDown>(m.session().events().back()));

    m.openEditor(EditOp::Append, std::nullopt, "blinds");
    CHECK(m.view().editor.fields[0].value == "3");  // the current small blind seat
    CHECK(m.view().editor.fields[1].value == "4");
    m.closeEditor();
    m.openEditor(EditOp::Append, std::nullopt, "button");
    m.setDraftField("seat", "4");
    ed = m.view().editor;
    CHECK(ed.canApply);  // a correction is allowed even though the posted blinds no longer fit
    CHECK_FALSE(ed.conflictText.empty());
    m.applyEdit();
    CHECK(m.session().replay().conflict);
}

TEST_CASE("the command palette adds a typed step with the same preview", "[app][palette]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd {palette}");
    REQUIRE(m.editorOpen());
    EditorView ed = m.view().editor;
    CHECK(ed.palette);
    CHECK(ed.title == "Command");
    CHECK(ed.error == "Type a step, for example \"rebuy 4 100\".");
    m.setCommand("rebuy 6 1");
    CHECK(m.view().editor.newText == "Sam rebuys $1");
    m.setCommand("raise 4 9");
    ed = m.view().editor;
    CHECK(ed.newText == "Mika raises to $9");
    CHECK(ed.potText == "Pot $3 → $12");
    m.setCommand("fold 6");
    CHECK(m.view().editor.error == "Not legal here: it is seat 4's turn, not seat 6's.");
    m.setCommand("raise 4 9");
    type(m, "{enter}");
    CHECK_FALSE(m.editorOpen());
    CHECK(m.session().events().back() == Event{Raise{3, 9}});
}

namespace {

const SeatView& seatView(const ScreenView& v, int seat) {
    for (const SeatView& s : v.seats) {
        if (s.seat == seat) return s;
    }
    FAIL("no seat " << seat);
    return v.seats.front();
}

void command(AppModel& m, const std::string& text) {
    m.openPalette(text);
    INFO(text << ": " << m.view().editor.error << m.view().editor.conflictText);
    REQUIRE(m.view().editor.canApply);
    REQUIRE_FALSE(m.applyEdit());
}

}  // namespace

TEST_CASE("sitting out, coming back and dead posts from the palette (M9)", "[app][tools][sitout]") {
    Model t;
    AppModel& m = t.m;
    type(m, "ah kd");

    // Hand 1, before the action: Dana posts a dead $1 by hand; Mika asks to sit out.
    command(m, "dead 5 1");
    CHECK(m.session().events().back() == Event{PostDead{4, 1}});
    CHECK(m.view().timeline.back().text == "Dana posts dead $1");
    command(m, "sitout 4");
    CHECK(m.session().events().back() == Event{SitOut{3}});
    CHECK(seatView(m.view(), 3).hint == "Sits out next hand");
    m.openPalette("sitout 4");
    CHECK_THAT(m.view().editor.conflictText + m.view().editor.error, ContainsSubstring("already sitting out"));
    type(m, "{esc}");
    type(m, "f f f f f");  // Mika, Dana, Sam, hero and Lee fold: Ori wins
    REQUIRE(m.session().state().complete);
    CHECK(m.session().state().finalPot == 3);  // both blinds matched ($1 each; the unmatched $1 returns) and the dead $1

    // Hand 2: Mika sits out and the big blind passes her.
    type(m, "{enter} {esc}");
    CHECK(m.session().table().seats[3].status == SeatStatus::SittingOut);
    CHECK(seatView(m.view(), 3).sittingOut);
    type(m, "f f f f");
    REQUIRE(m.session().state().complete);

    // Hand 3: the hint shows; nothing is posted for her. "back 4 wait", then "back 4".
    type(m, "{enter} {esc}");
    CHECK(m.session().table().seats[3].missedBlind);
    CHECK(seatView(m.view(), 3).hint == "May owe a blind");
    command(m, "back 4 wait");
    CHECK(seatView(m.view(), 3).hint == "Back next hand, waiting for the big blind · May owe a blind");
    command(m, "back 4");
    CHECK(m.session().events().back() == Event{SitIn{3, false}});
    CHECK(seatView(m.view(), 3).hint == "Back next hand · May owe a blind");
}
