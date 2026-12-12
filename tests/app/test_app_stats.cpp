// M8a in the app: player records, identity across sessions, rename / merge / reset, the stats panel.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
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

int handsOf(const AppModel& m, int seat) {
    const auto s = m.statsForSeat(seat);
    return s ? s->hands : 0;
}

void apply(AppModel& m, const std::string& command) {
    m.openPalette(command);
    REQUIRE(m.view().editor.error.empty());
    REQUIRE(m.view().editor.canApply);
    REQUIRE_FALSE(m.applyEdit());
}

const std::vector<std::string> kNames{"You", "Lee", "Ori", "Mika", "Dana", "Sam"};

}  // namespace

TEST_CASE("stats count finished hands, across sessions by name", "[app][stats]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith(kNames), 1000));
    type(m, "{esc} r6{enter}");  // Mika (UTG) raises
    CHECK(handsOf(m, 3) == 0);   // the hand is not finished
    type(m, "f f f f f");        // everyone folds to Mika
    REQUIRE(m.session().state().complete);
    const auto mika = m.statsForSeat(3);
    REQUIRE(mika);
    CHECK(mika->name == "Mika");
    CHECK(mika->hands == 1);
    CHECK(mika->counts[static_cast<std::size_t>(Stat::Pfr)] == StatCount{1, 1});

    // A new session: Mika sits in another seat, and is the same player ("mika" ignoring case).
    REQUIRE_FALSE(m.startTable(tableWith({"You", "MIKA", "Ori", "Kim", "Dana", "Sam"}), 2000));
    CHECK(handsOf(m, 1) == 1);
    CHECK(handsOf(m, 3) == 0);  // Kim is new
}

TEST_CASE("unnamed seats are tracked per session only", "[app][stats]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Seat 2", "Seat 3", "Seat 4", "Seat 5", "Seat 6"}), 1000));
    type(m, "{esc} r6{enter} f f f f f");
    CHECK(handsOf(m, 3) == 1);
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Seat 2", "Seat 3", "Seat 4", "Seat 5", "Seat 6"}), 2000));
    CHECK(handsOf(m, 3) == 0);  // another session's "Seat 4" is someone else
}

TEST_CASE("editing a finished hand recounts it exactly", "[app][stats]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith(kNames), 1000));
    type(m, "{esc} r6{enter} f f f f f");
    const auto before = *m.statsForSeat(3);

    // Dana calls instead of folding: the hand is no longer finished, so it stops counting.
    m.replaceEvent(3, Call{4});
    CHECK_FALSE(m.session().state().complete);
    CHECK(handsOf(m, 3) == 0);
    // Put the fold back: the same counts as before.
    m.replaceEvent(3, Fold{4});
    REQUIRE(m.session().state().complete);
    CHECK(*m.statsForSeat(3) == before);
}

TEST_CASE("rename, merge and reset a player", "[app][stats]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith(kNames), 1000));
    type(m, "{esc} r6{enter} f f f f f");

    m.openPalette("rename Mika to Mikka");
    CHECK(m.view().editor.newText == "Renames Mika to Mikka in every session (1 finished hand).");
    type(m, "{enter}");
    CHECK_FALSE(m.editorOpen());
    CHECK(m.session().table().seats[3].name == "Mikka");
    CHECK(m.view().seats[3].name == "Mikka");
    CHECK(m.statsForSeat(3)->name == "Mikka");
    CHECK(handsOf(m, 3) == 1);

    m.openPalette("rename Mikka to Sam");
    CHECK(m.view().editor.error == "“Sam” already exists: use merge Mikka into Sam.");
    m.openPalette("rename Zed to X");
    CHECK(m.view().editor.error == "No player named “Zed”.");
    m.openPalette("merge Mikka into");
    CHECK(m.view().editor.error == "Type the player to merge into after “into”.");
    m.closeEditor();

    // Another session with "Mik", who is the same person: merge Mik into Mikka.
    REQUIRE_FALSE(m.startTable(tableWith({"You", "Lee", "Ori", "Mik", "Dana", "Sam"}), 2000));
    type(m, "{esc} r6{enter} f f f f f");
    CHECK(handsOf(m, 3) == 1);
    m.openPalette("merge Mik into Mikka");
    CHECK(m.view().editor.newText == "Merges Mik into Mikka: Mikka's stats will include Mik's 1 finished hand.");
    REQUIRE_FALSE(m.applyEdit());
    CHECK(handsOf(m, 3) == 2);
    CHECK(m.session().table().seats[3].name == "Mikka");

    // Reset from a fresh hand: the earlier hands move to an archive, which can be merged back.
    type(m, "{enter}");
    apply(m, "reset Mikka");
    CHECK(handsOf(m, 3) == 0);
    CHECK(m.session().table().seats[3].name == "Mikka");  // the seat keeps its name
    apply(m, "merge Mikka (before reset 1) into Mikka");
    CHECK(handsOf(m, 3) == 2);
}

TEST_CASE("the stats panel shows counts with their chances, and what the advice uses", "[app][stats]") {
    AppModel m{storage::Database::open(":memory:"), data(), nullptr};
    REQUIRE_FALSE(m.startTable(tableWith(kNames), 1000));
    m.selectSeat(3);
    CHECK(m.view().stats.handsText == "0 hands seen");
    CHECK_THAT(m.view().stats.emptyText, StartsWith("No finished hands yet."));
    type(m, "{esc} r6{enter} f f f f f");
    m.selectSeat(3);
    const StatsView v = m.view().stats;
    CHECK(v.handsText == "1 hand seen");
    REQUIRE(v.chips.size() == 8);
    CHECK(v.chips[0] == "VPIP 100% (1/1)");
    CHECK(v.chips[1] == "PFR 100% (1/1)");
    CHECK(v.chips[2] == "3-bet –");
    CHECK_THAT(v.usedText, StartsWith("Used by the advice, shrunk toward placeholder priors: VPIP 30% · PFR 22%"));
    CHECK(v.emptyText.empty());
}

TEST_CASE("start-up time of the stats book with 1,000 finished hands", "[.benchmark][app][stats]") {
    auto db = storage::Database::open(":memory:");
    const TableState t = tableWith(kNames);
    const storage::Id session = db.createSession(t.config, storage::Mode::Study, 1);
    const std::vector<Event> hand{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 6}, Fold{4}, Fold{5}, Fold{0}, Fold{1}, Fold{2}};
    for (int i = 1; i <= 1000; ++i) db.saveHand(session, i, t, hand);
    PlayerBook book;
    const auto start = std::chrono::steady_clock::now();
    book.rebuild(db);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    WARN("rebuilding the stats book from 1000 hands took " << ms << " ms");
    CHECK(book.handsCounted() == 1000);
}
