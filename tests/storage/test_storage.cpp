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
        CHECK(Database::kSchemaVersion == 1);
    }
    sqlite3* raw = nullptr;
    REQUIRE(sqlite3_open(file.path.string().c_str(), &raw) == SQLITE_OK);
    sqlite3_stmt* stmt = nullptr;
    REQUIRE(sqlite3_prepare_v2(raw, "PRAGMA user_version", -1, &stmt, nullptr) == SQLITE_OK);
    REQUIRE(sqlite3_step(stmt) == SQLITE_ROW);
    CHECK(sqlite3_column_int(stmt, 0) == 1);
    sqlite3_finalize(stmt);
    sqlite3_close(raw);

    Database again = Database::open(file.path.string());
    CHECK(again.schemaVersion() == 1);
}

TEST_CASE("a database from a newer version of the app is refused", "[storage]") {
    TempFile file;
    rawExec(file.path, "PRAGMA user_version = 2");
    try {
        Database::open(file.path.string());
        FAIL("expected StorageError");
    } catch (const StorageError& e) {
        CHECK(std::string(e.what()) ==
              "this database was made by a newer version of the app (schema 2); this version "
              "supports schema 1 and older");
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

TEST_CASE("a session can switch between Study and Live", "[storage]") {
    Database db = Database::open(":memory:");
    TableConfig config;
    config.stakes = {1, 2, 0, 0};
    config.seatCount = 6;
    const Id session = db.createSession(config, Mode::Study, 1);
    db.setSessionMode(session, Mode::Live);
    CHECK(db.session(session)->mode == Mode::Live);
    db.setSessionMode(session, Mode::Study);
    CHECK(db.session(session)->mode == Mode::Study);
    CHECK_THROWS_AS(db.setSessionMode(session + 1, Mode::Live), StorageError);
}
