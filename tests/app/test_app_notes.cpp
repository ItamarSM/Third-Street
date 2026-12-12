// M8b in the app: automatic and manual notes, session profit, End session.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <fstream>
#include <sstream>

#include "app/logic/app_model.h"

using namespace poker;
using namespace poker::app;
using Catch::Matchers::StartsWith;

namespace {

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

TableState tableWith(std::vector<std::string> names) {
    TableState t;
    t.config.stakes = {1, 2, 0, 0};
    t.config.seatCount = static_cast<int>(names.size());
    t.button = 0;
    for (std::size_t i = 0; i < names.size(); ++i) t.seats[i] = {names[i], 200, SeatStatus::Active, false};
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
            else FAIL("unknown key " << name);
            m.press(k);
            i = end;
            continue;
        }
        m.press({KeyPress::Kind::Text, keys[i]});
    }
}

// Heads-up: hero (button) A♥ K♦ checks it down; Ori bets 10 into 4 on the river, hero calls and
// Ori shows 3♥ 5♣: a river bluff.
void playBluffHand(AppModel& m) {
    type(m, "ah kd  c c  qs9d4c c c  2h c c  7s r10{enter} c  3h5c");
    REQUIRE(m.session().state().complete);
}

const OpponentPriors& priors() { return *data()->priors; }

}  // namespace

TEST_CASE("a shown bluff writes an automatic note that nudges the note stat", "[app][notes]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Ori"}), 1000));
    playBluffHand(m);
    m.selectSeat(1);
    const StatsView v = m.view().stats;
    REQUIRE(v.notes.size() == 1);
    CHECK(v.notes[0].title == "Auto · hand 1");
    CHECK(v.notes[0].automatic);
    CHECK(v.notes[0].text == "Bet $10 into $4 on the river and showed 3♥ 5♣ (high card, no made hand worth betting). Counted as a bluff.");
    CHECK_THAT(v.usedText, Catch::Matchers::ContainsSubstring("River bluffs 36% (from notes)"));
    const PlayerStats ori = *m.statsForSeat(1);
    CHECK(ori.noteCounts[0] == WeightedCount{1.0, 1.0});
}

TEST_CASE("deleting an automatic note removes its nudge exactly, and it stays deleted", "[app][notes]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Ori"}), 1000));
    playBluffHand(m);
    m.selectSeat(1);
    const auto noteId = m.view().stats.notes.at(0).id;
    const PlayerStats with = *m.statsForSeat(1);
    m.deleteNote(noteId);
    const PlayerStats without = *m.statsForSeat(1);
    // Exactly the stats of a player who never had the note.
    CHECK(without == makePlayerStats(with.name, with.hands, with.counts, priors(), 2));
    CHECK(m.view().stats.notes.empty());

    // Analysing the hand again (an edit that changes nothing) does not bring it back.
    const std::size_t last = m.session().events().size() - 1;
    const Event lastEvent = m.session().events().back();
    m.replaceEvent(last, lastEvent);
    CHECK(m.view().stats.notes.empty());
    const auto stored = m.session().database().handNotes(m.session().handId());
    REQUIRE(stored.size() == 1);
    CHECK(stored[0].dismissed);

    // A real edit that removes the bluff removes nothing more; one that keeps it keeps it dismissed.
    m.replaceEvent(last, Showdown{1, *parseCard("7h"), *parseCard("7c")});  // now a value overbet
    m.selectSeat(1);
    REQUIRE(m.view().stats.notes.size() == 1);
    CHECK_THAT(m.view().stats.notes[0].text, StartsWith("Bet $10 into $4 on the river, more than the pot"));
}

TEST_CASE("manual notes are shown but never change the stats", "[app][notes]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Ori"}), 1000));
    playBluffHand(m);
    m.selectSeat(1);
    const PlayerStats before = *m.statsForSeat(1);
    CHECK(m.addNote("   ") == std::optional<std::string>("Type the note first."));
    REQUIRE_FALSE(m.addNote("Tilts after losing a big pot."));
    m.selectSeat(1);
    const StatsView v = m.view().stats;
    REQUIRE(v.notes.size() == 2);
    CHECK(v.notes[0].title == "Note · hand 1");  // newest first
    CHECK(v.notes[0].text == "Tilts after losing a big pot.");
    CHECK_FALSE(v.notes[0].automatic);
    CHECK(*m.statsForSeat(1) == before);
    m.deleteNote(v.notes[0].id);
    m.selectSeat(1);
    CHECK(m.view().stats.notes.size() == 1);
    CHECK(m.session().database().allNotes().size() == 1);  // a manual note is really deleted
}

TEST_CASE("session profit equals the sum of hand results; rebuys count as buy-ins", "[app][profit]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    m.setClock([] { return std::int64_t{1000 + 3900}; });
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Lee", "Ori", "Mika", "Dana", "Sam"}), 1000));
    type(m, "ah kd  f f f r6{enter} f f");  // hero raises on the button and takes the blinds: +3
    type(m, "{enter} {esc} f f f f f");     // hand 2: hero folds, a walk
    type(m, "{enter} {esc}");               // hand 3: hero rebuys 100 mid-hand
    m.openPalette("rebuy 1 100");
    REQUIRE_FALSE(m.applyEdit());
    type(m, "f f f f f");
    REQUIRE(m.session().state().complete);

    const auto money = m.sessionMoney();
    Chips sum = 0;
    for (const auto& h : m.session().database().hands(m.session().sessionId())) sum += h.heroNet.value_or(0);
    CHECK(money.profit == sum);
    CHECK(money.profit == 3);
    CHECK(money.buyIns == 300);
    CHECK(money.hands == 3);
    const ProfitView p = m.view().profit;
    CHECK(p.text == "+$3 · +1.5 bb");
    CHECK(p.sub == "Session profit · 1h 05m · 3 hands");
    CHECK(p.trackedStack == 303);
    type(m, "{enter}");
    CHECK(m.session().table().seats[0].stack == 303);  // the stack hero starts the next hand with
}

TEST_CASE("End session saves the result and warns about a mismatch", "[app][profit]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    m.setClock([] { return std::int64_t{1000 + 3900}; });
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Lee", "Ori", "Mika", "Dana", "Sam"}), 1000));
    type(m, "ah kd  r6{enter}");
    m.openPalette("end 200");
    CHECK(m.view().editor.error == "Finish the current hand first (or undo it back to the blinds).");
    type(m, "{esc} f f f f f");  // close the palette; everyone folds to Mika
    REQUIRE(m.session().state().complete);

    m.openPalette("end 199");
    EditorView ed = m.view().editor;
    CHECK(ed.newText == "Ends the session: 1 hand in 1h 05m. Buy-ins $200, tracked stack $200 (profit $0, 0 bb). Cash-out $199.");
    CHECK(ed.conflictText == "Mismatch: you entered $199, but the tracked stack is $200 ($1 less). A missed rebuy, add-on or pot can "
                             "explain it; the session is saved with the amount you entered.");
    CHECK(ed.applyText == "End session");
    m.openPalette("end 200");
    CHECK(m.view().editor.conflictText.empty());
    m.openPalette("end 199");
    const storage::Id session = m.session().sessionId();
    REQUIRE_FALSE(m.applyEdit());
    CHECK_FALSE(m.session().hasHand());  // back to the new table screen
    const auto result = m.session().database().sessionResult(session);
    REQUIRE(result);
    CHECK(result->cashOut == 199);
    CHECK(result->buyIns == 200);
    CHECK(result->handsPlayed == 1);
    CHECK(result->durationSeconds == 3900);
    CHECK_FALSE(m.findUnfinishedHand());

    // A hand with only the blinds posted can be left behind.
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Lee", "Ori"}), 5000));
    m.openPalette("end 200");
    CHECK(m.view().editor.canApply);
}
