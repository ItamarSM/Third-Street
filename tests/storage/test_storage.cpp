// M3 storage tests: schema version, event encoding, hand round trips (golden and random),
// edits, transactions, notes, results, and persistence to a file.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sqlite3.h>

#include <filesystem>
#include <random>
#include <set>

#include "../state/golden.h"
#include "../state/random_hands.h"
#include "core/state/edit.h"
#include "core/storage/database.h"
#include "core/storage/event_codec.h"

using namespace poker;
using namespace poker::storage;
using namespace poker::testing;

namespace {

const Stakes kOneTwo{.smallBlind = 1, .bigBlind = 2};

// A database file in the system temp folder, deleted at the end of the test.
struct TempFile {
    std::filesystem::path path;
    TempFile() {
        static std::mt19937_64 rng(std::random_device{}());
        path = std::filesystem::temp_directory_path() /
               ("poker_advisor_test_" + std::to_string(rng()) + ".db");
    }
    ~TempFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

// Runs raw SQL on a database file, for setting up broken or foreign files.
void rawExec(const std::filesystem::path& path, const char* sql) {
    sqlite3* db = nullptr;
    REQUIRE(sqlite3_open(path.string().c_str(), &db) == SQLITE_OK);
    char* err = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &err);
    INFO((err ? err : ""));
    sqlite3_free(err);
    sqlite3_close(db);
    REQUIRE(rc == SQLITE_OK);
}

// Every event type, with the optional variants (dead small blind, split winners).
std::vector<Event> everyEventType() {
    return {
        PostBlind{1, 1},
        Ante{2, 1},
        Straddle{3, 4},
        DealHero{card("Ah"), card("Kd")},
        Fold{4},
        Check{5},
        Call{6},
        Bet{0, 25},
        Raise{1, 75},
        AllIn{2},
        Board{{card("Qh"), card("Jd"), card("3c")}},
        Board{{card("2s")}},
        Showdown{3, card("Ts"), card("9s")},
        AwardPot{1, {0, 2}},
        AwardPot{0, {5}},
        SitDown{7, "Dana, \"the rock\"", 150},
        StandUp{8},
        SetButton{2},
        SetBlinds{3, 4},
        SetBlinds{-1, 4},
        MoveSeat{1, 8},
        Rebuy{0, 100},
        AddOn{1, 50},
        PostDead{3, 1},
        SitOut{4},
        SitIn{4, false},
        SitIn{5, true},
    };
}

void checkSameHand(const LoadedHand& loaded, const TableState& table, std::span<const Event> events) {
    CHECK(loaded.table == table);
    CHECK(loaded.events == std::vector<Event>(events.begin(), events.end()));
    const ReplayResult expected = replay(table, events);
    CHECK(loaded.replay.state == expected.state);
    CHECK(loaded.replay.conflict == expected.conflict);
    CHECK(loaded.replay.applied == expected.applied);
}

}  // namespace

TEST_CASE("the schema version is stored and kept when the file is reopened", "[storage]") {
    TempFile file;
    {
        Database db = Database::open(file.path.string());
        CHECK(db.schemaVersion() == Database::kSchemaVersion);
        CHECK(Database::kSchemaVersion == 3);
    }
    sqlite3* raw = nullptr;
    REQUIRE(sqlite3_open(file.path.string().c_str(), &raw) == SQLITE_OK);
    sqlite3_stmt* stmt = nullptr;
    REQUIRE(sqlite3_prepare_v2(raw, "PRAGMA user_version", -1, &stmt, nullptr) == SQLITE_OK);
    REQUIRE(sqlite3_step(stmt) == SQLITE_ROW);
    CHECK(sqlite3_column_int(stmt, 0) == 3);
    sqlite3_finalize(stmt);
    sqlite3_close(raw);

    Database again = Database::open(file.path.string());
    CHECK(again.schemaVersion() == 3);
}

TEST_CASE("a database from a newer version of the app is refused", "[storage]") {
    TempFile file;
    rawExec(file.path, "PRAGMA user_version = 4");
    try {
        Database::open(file.path.string());
        FAIL("expected StorageError");
    } catch (const StorageError& e) {
        CHECK(std::string(e.what()) ==
              "this database was made by a newer version of the app (schema 4); this version "
              "supports schema 3 and older");
    }
}

TEST_CASE("a SQLite file not made by this app is refused", "[storage]") {
    TempFile file;
    rawExec(file.path, "CREATE TABLE something_else (x INTEGER)");
    CHECK_THROWS_WITH(Database::open(file.path.string()),
                      "the file is a database, but not one made by this app");
}

TEST_CASE("every event type encodes and decodes unchanged", "[storage][codec]") {
    const std::vector<Event> events = everyEventType();
    std::set<std::size_t> kinds;
    for (const Event& e : events) {
        kinds.insert(e.index());
        INFO(describe(e));
        CHECK(decodeEvent(encodeEvent(e)) == e);
    }
    CHECK(kinds.size() == std::variant_size_v<Event>);  // all 20 types covered

    CHECK(encodeEvent(SetBlinds{-1, 4}) == EventRow{"SetBlinds", 4, std::nullopt, {}, {}, {}});
    CHECK(encodeEvent(AwardPot{1, {0, 2}}) == EventRow{"AwardPot", 1, {}, {}, {}, "0,2"});
    CHECK(encodeEvent(Board{{card("Qh"), card("Jd"), card("3c")}}) ==
          EventRow{"Board", {}, {}, {}, "QhJd3c", {}});
}

TEST_CASE("invalid stored events are rejected with a reason", "[storage][codec]") {
    CHECK_THROWS_WITH(decodeEvent({"Bogus", 1, {}, {}, {}, {}}),
                      "stored Bogus event is invalid: unknown type 'Bogus'");
    CHECK_THROWS_WITH(decodeEvent({"Fold", {}, {}, {}, {}, {}}),
                      "stored Fold event is invalid: seat is missing");
    CHECK_THROWS_WITH(decodeEvent({"Raise", 1, {}, {}, {}, {}}),
                      "stored Raise event is invalid: amount is missing");
    CHECK_THROWS_WITH(decodeEvent({"DealHero", {}, {}, {}, "AhKx", {}}),
                      "stored DealHero event is invalid: cards 'AhKx' cannot be read");
    CHECK_THROWS_WITH(decodeEvent({"DealHero", {}, {}, {}, "AhKdQs", {}}),
                      "stored DealHero event is invalid: expected 2 cards");
    CHECK_THROWS_WITH(decodeEvent({"AwardPot", 0, {}, {}, {}, "0,"}),
                      "stored AwardPot event is invalid: winners '0,' cannot be read");
    CHECK_THROWS_WITH(decodeEvent({"MoveSeat", 1, {}, {}, {}, {}}),
                      "stored MoveSeat event is invalid: to is missing");
}

TEST_CASE("every event type survives a save and load", "[storage]") {
    Database db = Database::open(":memory:");
    const TableState table = makeTable({100, 100, 100, 100, 100, 100, 100, 0, 0}, 0, kOneTwo);
    const Id session = db.createSession(table.config, Mode::Study, 1'700'000'000);
    const std::vector<Event> events = everyEventType();  // not a legal hand: replay reports it
    const Id hand = db.saveHand(session, 1, table, events);
    const LoadedHand loaded = db.loadHand(hand);
    checkSameHand(loaded, table, events);
    CHECK(loaded.replay.conflict.has_value());
}

TEST_CASE("golden hands round-trip with the same replayed state", "[storage]") {
    Database db = Database::open(":memory:");

    SECTION("sitting out, coming back and a dead post (M9)") {
        TableState table = makeTable({100, 100, 100, 100}, 0, kOneTwo);
        table.seats[3].status = SeatStatus::SittingOut;
        table.seats[3].missedBlind = true;
        // Seat 4 comes back; seat 3 sits out, then waits for the big blind: seats 1, 2 and 4 play.
        const std::vector<Event> events{SitIn{3}, SitOut{2}, SitIn{2, true}, PostBlind{1, 1}, PostBlind{3, 2},
                                        PostDead{0, 1}, SitOut{1}, Fold{0}, Fold{1}};
        const Id session = db.createSession(table.config, Mode::Study, 1);
        const Id hand = db.saveHand(session, 3, table, events);
        const LoadedHand loaded = db.loadHand(hand);
        checkSameHand(loaded, table, events);
        CHECK_FALSE(loaded.replay.conflict.has_value());
        REQUIRE(loaded.replay.state.complete);
        CHECK(loaded.replay.state.seat(1).pendingStatus == SeatStatus::SittingOut);
        CHECK(loaded.table.seats[3].missedBlind);
    }

    SECTION("side pots with showdown (golden 6)") {
        const TableState table = makeTable({30, 61, 101, 200, 200}, 0, kOneTwo, 3);
        const std::vector<Event> events{
            PostBlind{1, 1}, PostBlind{2, 2}, DealHero{card("2h"), card("2c")}, Raise{3, 5},
            Call{4},         AllIn{0},        AllIn{1},                         AllIn{2},
            Call{3},         Fold{4},         board("Ts Js Qd"),                board("2d"),
            board("3c"),     Showdown{0, card("Ah"), card("Kd")},
            Showdown{2, card("Ac"), card("Kc")}, Showdown{1, card("9h"), card("8h")}};
        const Id session = db.createSession(table.config, Mode::Study, 1);
        const Id hand = db.saveHand(session, 7, table, events);
        const LoadedHand loaded = db.loadHand(hand);
        checkSameHand(loaded, table, events);
        REQUIRE(loaded.replay.state.complete);

        const std::vector<HandSummary> list = db.hands(session);
        REQUIRE(list.size() == 1);
        CHECK(list[0].handNumber == 7);
        CHECK(list[0].heroCards == std::array<Card, 2>{card("2h"), card("2c")});
        CHECK(list[0].board == *parseCards("TsJsQd2d3c"));
        CHECK(list[0].complete);
        CHECK(list[0].heroNet == -101);  // hero put in 101 and lost
    }
    SECTION("a corrected button and table events, with a waiting player and missed blind") {
        TableState table = makeTable({100, 100, 100, 100, 0}, 0, kOneTwo);
        table.seats[3].status = SeatStatus::SittingOut;
        table.seats[3].missedBlind = true;
        const std::vector<Event> events{SitDown{4, "New", 80}, Rebuy{2, 50}, SetButton{1},
                                        PostBlind{2, 1}, PostBlind{0, 2}, Fold{1}, StandUp{0}};
        const Id session = db.createSession(table.config, Mode::Live, 1);
        const Id hand = db.saveHand(session, 1, table, events);
        checkSameHand(db.loadHand(hand), table, events);
    }
}

TEST_CASE("random hands round-trip with the same replayed state", "[storage][property]") {
    Database db = Database::open(":memory:");
    Rng rng(555);
    for (int n = 0; n < 300; ++n) {
        INFO("hand " << n);
        const RandomHand h = playRandomHand(rng);
        const Id session = db.createSession(h.table.config, Mode::Study, n);
        const Id hand = db.saveHand(session, 1, h.table, h.events);
        const LoadedHand loaded = db.loadHand(hand);
        REQUIRE(loaded.table == h.table);
        REQUIRE(loaded.events == h.events);
        REQUIRE(loaded.replay.state == h.final);
        const HandSummary summary = db.hands(session).at(0);
        CHECK(summary.complete);
        CHECK(summary.board == h.final.board);
    }
}

TEST_CASE("append, undo and rewrite keep the stored hand equal to the edited one", "[storage]") {
    Database db = Database::open(":memory:");
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo);
    const Id session = db.createSession(table.config, Mode::Study, 1);
    const Id hand = db.saveHand(session, 1, table, {});

    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{0, 6}, Call{1},
                                    Raise{2, 10},    Call{0},         Call{1}};
    for (const Event& e : events) {
        db.appendEvent(hand, e);
    }
    checkSameHand(db.loadHand(hand), table, events);

    db.undoLastEvent(hand);
    checkSameHand(db.loadHand(hand), table, std::span(events).first(6));
    db.appendEvent(hand, events.back());
    checkSameHand(db.loadHand(hand), table, events);

    // Store the result of an edit: the raise to 6 becomes 8, which makes the re-raise illegal.
    const EditResult edit = replaceEvent(table, events, 2, Raise{0, 8});
    db.rewriteEvents(hand, edit.result.events);
    const LoadedHand loaded = db.loadHand(hand);
    CHECK(loaded.events == edit.result.events);
    CHECK(loaded.replay.conflict == edit.result.conflict);
    CHECK(loaded.replay.state == edit.result.state);

    db.rewriteEvents(hand, {});
    CHECK_THROWS_WITH(db.undoLastEvent(hand), "an event to undo in hand " + std::to_string(hand) + " not found");
    CHECK_THROWS_AS(db.rewriteEvents(999, events), StorageError);
}

TEST_CASE("a failed save leaves nothing behind", "[storage]") {
    Database db = Database::open(":memory:");
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo);
    const Id session = db.createSession(table.config, Mode::Study, 1);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}};

    // The hand row goes in first; seat 2's player id does not exist, so the seat insert fails
    // and the whole save must roll back.
    SeatPlayers players{};
    players[1] = 12345;
    CHECK_THROWS_AS(db.saveHand(session, 1, table, events, players), StorageError);
    CHECK(db.hands(session).empty());

    // The same hand number can then be saved normally.
    const Id hand = db.saveHand(session, 1, table, events);
    CHECK(db.hands(session).size() == 1);
    CHECK_THROWS_AS(db.saveHand(session, 1, table, events), StorageError);  // duplicate number
    CHECK(db.loadHand(hand).events.size() == 2);

    TableState other = table;
    other.config.stakes.bigBlind = 4;
    CHECK_THROWS_WITH(db.saveHand(session, 2, other, events),
                      "the hand's table config does not match its session");
}

TEST_CASE("a corrupt stored event names its hand and index", "[storage]") {
    TempFile file;
    Id hand = 0;
    {
        Database db = Database::open(file.path.string());
        const TableState table = makeTable({100, 100, 100}, 0, kOneTwo);
        const Id session = db.createSession(table.config, Mode::Study, 1);
        hand = db.saveHand(session, 1, table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Fold{0}});
    }
    rawExec(file.path, "UPDATE events SET type = 'Bogus' WHERE idx = 2");
    Database db = Database::open(file.path.string());
    CHECK_THROWS_WITH(db.loadHand(hand), "hand " + std::to_string(hand) +
                                             ", event 2: stored Bogus event is invalid: unknown "
                                             "type 'Bogus'");
}

TEST_CASE("players, notes, session results and deleting a session", "[storage]") {
    Database db = Database::open(":memory:");
    const TableState table = makeTable({100, 100, 100}, 0, kOneTwo, 0);
    const Id session = db.createSession(table.config, Mode::Live, 1'700'000'000);
    REQUIRE(db.session(session).has_value());
    CHECK(db.session(session)->mode == Mode::Live);
    CHECK(db.session(session)->config == table.config);
    CHECK(db.sessions().size() == 1);
    CHECK_FALSE(db.session(999).has_value());

    const Id alice = db.addPlayer(session, 1, "Alice", "tilt");
    const Id bob = db.addPlayer(session, 2, "Bob");
    CHECK(db.players(session) ==
          std::vector<PlayerRecord>{{alice, session, 1, "Alice", "tilt"}, {bob, session, 2, "Bob", ""}});

    SeatPlayers seats{};
    seats[1] = alice;
    seats[2] = bob;
    const Id hand = db.saveHand(session, 1, table, std::vector<Event>{PostBlind{1, 1}}, seats);
    CHECK(db.loadHand(hand).players == seats);

    NoteRecord note{0, alice, hand, 0, NoteSource::Auto, "bluffed river", 0.05,
                    "raised big on the river, showed no value hand", 1'700'000'100};
    note.id = db.addNote(note);
    const Id userNote = db.addNote({0, alice, std::nullopt, std::nullopt, NoteSource::User, "tag", 0,
                                    "free text", 1'700'000'200});
    REQUIRE(db.notes(alice).size() == 2);
    CHECK(db.notes(alice)[0] == note);
    db.deleteNote(userNote);
    CHECK(db.notes(alice) == std::vector<NoteRecord>{note});
    CHECK_THROWS_AS(db.deleteNote(userNote), StorageError);

    CHECK_FALSE(db.sessionResult(session).has_value());
    db.saveSessionResult({session, 200, 350, 42, 3600});
    db.saveSessionResult({session, 300, 350, 43, 3700});  // updates
    CHECK(db.sessionResult(session) == SessionResultRecord{session, 300, 350, 43, 3700});

    db.deleteSession(session);
    CHECK(db.sessions().empty());
    CHECK(db.players(session).empty());
    CHECK(db.notes(alice).empty());
    CHECK_THROWS_AS(db.loadHand(hand), StorageError);
    CHECK_FALSE(db.sessionResult(session).has_value());
}

TEST_CASE("an invalid table config cannot start a session", "[storage]") {
    Database db = Database::open(":memory:");
    TableConfig config;
    config.seatCount = 12;
    CHECK_THROWS_WITH(db.createSession(config, Mode::Study, 0),
                      "invalid table config: seat count must be between 2 and 9");
}

TEST_CASE("hands persist in a file across closing and reopening", "[storage]") {
    TempFile file;
    const TableState table = makeTable({100, 100}, 0, kOneTwo);
    const std::vector<Event> events{PostBlind{0, 1}, PostBlind{1, 2}, Raise{0, 6}, Fold{1}};
    Id hand = 0;
    {
        Database db = Database::open(file.path.string());
        const Id session = db.createSession(table.config, Mode::Study, 1);
        hand = db.saveHand(session, 1, table, events);
    }
    Database db = Database::open(file.path.string());
    checkSameHand(db.loadHand(hand), table, events);
    CHECK(db.loadHand(hand).replay.state.complete);
}

namespace {

int rawCount(const std::string& path, const char* sql) {
    sqlite3* db = nullptr;
    REQUIRE(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
    sqlite3_stmt* stmt = nullptr;
    REQUIRE(sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK);
    REQUIRE(sqlite3_step(stmt) == SQLITE_ROW);
    const int n = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return n;
}

// Turns a current database back into a version 1 file: the notes table without `dismissed`.
// (Rebuilt rather than ALTER TABLE ... DROP COLUMN, which older system SQLite lacks.)
void downgradeToVersion1(const std::filesystem::path& path) {
    rawExec(path,
            "PRAGMA foreign_keys = OFF;"
            "DROP TABLE IF EXISTS advice_log;"
            "CREATE TABLE notes_v1 (id INTEGER PRIMARY KEY, player_id INTEGER NOT NULL REFERENCES players(id) ON DELETE CASCADE,"
            " hand_id INTEGER REFERENCES hands(id) ON DELETE CASCADE, event_index INTEGER,"
            " source TEXT NOT NULL CHECK (source IN ('auto', 'user')), label TEXT NOT NULL, nudge REAL NOT NULL DEFAULT 0,"
            " text TEXT NOT NULL DEFAULT '', created_at INTEGER NOT NULL);"
            "INSERT INTO notes_v1 SELECT id, player_id, hand_id, event_index, source, label, nudge, text, created_at FROM player_notes;"
            "DROP TABLE player_notes; ALTER TABLE notes_v1 RENAME TO player_notes;"
            "CREATE INDEX notes_by_player ON player_notes(player_id);"
            "PRAGMA user_version = 1;");
}

}  // namespace

TEST_CASE("upgrading a version 1 database backs it up and keeps every hand, event and note", "[storage][migration]") {
    TempFile file;
    const std::string path = file.path.string();
    const TableState table = makeTable({100, 100, 100, 100, 0, 0, 0, 0, 0}, 0, kOneTwo);
    std::vector<SessionRecord> sessions;
    std::vector<PlayerRecord> players;
    std::vector<LoadedHand> hands;
    std::vector<NoteRecord> notes;
    {
        Database db = Database::open(path);
        const Id session = db.createSession(table.config, Mode::Study, 1'700'000'000);
        const Id lee = db.addPlayer(session, 1, "Lee");
        const Id ori = db.addPlayer(session, 2, "Ori");
        SeatPlayers seats{};
        seats[1] = lee;
        seats[2] = ori;
        const Id h1 = db.saveHand(session, 1, table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Fold{3}, Fold{0}, Fold{1}}, seats);
        const Id h2 = db.saveHand(session, 2, table, everyEventType(), seats);
        db.addNote({0, lee, h1, 4, NoteSource::Auto, "river_bluff", 1.0, "Bet big on the river and showed nothing.", 1'700'000'100});
        db.addNote({0, ori, std::nullopt, std::nullopt, NoteSource::User, "note", 0.0, "Tilts after losing a big pot.", 1'700'000'200});
        db.saveSessionResult({session, 100, 140, 2, 3600});
        sessions = db.sessions();
        players = db.players(session);
        hands = {db.loadHand(h1), db.loadHand(h2)};
        notes = db.notes(lee);
        const auto oriNotes = db.notes(ori);
        notes.insert(notes.end(), oriNotes.begin(), oriNotes.end());
    }
    downgradeToVersion1(file.path);
    REQUIRE(rawCount(path, "PRAGMA user_version") == 1);
    const int events = rawCount(path, "SELECT count(*) FROM events");

    Database db = Database::open(path);
    CHECK(db.schemaVersion() == 3);
    REQUIRE(db.backupPath());
    const std::string backup = *db.backupPath();
    CHECK(backup == path + ".schema-v1-backup");
    REQUIRE(std::filesystem::exists(backup));
    // The backup is the version 1 file as it was.
    CHECK(rawCount(backup, "PRAGMA user_version") == 1);
    CHECK(rawCount(backup, "SELECT count(*) FROM events") == events);
    CHECK(rawCount(backup, "SELECT count(*) FROM player_notes") == 2);

    // Everything is still there, and no note is dismissed.
    CHECK(db.sessions() == sessions);
    CHECK(db.players(sessions[0].id) == players);
    for (const LoadedHand& before : hands) {
        const LoadedHand after = db.loadHand(before.id);
        CHECK(after.events == before.events);
        CHECK(after.table == before.table);
        CHECK(after.players == before.players);
    }
    std::vector<NoteRecord> after = db.notes(players[0].id);
    const auto oriAfter = db.notes(players[1].id);
    after.insert(after.end(), oriAfter.begin(), oriAfter.end());
    CHECK(after == notes);
    CHECK(rawCount(path, "SELECT count(*) FROM events") == events);
    CHECK(db.sessionResult(sessions[0].id)->cashOut == 140);

    // Dismissing works on the upgraded file; reopening an up-to-date file makes no backup.
    db.dismissNote(after[0].id);
    CHECK(db.notes(players[0].id)[0].dismissed);
    CHECK_FALSE(Database::open(path).backupPath());

    // A second upgrade does not overwrite the first backup.
    downgradeToVersion1(file.path);
    CHECK(*Database::open(path).backupPath() == path + ".schema-v1-backup-2");
    std::filesystem::remove(backup);
    std::filesystem::remove(path + ".schema-v1-backup-2");
}

TEST_CASE("a hand's automatic notes can be replaced, keeping the dismissed ones", "[storage]") {
    Database db = Database::open(":memory:");
    const TableState table = makeTable({100, 100, 100, 0, 0, 0, 0, 0, 0}, 0, kOneTwo);
    const Id session = db.createSession(table.config, Mode::Study, 1);
    const Id lee = db.addPlayer(session, 1, "Lee");
    const Id hand = db.saveHand(session, 1, table, std::vector<Event>{});
    const Id kept = db.addNote({0, lee, hand, 1, NoteSource::Auto, "slow_play", 1.0, "a", 1});
    const Id gone = db.addNote({0, lee, hand, 2, NoteSource::Auto, "river_bluff", 1.0, "b", 1});
    const Id user = db.addNote({0, lee, hand, std::nullopt, NoteSource::User, "note", 0.0, "c", 1});
    db.dismissNote(kept);
    db.deleteAutoNotes(hand);
    std::vector<Id> left;
    for (const auto& n : db.handNotes(hand)) left.push_back(n.id);
    CHECK(left == std::vector<Id>{kept, user});  // the dismissed note and the user note stay
    (void)gone;
    const auto all = db.allNotes();
    REQUIRE(all.size() == 2);
    CHECK(all[0].handNumber == 1);
}

// ---------------------------------------------------------------------------------------------
// Schema version 3: the advice log (M10a).

namespace {

Advice sampleAdvice() {
    Advice a;
    a.action = AdviceAction::Raise;
    a.amount = 15;
    a.potFraction = 2.0 / 3.0;
    a.mix = {{AdviceAction::Raise, 15, 0.7}, {AdviceAction::Call, 4, 0.3}};
    a.equity = 0.4567891234;
    a.requiredEquity = 1.0 / 3.0;
    a.equityExact = false;
    a.equityTrials = 20000;
    a.equityStandardError = 0.0035;
    a.confidence = Confidence::Medium;
    a.confidenceNotes = {"first note", "second, with a comma"};
    a.reason = "Approximate chart (simplified game: no betting after the flop): raise to 15 with AKo from BTN.";
    a.basis = AdviceBasis::StrategyTable;
    a.strategySource = StrategySource::Approximate;
    a.strategyTable = "hu_preflop_approximate";
    a.strategyVersion = 1;
    a.placeholder = false;
    a.tendency = "Lee folds to 3-bets often";
    return a;
}

std::vector<int> loggedIndexes(const Database& db, Id hand) {
    std::vector<int> out;
    for (const auto& r : db.adviceLog(hand)) out.push_back(r.eventIndex);
    return out;
}

// Turns a current database back into a version 2 file: no advice log.
void downgradeToVersion2(const std::filesystem::path& path) {
    rawExec(path, "DROP TABLE advice_log; PRAGMA user_version = 2;");
}

}  // namespace

TEST_CASE("advice log rows round-trip exactly", "[storage][advicelog]") {
    Database db = Database::open(":memory:");
    const TableState table = makeTable({100, 100, 0, 0, 0, 0, 0, 0, 0}, 0, kOneTwo);
    const Id session = db.createSession(table.config, Mode::Study, 1);
    const Id hand = db.saveHand(session, 1, table, std::vector<Event>{});
    const Advice a = sampleAdvice();
    db.logAdvice(hand, 4, a, "0.1.0", 1'700'000'000);
    Advice plain;  // equity advice with no optional fields
    plain.action = AdviceAction::Fold;
    plain.reason = "Fold: 20% equity, 33% needed.";
    db.logAdvice(hand, 2, plain, "0.1.0", 1'700'000'001);
    const auto rows = db.adviceLog(hand);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].eventIndex == 2);  // by event index
    CHECK(rows[0].advice == plain);
    CHECK(rows[1].advice == a);
    CHECK(rows[1].appVersion == "0.1.0");
    CHECK(rows[1].createdAt == 1'700'000'000);
    CHECK_FALSE(rows[1].outdated);
    // Logging the same decision again replaces the row.
    Advice again = a;
    again.amount = 20;
    db.logAdvice(hand, 4, again, "0.1.0", 1'700'000'002);
    CHECK(db.adviceLog(hand).size() == 2);
    CHECK(db.adviceLog(hand)[1].advice.amount == 20);
    // Deleting the session deletes its log.
    db.deleteSession(session);
    CHECK(db.adviceLog(hand).empty());
}

TEST_CASE("the advice log follows edits: delete, keep, move and mark outdated", "[storage][advicelog]") {
    Database db = Database::open(":memory:");
    const TableState table = makeTable({100, 100, 0, 0, 0, 0, 0, 0, 0}, 0, kOneTwo);
    const Id session = db.createSession(table.config, Mode::Study, 1);
    const Id hand = db.saveHand(session, 1, table, std::vector<Event>{});
    const auto reset = [&] {
        db.adjustAdviceLog(hand, {0, 100, 0, std::nullopt});  // delete everything
        for (const int i : {3, 5, 8}) db.logAdvice(hand, i, sampleAdvice(), "v", 1);
    };
    const auto outdated = [&] {
        std::vector<bool> out;
        for (const auto& r : db.adviceLog(hand)) out.push_back(r.outdated);
        return out;
    };

    reset();  // undo of the last event (index 8): its row goes
    db.adjustAdviceLog(hand, {8, 9, -1, std::nullopt});
    CHECK(loggedIndexes(db, hand) == std::vector<int>{3, 5});
    CHECK(outdated() == std::vector<bool>{false, false});

    reset();  // an event inserted at 4: later rows move up and are outdated
    db.adjustAdviceLog(hand, {4, 4, 1, std::nullopt});
    CHECK(loggedIndexes(db, hand) == std::vector<int>{3, 6, 9});
    CHECK(outdated() == std::vector<bool>{false, true, true});

    reset();  // the event at 5 (hero's action) erased: its row goes, later ones move down
    db.adjustAdviceLog(hand, {5, 6, -1, std::nullopt});
    CHECK(loggedIndexes(db, hand) == std::vector<int>{3, 7});
    CHECK(outdated() == std::vector<bool>{false, true});

    reset();  // hero's action at 5 replaced by another action of hero's: kept as it was
    db.adjustAdviceLog(hand, {5, 6, 0, 5});
    CHECK(loggedIndexes(db, hand) == std::vector<int>{3, 5, 8});
    CHECK(outdated() == std::vector<bool>{false, false, true});
}

TEST_CASE("upgrading a version 2 database backs it up and keeps hands, events, notes and players", "[storage][migration]") {
    TempFile file;
    const std::string path = file.path.string();
    const TableState table = makeTable({100, 100, 100, 100, 0, 0, 0, 0, 0}, 0, kOneTwo);
    std::vector<SessionRecord> sessions;
    std::vector<PlayerRecord> players;
    std::vector<LoadedHand> hands;
    std::vector<NoteListing> notes;
    {
        Database db = Database::open(path);
        const Id session = db.createSession(table.config, Mode::Study, 1'700'000'000);
        const Id lee = db.addPlayer(session, 1, "Lee");
        const Id ori = db.addPlayer(session, 2, "Ori");
        SeatPlayers seats{};
        seats[1] = lee;
        seats[2] = ori;
        const Id h1 = db.saveHand(session, 1, table, std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Fold{3}, Fold{0}, Fold{1}}, seats);
        const Id h2 = db.saveHand(session, 2, table, everyEventType(), seats);
        db.addNote({0, lee, h1, 4, NoteSource::Auto, "river_bluff", 1.0, "Bet big on the river and showed nothing.", 1'700'000'100});
        const Id dismissed = db.addNote({0, ori, h1, std::nullopt, NoteSource::Auto, "slow_play", 1.0, "Slow-played.", 1'700'000'150});
        db.dismissNote(dismissed);
        db.addNote({0, ori, std::nullopt, std::nullopt, NoteSource::User, "note", 0.0, "Tilts after losing a big pot.", 1'700'000'200});
        db.saveSessionResult({session, 100, 140, 2, 3600});
        sessions = db.sessions();
        players = db.allPlayers();
        hands = {db.loadHand(h1), db.loadHand(h2)};
        notes = db.allNotes();
    }
    downgradeToVersion2(file.path);
    REQUIRE(rawCount(path, "PRAGMA user_version") == 2);
    const int events = rawCount(path, "SELECT count(*) FROM events");

    Database db = Database::open(path);
    CHECK(db.schemaVersion() == 3);
    REQUIRE(db.backupPath());
    CHECK(*db.backupPath() == path + ".schema-v2-backup");
    CHECK(rawCount(*db.backupPath(), "PRAGMA user_version") == 2);
    CHECK(rawCount(*db.backupPath(), "SELECT count(*) FROM events") == events);

    CHECK(db.sessions() == sessions);
    CHECK(db.allPlayers() == players);
    for (const LoadedHand& before : hands) {
        const LoadedHand after = db.loadHand(before.id);
        CHECK(after.events == before.events);
        CHECK(after.table == before.table);
        CHECK(after.players == before.players);
        CHECK(db.adviceLog(before.id).empty());
    }
    const auto notesAfter = db.allNotes();
    REQUIRE(notesAfter.size() == notes.size());
    for (std::size_t i = 0; i < notes.size(); ++i) {
        CHECK(notesAfter[i].note == notes[i].note);
        CHECK(notesAfter[i].handNumber == notes[i].handNumber);
    }
    CHECK(rawCount(path, "SELECT count(*) FROM events") == events);
    CHECK(db.sessionResult(sessions[0].id)->cashOut == 140);
    // The new table works on the upgraded file.
    db.logAdvice(hands[0].id, 3, sampleAdvice(), "v", 1);
    CHECK(db.adviceLog(hands[0].id).size() == 1);
    std::filesystem::remove(*db.backupPath());
}
