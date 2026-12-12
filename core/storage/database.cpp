#include "core/storage/database.h"

#include <array>
#include <cstdio>
#include <filesystem>

#include "core/storage/event_codec.h"
#include "core/storage/sqlite.h"

namespace poker::storage {

namespace {

// Version 1. Amounts are integer chips. Times are Unix seconds supplied by the caller (the core
// has no clock, so results stay reproducible).
constexpr const char* kSchemaV1 = R"sql(
CREATE TABLE sessions (
    id            INTEGER PRIMARY KEY,
    started_at    INTEGER NOT NULL,
    mode          TEXT    NOT NULL CHECK (mode IN ('study', 'live')),
    small_blind   INTEGER NOT NULL,
    big_blind     INTEGER NOT NULL,
    ante          INTEGER NOT NULL,
    straddle      INTEGER NOT NULL,
    seat_count    INTEGER NOT NULL,
    hero_seat     INTEGER NOT NULL
);

CREATE TABLE players (
    id          INTEGER PRIMARY KEY,
    session_id  INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
    seat        INTEGER NOT NULL,
    nickname    TEXT    NOT NULL,
    tags        TEXT    NOT NULL DEFAULT ''
);
CREATE INDEX players_by_session ON players(session_id);

CREATE TABLE hands (
    id           INTEGER PRIMARY KEY,
    session_id   INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
    hand_number  INTEGER NOT NULL,
    button_seat  INTEGER NOT NULL,
    -- Cached from the replay on every save; the events are the source of truth.
    hero_cards   TEXT,
    board        TEXT    NOT NULL DEFAULT '',
    complete     INTEGER NOT NULL DEFAULT 0,
    hero_net     INTEGER,
    UNIQUE (session_id, hand_number)
);

-- The table at the start of each hand.
CREATE TABLE hand_seats (
    hand_id      INTEGER NOT NULL REFERENCES hands(id) ON DELETE CASCADE,
    seat         INTEGER NOT NULL,
    player_id    INTEGER REFERENCES players(id) ON DELETE SET NULL,
    name         TEXT    NOT NULL,
    stack        INTEGER NOT NULL,
    status       TEXT    NOT NULL CHECK (status IN ('active', 'sitting_out', 'waiting_for_bb')),
    missed_blind INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (hand_id, seat)
);

-- Append-only per hand; undo deletes the last row. Column use per type: core/storage/event_codec.h.
CREATE TABLE events (
    hand_id  INTEGER NOT NULL REFERENCES hands(id) ON DELETE CASCADE,
    idx      INTEGER NOT NULL,
    type     TEXT    NOT NULL,
    seat     INTEGER,
    seat2    INTEGER,
    amount   INTEGER,
    cards    TEXT,
    text     TEXT,
    PRIMARY KEY (hand_id, idx)
);

CREATE TABLE player_notes (
    id           INTEGER PRIMARY KEY,
    player_id    INTEGER NOT NULL REFERENCES players(id) ON DELETE CASCADE,
    hand_id      INTEGER REFERENCES hands(id) ON DELETE CASCADE,
    event_index  INTEGER,
    source       TEXT    NOT NULL CHECK (source IN ('auto', 'user')),
    label        TEXT    NOT NULL,
    nudge        REAL    NOT NULL DEFAULT 0,
    text         TEXT    NOT NULL DEFAULT '',
    created_at   INTEGER NOT NULL
);
CREATE INDEX notes_by_player ON player_notes(player_id);

CREATE TABLE session_results (
    session_id        INTEGER PRIMARY KEY REFERENCES sessions(id) ON DELETE CASCADE,
    buy_ins           INTEGER NOT NULL,
    cash_out          INTEGER NOT NULL,
    hands_played      INTEGER NOT NULL,
    duration_seconds  INTEGER NOT NULL
);
)sql";

// Schema version 3.
constexpr const char* kAdviceLogTable = R"sql(
CREATE TABLE advice_log (
    id                    INTEGER PRIMARY KEY,
    hand_id               INTEGER NOT NULL REFERENCES hands(id) ON DELETE CASCADE,
    event_index           INTEGER NOT NULL,
    action                TEXT NOT NULL,
    amount                INTEGER NOT NULL,
    pot_fraction          REAL NOT NULL DEFAULT 0,
    mix                   TEXT NOT NULL DEFAULT '',
    equity                REAL,
    required_equity       REAL,
    equity_exact          INTEGER NOT NULL DEFAULT 0,
    equity_trials         INTEGER NOT NULL DEFAULT 0,
    equity_standard_error REAL NOT NULL DEFAULT 0,
    confidence            TEXT NOT NULL,
    confidence_notes      TEXT NOT NULL DEFAULT '',
    reason                TEXT NOT NULL,
    basis                 TEXT NOT NULL,
    strategy_source       TEXT,
    strategy_table        TEXT NOT NULL DEFAULT '',
    strategy_version      INTEGER NOT NULL DEFAULT 0,
    placeholder           INTEGER NOT NULL DEFAULT 0,
    tendency              TEXT,
    app_version           TEXT NOT NULL,
    created_at            INTEGER NOT NULL,
    outdated              INTEGER NOT NULL DEFAULT 0,
    UNIQUE (hand_id, event_index)
);
)sql";

const char* modeText(Mode m) { return m == Mode::Live ? "live" : "study"; }
Mode modeFrom(const std::string& s) {
    if (s == "live") return Mode::Live;
    if (s == "study") return Mode::Study;
    throw StorageError("stored session mode '" + s + "' is invalid");
}

const char* statusText(SeatStatus s) {
    switch (s) {
        case SeatStatus::Active: return "active";
        case SeatStatus::SittingOut: return "sitting_out";
        case SeatStatus::WaitingForBB: return "waiting_for_bb";
        case SeatStatus::Empty: break;
    }
    return "";
}
SeatStatus statusFrom(const std::string& s) {
    if (s == "active") return SeatStatus::Active;
    if (s == "sitting_out") return SeatStatus::SittingOut;
    if (s == "waiting_for_bb") return SeatStatus::WaitingForBB;
    throw StorageError("stored seat status '" + s + "' is invalid");
}

const char* sourceText(NoteSource s) { return s == NoteSource::Auto ? "auto" : "user"; }
NoteSource sourceFrom(const std::string& s) {
    if (s == "auto") return NoteSource::Auto;
    if (s == "user") return NoteSource::User;
    throw StorageError("stored note source '" + s + "' is invalid");
}

std::string cardsText(std::span<const Card> cards) {
    std::string out;
    for (const Card c : cards) {
        out += toString(c);
    }
    return out;
}

std::vector<Card> cardsFrom(const std::string& text) {
    auto cards = parseCards(text);
    if (!cards) {
        throw StorageError("stored cards '" + text + "' cannot be read");
    }
    return *cards;
}

SessionRecord readSession(const sql::Statement& q) {
    SessionRecord s;
    s.id = q.integer(0);
    s.startedAt = q.integer(1);
    s.mode = modeFrom(q.text(2));
    s.config.stakes = Stakes{q.integer(3), q.integer(4), q.integer(5), q.integer(6)};
    s.config.seatCount = static_cast<int>(q.integer(7));
    s.config.heroSeat = static_cast<int>(q.integer(8));
    return s;
}

constexpr const char* kSessionColumns =
    "id, started_at, mode, small_blind, big_blind, ante, straddle, seat_count, hero_seat";

NoteRecord readNote(const sql::Statement& q) {
    NoteRecord n;
    n.id = q.integer(0);
    n.playerId = q.integer(1);
    n.handId = q.optionalInteger(2);
    if (const auto idx = q.optionalInteger(3)) {
        n.eventIndex = static_cast<int>(*idx);
    }
    n.source = sourceFrom(q.text(4));
    n.label = q.text(5);
    n.nudge = q.real(6);
    n.text = q.text(7);
    n.createdAt = q.integer(8);
    n.dismissed = q.integer(9) != 0;
    return n;
}

void requireChanged(const sql::Connection& db, const std::string& what) {
    if (db.changes() == 0) {
        throw StorageError(what + " not found");
    }
}

}  // namespace

Database::Database(std::unique_ptr<sql::Connection> connection) : db_(std::move(connection)) {}
Database::Database(Database&&) noexcept = default;
Database& Database::operator=(Database&&) noexcept = default;
Database::~Database() = default;

Database Database::open(const std::string& path) {
    // A file made by an older schema is copied before it is upgraded. Opening it first lets
    // SQLite roll back any unfinished transaction, so the copy is consistent.
    std::optional<std::string> backup;
    if (!path.empty() && path != ":memory:" && std::filesystem::exists(path)) {
        int version = 0;
        {
            sql::Connection probe(path);
            sql::Statement q(probe, "PRAGMA user_version");
            q.step();
            version = static_cast<int>(q.integer(0));
        }
        if (version >= 1 && version < kSchemaVersion) {
            std::string target = path + ".schema-v" + std::to_string(version) + "-backup";
            for (int n = 2; std::filesystem::exists(target); ++n) {
                target = path + ".schema-v" + std::to_string(version) + "-backup-" + std::to_string(n);
            }
            std::error_code error;
            std::filesystem::copy_file(path, target, error);
            if (error) throw StorageError("could not back up " + path + " before upgrading it: " + error.message());
            backup = target;
        }
    }
    auto connection = std::make_unique<sql::Connection>(path);
    connection->exec("PRAGMA foreign_keys = ON");
    Database db(std::move(connection));
    db.migrate();
    db.backup_ = backup;
    return db;
}

int Database::schemaVersion() const {
    sql::Statement q(*db_, "PRAGMA user_version");
    q.step();
    return static_cast<int>(q.integer(0));
}

void Database::migrate() {
    const int version = schemaVersion();
    if (version > kSchemaVersion) {
        throw StorageError("this database was made by a newer version of the app (schema " +
                           std::to_string(version) + "); this version supports schema " +
                           std::to_string(kSchemaVersion) + " and older");
    }
    if (version == kSchemaVersion) {
        return;
    }
    sql::Transaction tx(*db_);
    if (version == 0) {
        sql::Statement tables(*db_, "SELECT count(*) FROM sqlite_schema WHERE type = 'table'");
        tables.step();
        if (tables.integer(0) != 0) {
            throw StorageError("the file is a database, but not one made by this app");
        }
        db_->exec(kSchemaV1);
    }
    // One step per version.
    if (version <= 1) {
        db_->exec("ALTER TABLE player_notes ADD COLUMN dismissed INTEGER NOT NULL DEFAULT 0");
    }
    if (version <= 2) {
        db_->exec(kAdviceLogTable);
    }
    db_->exec("PRAGMA user_version = " + std::to_string(kSchemaVersion));
    tx.commit();
}

Id Database::createSession(const TableConfig& config, Mode mode, std::int64_t startedAt) {
    if (auto err = validate(config)) {
        throw StorageError("invalid table config: " + *err);
    }
    sql::Statement q(*db_,
                     "INSERT INTO sessions (started_at, mode, small_blind, big_blind, ante, "
                     "straddle, seat_count, hero_seat) VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    q.bind(1, startedAt)
        .bind(2, std::string_view(modeText(mode)))
        .bind(3, config.stakes.smallBlind)
        .bind(4, config.stakes.bigBlind)
        .bind(5, config.stakes.ante)
        .bind(6, config.stakes.straddle)
        .bind(7, config.seatCount)
        .bind(8, config.heroSeat)
        .run();
    return db_->lastInsertId();
}

std::optional<SessionRecord> Database::session(Id id) const {
    sql::Statement q(*db_, std::string("SELECT ") + kSessionColumns + " FROM sessions WHERE id = ?");
    q.bind(1, id);
    if (!q.step()) {
        return std::nullopt;
    }
    return readSession(q);
}

std::vector<SessionRecord> Database::sessions() const {
    sql::Statement q(*db_, std::string("SELECT ") + kSessionColumns + " FROM sessions ORDER BY id");
    std::vector<SessionRecord> out;
    while (q.step()) {
        out.push_back(readSession(q));
    }
    return out;
}

void Database::deleteSession(Id id) {
    sql::Statement q(*db_, "DELETE FROM sessions WHERE id = ?");
    q.bind(1, id).run();
    requireChanged(*db_, "session " + std::to_string(id));
}

Id Database::addPlayer(Id sessionId, int seat, const std::string& nickname, const std::string& tags) {
    sql::Statement q(*db_,
                     "INSERT INTO players (session_id, seat, nickname, tags) VALUES (?, ?, ?, ?)");
    q.bind(1, sessionId).bind(2, seat).bind(3, std::string_view(nickname)).bind(4, std::string_view(tags)).run();
    return db_->lastInsertId();
}

std::vector<PlayerRecord> Database::players(Id sessionId) const {
    sql::Statement q(*db_,
                     "SELECT id, session_id, seat, nickname, tags FROM players WHERE session_id = ? "
                     "ORDER BY id");
    q.bind(1, sessionId);
    std::vector<PlayerRecord> out;
    while (q.step()) {
        out.push_back({q.integer(0), q.integer(1), static_cast<int>(q.integer(2)), q.text(3), q.text(4)});
    }
    return out;
}

std::vector<PlayerRecord> Database::allPlayers() const {
    sql::Statement q(*db_, "SELECT id, session_id, seat, nickname, tags FROM players ORDER BY id");
    std::vector<PlayerRecord> out;
    while (q.step()) {
        out.push_back({q.integer(0), q.integer(1), static_cast<int>(q.integer(2)), q.text(3), q.text(4)});
    }
    return out;
}

namespace {

constexpr const char* kSessionFilter = " AND (?3 IS NULL OR session_id = ?3)";
constexpr const char* kHandSessionFilter = " AND (?3 IS NULL OR hand_id IN (SELECT id FROM hands WHERE session_id = ?3))";

}  // namespace

int Database::renamePlayer(const std::string& from, const std::string& to, std::optional<Id> sessionId) {
    sql::Transaction tx(*db_);
    {
        sql::Statement q(*db_, std::string("UPDATE hand_seats SET name = ?2 WHERE (player_id IN (SELECT id FROM players WHERE "
                                           "lower(nickname) = lower(?1)) OR (player_id IS NULL AND lower(name) = lower(?1)))") +
                                   kHandSessionFilter);
        q.bind(1, std::string_view(from)).bind(2, std::string_view(to)).bind(3, sessionId).run();
    }
    sql::Statement q(*db_, std::string("UPDATE players SET nickname = ?2 WHERE lower(nickname) = lower(?1)") + kSessionFilter);
    q.bind(1, std::string_view(from)).bind(2, std::string_view(to)).bind(3, sessionId).run();
    const int changed = db_->changes();
    tx.commit();
    return changed;
}

int Database::renamePlayerHistory(const std::string& from, const std::string& to, std::optional<Id> sessionId) {
    sql::Transaction tx(*db_);
    {
        sql::Statement q(*db_, std::string("UPDATE hand_seats SET name = ?2 WHERE player_id IS NULL AND lower(name) = lower(?1)") +
                                   kHandSessionFilter);
        q.bind(1, std::string_view(from)).bind(2, std::string_view(to)).bind(3, sessionId).run();
    }
    sql::Statement q(*db_, std::string("UPDATE players SET nickname = ?2 WHERE lower(nickname) = lower(?1)") + kSessionFilter);
    q.bind(1, std::string_view(from)).bind(2, std::string_view(to)).bind(3, sessionId).run();
    const int changed = db_->changes();
    tx.commit();
    return changed;
}

void Database::setHandSeatPlayer(Id handId, int seat, std::optional<Id> playerId) {
    sql::Statement q(*db_, "UPDATE hand_seats SET player_id = ? WHERE hand_id = ? AND seat = ?");
    q.bind(1, playerId).bind(2, handId).bind(3, seat).run();
    requireChanged(*db_, "seat " + std::to_string(seat + 1) + " of hand " + std::to_string(handId));
}

void Database::insertEvents(Id handId, std::size_t firstIndex, std::span<const Event> events) {
    sql::Statement q(*db_,
                     "INSERT INTO events (hand_id, idx, type, seat, seat2, amount, cards, text) "
                     "VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    for (std::size_t i = 0; i < events.size(); ++i) {
        const EventRow row = encodeEvent(events[i]);
        q.bind(1, handId)
            .bind(2, static_cast<std::int64_t>(firstIndex + i))
            .bind(3, std::string_view(row.type))
            .bind(4, row.seat)
            .bind(5, row.seat2)
            .bind(6, row.amount)
            .bind(7, row.cards)
            .bind(8, row.text)
            .run();
        q.reset();
    }
}

Id Database::saveHand(Id sessionId, int handNumber, const TableState& start,
                      std::span<const Event> events, const SeatPlayers& players) {
    const auto s = session(sessionId);
    if (!s) {
        throw StorageError("session " + std::to_string(sessionId) + " not found");
    }
    if (start.config != s->config) {
        throw StorageError("the hand's table config does not match its session");
    }
    sql::Transaction tx(*db_);
    sql::Statement hand(*db_,
                        "INSERT INTO hands (session_id, hand_number, button_seat) VALUES (?, ?, ?)");
    hand.bind(1, sessionId).bind(2, handNumber).bind(3, start.button).run();
    const Id handId = db_->lastInsertId();

    sql::Statement seat(*db_,
                        "INSERT INTO hand_seats (hand_id, seat, player_id, name, stack, status, "
                        "missed_blind) VALUES (?, ?, ?, ?, ?, ?, ?)");
    for (int i = 0; i < start.config.seatCount; ++i) {
        const Seat& in = start.seats[static_cast<std::size_t>(i)];
        if (in.status == SeatStatus::Empty) {
            continue;
        }
        seat.bind(1, handId)
            .bind(2, i)
            .bind(3, players[static_cast<std::size_t>(i)])
            .bind(4, std::string_view(in.name))
            .bind(5, in.stack)
            .bind(6, std::string_view(statusText(in.status)))
            .bind(7, in.missedBlind ? 1 : 0)
            .run();
        seat.reset();
    }
    insertEvents(handId, 0, events);
    refreshSummary(handId);
    tx.commit();
    return handId;
}

std::vector<Event> Database::loadEvents(Id handId) const {
    sql::Statement q(*db_,
                     "SELECT idx, type, seat, seat2, amount, cards, text FROM events WHERE hand_id = ? "
                     "ORDER BY idx");
    q.bind(1, handId);
    std::vector<Event> out;
    while (q.step()) {
        const auto idx = q.integer(0);
        if (idx != static_cast<std::int64_t>(out.size())) {
            throw StorageError("hand " + std::to_string(handId) + " is missing event " +
                               std::to_string(out.size()));
        }
        const EventRow row{q.text(1),          q.optionalInteger(2), q.optionalInteger(3),
                           q.optionalInteger(4), q.optionalText(5),   q.optionalText(6)};
        try {
            out.push_back(decodeEvent(row));
        } catch (const StorageError& e) {
            throw StorageError("hand " + std::to_string(handId) + ", event " + std::to_string(idx) +
                               ": " + e.what());
        }
    }
    return out;
}

LoadedHand Database::loadHand(Id handId) const {
    sql::Statement h(*db_, "SELECT session_id, hand_number, button_seat FROM hands WHERE id = ?");
    h.bind(1, handId);
    if (!h.step()) {
        throw StorageError("hand " + std::to_string(handId) + " not found");
    }
    LoadedHand out;
    out.id = handId;
    out.sessionId = h.integer(0);
    out.handNumber = static_cast<int>(h.integer(1));
    const auto s = session(out.sessionId);
    out.table.config = s->config;
    out.table.button = static_cast<int>(h.integer(2));

    sql::Statement seats(*db_,
                         "SELECT seat, player_id, name, stack, status, missed_blind FROM hand_seats "
                         "WHERE hand_id = ? ORDER BY seat");
    seats.bind(1, handId);
    while (seats.step()) {
        const auto index = seats.integer(0);
        if (index < 0 || index >= out.table.config.seatCount) {
            throw StorageError("hand " + std::to_string(handId) + " has a seat outside the table");
        }
        Seat& seat = out.table.seats[static_cast<std::size_t>(index)];
        out.players[static_cast<std::size_t>(index)] = seats.optionalInteger(1);
        seat.name = seats.text(2);
        seat.stack = seats.integer(3);
        seat.status = statusFrom(seats.text(4));
        seat.missedBlind = seats.integer(5) != 0;
    }
    out.events = loadEvents(handId);
    out.replay = replay(out.table, out.events);
    return out;
}

void Database::refreshSummary(Id handId) {
    const LoadedHand h = loadHand(handId);
    const HandState& s = h.replay.state;
    std::optional<std::string> heroCards;
    if (s.heroCards) {
        heroCards = cardsText(*s.heroCards);
    }
    std::optional<Chips> heroNet;
    const int hero = h.table.config.heroSeat;
    const Seat& heroStart = h.table.seats[static_cast<std::size_t>(hero)];
    if (s.complete && heroStart.status != SeatStatus::Empty) {
        heroNet = s.seat(hero).stack - heroStart.stack;
    }
    sql::Statement q(*db_,
                     "UPDATE hands SET hero_cards = ?, board = ?, complete = ?, hero_net = ? "
                     "WHERE id = ?");
    q.bind(1, heroCards)
        .bind(2, std::string_view(cardsText(s.board)))
        .bind(3, s.complete ? 1 : 0)
        .bind(4, heroNet)
        .bind(5, handId)
        .run();
}

std::vector<HandSummary> Database::hands(Id sessionId) const {
    sql::Statement q(*db_,
                     "SELECT id, session_id, hand_number, button_seat, hero_cards, board, complete, "
                     "hero_net FROM hands WHERE session_id = ? ORDER BY hand_number");
    q.bind(1, sessionId);
    std::vector<HandSummary> out;
    while (q.step()) {
        HandSummary h;
        h.id = q.integer(0);
        h.sessionId = q.integer(1);
        h.handNumber = static_cast<int>(q.integer(2));
        h.buttonSeat = static_cast<int>(q.integer(3));
        if (const auto cards = q.optionalText(4)) {
            const auto c = cardsFrom(*cards);
            if (c.size() != 2) {
                throw StorageError("stored hero cards '" + *cards + "' are invalid");
            }
            h.heroCards = std::array<Card, 2>{c[0], c[1]};
        }
        h.board = cardsFrom(q.text(5));
        h.complete = q.integer(6) != 0;
        h.heroNet = q.optionalInteger(7);
        out.push_back(std::move(h));
    }
    return out;
}

void Database::appendEvent(Id handId, const Event& event) {
    sql::Transaction tx(*db_);
    sql::Statement count(*db_, "SELECT count(*) FROM events WHERE hand_id = ?");
    count.bind(1, handId);
    count.step();
    const auto next = static_cast<std::size_t>(count.integer(0));
    insertEvents(handId, next, std::span(&event, 1));
    refreshSummary(handId);
    tx.commit();
}

void Database::undoLastEvent(Id handId) {
    sql::Transaction tx(*db_);
    sql::Statement q(*db_,
                     "DELETE FROM events WHERE hand_id = ?1 AND idx = "
                     "(SELECT max(idx) FROM events WHERE hand_id = ?1)");
    q.bind(1, handId).run();
    requireChanged(*db_, "an event to undo in hand " + std::to_string(handId));
    refreshSummary(handId);
    tx.commit();
}

void Database::rewriteEvents(Id handId, std::span<const Event> events) {
    sql::Transaction tx(*db_);
    sql::Statement exists(*db_, "SELECT 1 FROM hands WHERE id = ?");
    exists.bind(1, handId);
    if (!exists.step()) {
        throw StorageError("hand " + std::to_string(handId) + " not found");
    }
    sql::Statement del(*db_, "DELETE FROM events WHERE hand_id = ?");
    del.bind(1, handId).run();
    insertEvents(handId, 0, events);
    refreshSummary(handId);
    tx.commit();
}

Id Database::addNote(const NoteRecord& note) {
    sql::Statement q(*db_,
                     "INSERT INTO player_notes (player_id, hand_id, event_index, source, label, "
                     "nudge, text, created_at, dismissed) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
    std::optional<std::int64_t> eventIndex;
    if (note.eventIndex) {
        eventIndex = *note.eventIndex;
    }
    q.bind(1, note.playerId)
        .bind(2, note.handId)
        .bind(3, eventIndex)
        .bind(4, std::string_view(sourceText(note.source)))
        .bind(5, std::string_view(note.label))
        .bind(6, note.nudge)
        .bind(7, std::string_view(note.text))
        .bind(8, note.createdAt)
        .bind(9, note.dismissed ? 1 : 0)
        .run();
    return db_->lastInsertId();
}

std::vector<NoteRecord> Database::notes(Id playerId) const {
    sql::Statement q(*db_,
                     "SELECT id, player_id, hand_id, event_index, source, label, nudge, text, "
                     "created_at, dismissed FROM player_notes WHERE player_id = ? ORDER BY id");
    q.bind(1, playerId);
    std::vector<NoteRecord> out;
    while (q.step()) {
        out.push_back(readNote(q));
    }
    return out;
}

std::vector<NoteListing> Database::allNotes() const {
    sql::Statement q(*db_,
                     "SELECT n.id, n.player_id, n.hand_id, n.event_index, n.source, n.label, n.nudge, n.text, "
                     "n.created_at, n.dismissed, h.hand_number FROM player_notes n LEFT JOIN hands h ON h.id = n.hand_id "
                     "ORDER BY n.id");
    std::vector<NoteListing> out;
    while (q.step()) {
        NoteListing l{readNote(q), std::nullopt};
        if (const auto number = q.optionalInteger(10)) l.handNumber = static_cast<int>(*number);
        out.push_back(std::move(l));
    }
    return out;
}

std::vector<NoteRecord> Database::handNotes(Id handId) const {
    sql::Statement q(*db_,
                     "SELECT id, player_id, hand_id, event_index, source, label, nudge, text, "
                     "created_at, dismissed FROM player_notes WHERE hand_id = ? ORDER BY id");
    q.bind(1, handId);
    std::vector<NoteRecord> out;
    while (q.step()) out.push_back(readNote(q));
    return out;
}

void Database::dismissNote(Id noteId) {
    sql::Statement q(*db_, "UPDATE player_notes SET dismissed = 1 WHERE id = ?");
    q.bind(1, noteId).run();
    requireChanged(*db_, "note " + std::to_string(noteId));
}

void Database::deleteAutoNotes(Id handId) {
    sql::Statement q(*db_, "DELETE FROM player_notes WHERE hand_id = ? AND source = 'auto' AND dismissed = 0");
    q.bind(1, handId).run();
}

void Database::deleteNote(Id noteId) {
    sql::Statement q(*db_, "DELETE FROM player_notes WHERE id = ?");
    q.bind(1, noteId).run();
    requireChanged(*db_, "note " + std::to_string(noteId));
}

namespace {

const std::array<AdviceAction, 6> kAdviceActions{AdviceAction::Fold, AdviceAction::Check, AdviceAction::Call,
                                                AdviceAction::Bet,  AdviceAction::Raise, AdviceAction::AllIn};

AdviceAction adviceActionFrom(const std::string& s) {
    for (const AdviceAction a : kAdviceActions) {
        if (toString(a) == s) return a;
    }
    throw StorageError("stored advice action '" + s + "' is invalid");
}

Confidence confidenceFrom(const std::string& s) {
    for (const Confidence c : {Confidence::Low, Confidence::Medium, Confidence::High}) {
        if (toString(c) == s) return c;
    }
    throw StorageError("stored confidence '" + s + "' is invalid");
}

std::string exactNumber(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}

// "raise:5:0.5;fold:0:0.5"
std::string mixText(const std::vector<MixOption>& mix) {
    std::string out;
    for (const MixOption& m : mix) {
        if (!out.empty()) out += ';';
        out += std::string(toString(m.action)) + ":" + std::to_string(m.amount) + ":" + exactNumber(m.frequency);
    }
    return out;
}

std::vector<MixOption> mixFrom(const std::string& text) {
    std::vector<MixOption> mix;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t end = std::min(text.find(';', pos), text.size());
        const std::string item = text.substr(pos, end - pos);
        pos = end + 1;
        const std::size_t a = item.find(':'), b = item.find(':', a + 1);
        if (a == std::string::npos || b == std::string::npos) throw StorageError("stored advice mix '" + text + "' is invalid");
        mix.push_back({adviceActionFrom(item.substr(0, a)), static_cast<Chips>(std::stoll(item.substr(a + 1, b - a - 1))),
                       std::stod(item.substr(b + 1))});
    }
    return mix;
}

std::string joinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (const std::string& l : lines) out += (out.empty() ? "" : "\n") + l;
    return out;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> out;
    if (text.empty()) return out;
    std::size_t pos = 0;
    while (true) {
        const std::size_t end = text.find('\n', pos);
        out.push_back(text.substr(pos, end == std::string::npos ? std::string::npos : end - pos));
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    return out;
}

std::optional<StrategySource> strategySourceFrom(const std::optional<std::string>& s) {
    if (!s) return std::nullopt;
    for (const StrategySource x : {StrategySource::Placeholder, StrategySource::Solver, StrategySource::Approximate,
                                    StrategySource::Imported}) {
        if (toString(x) == *s) return x;
    }
    throw StorageError("stored strategy source '" + *s + "' is invalid");
}

}  // namespace

void Database::logAdvice(Id handId, int eventIndex, const Advice& a, const std::string& appVersion, std::int64_t createdAt) {
    sql::Statement q(*db_,
                     "INSERT OR REPLACE INTO advice_log (hand_id, event_index, action, amount, pot_fraction, mix, equity, "
                     "required_equity, equity_exact, equity_trials, equity_standard_error, confidence, confidence_notes, reason, "
                     "basis, strategy_source, strategy_table, strategy_version, placeholder, tendency, app_version, created_at, "
                     "outdated) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0)");
    std::optional<std::string> source;
    if (a.strategySource) source = std::string(toString(*a.strategySource));
    q.bind(1, handId)
        .bind(2, eventIndex)
        .bind(3, toString(a.action))
        .bind(4, a.amount)
        .bind(5, a.potFraction)
        .bind(6, std::string_view(mixText(a.mix)))
        .bind(7, a.equity)
        .bind(8, a.requiredEquity)
        .bind(9, a.equityExact ? 1 : 0)
        .bind(10, static_cast<std::int64_t>(a.equityTrials))
        .bind(11, a.equityStandardError)
        .bind(12, toString(a.confidence))
        .bind(13, std::string_view(joinLines(a.confidenceNotes)))
        .bind(14, std::string_view(a.reason))
        .bind(15, std::string_view(a.basis == AdviceBasis::StrategyTable ? "table" : "equity"))
        .bind(16, source)
        .bind(17, std::string_view(a.strategyTable))
        .bind(18, a.strategyVersion)
        .bind(19, a.placeholder ? 1 : 0)
        .bind(20, a.tendency)
        .bind(21, std::string_view(appVersion))
        .bind(22, createdAt);
    q.step();
}

std::vector<AdviceLogRecord> Database::adviceLog(Id handId) const {
    sql::Statement q(*db_,
                     "SELECT id, hand_id, event_index, action, amount, pot_fraction, mix, equity, required_equity, equity_exact, "
                     "equity_trials, equity_standard_error, confidence, confidence_notes, reason, basis, strategy_source, "
                     "strategy_table, strategy_version, placeholder, tendency, app_version, created_at, outdated "
                     "FROM advice_log WHERE hand_id = ? ORDER BY event_index");
    q.bind(1, handId);
    std::vector<AdviceLogRecord> out;
    while (q.step()) {
        AdviceLogRecord r;
        r.id = q.integer(0);
        r.handId = q.integer(1);
        r.eventIndex = static_cast<int>(q.integer(2));
        Advice& a = r.advice;
        a.action = adviceActionFrom(q.text(3));
        a.amount = static_cast<Chips>(q.integer(4));
        a.potFraction = q.real(5);
        a.mix = mixFrom(q.text(6));
        if (!q.isNull(7)) a.equity = q.real(7);
        if (!q.isNull(8)) a.requiredEquity = q.real(8);
        a.equityExact = q.integer(9) != 0;
        a.equityTrials = static_cast<std::uint64_t>(q.integer(10));
        a.equityStandardError = q.real(11);
        a.confidence = confidenceFrom(q.text(12));
        a.confidenceNotes = splitLines(q.text(13));
        a.reason = q.text(14);
        a.basis = q.text(15) == "table" ? AdviceBasis::StrategyTable : AdviceBasis::EquityHeuristic;
        a.strategySource = strategySourceFrom(q.optionalText(16));
        a.strategyTable = q.text(17);
        a.strategyVersion = static_cast<int>(q.integer(18));
        a.placeholder = q.integer(19) != 0;
        a.tendency = q.optionalText(20);
        r.appVersion = q.text(21);
        r.createdAt = q.integer(22);
        r.outdated = q.integer(23) != 0;
        out.push_back(std::move(r));
    }
    return out;
}

void Database::adjustAdviceLog(Id handId, const AdviceLogEdit& e) {
    sql::Transaction tx(*db_);
    {
        sql::Statement del(*db_, "DELETE FROM advice_log WHERE hand_id = ? AND event_index >= ? AND event_index < ? AND event_index != ?");
        del.bind(1, handId)
            .bind(2, static_cast<std::int64_t>(e.prefix))
            .bind(3, static_cast<std::int64_t>(e.changedEnd))
            .bind(4, e.keep ? static_cast<std::int64_t>(*e.keep) : std::int64_t{-1});
        del.step();
    }
    // Move the later rows in two steps (through negative indexes) so no two rows ever share an
    // index on the way, and mark them outdated: the steps before them changed.
    {
        sql::Statement move(*db_, "UPDATE advice_log SET event_index = -1 - (event_index + ?), outdated = 1 "
                                  "WHERE hand_id = ? AND event_index >= ?");
        move.bind(1, static_cast<std::int64_t>(e.shift)).bind(2, handId).bind(3, static_cast<std::int64_t>(e.changedEnd));
        move.step();
    }
    {
        sql::Statement back(*db_, "UPDATE advice_log SET event_index = -1 - event_index WHERE hand_id = ? AND event_index < 0");
        back.bind(1, handId);
        back.step();
    }
    tx.commit();
}

void Database::saveSessionResult(const SessionResultRecord& r) {
    sql::Statement q(*db_,
                     "INSERT INTO session_results (session_id, buy_ins, cash_out, hands_played, "
                     "duration_seconds) VALUES (?, ?, ?, ?, ?) ON CONFLICT (session_id) DO UPDATE "
                     "SET buy_ins = excluded.buy_ins, cash_out = excluded.cash_out, "
                     "hands_played = excluded.hands_played, "
                     "duration_seconds = excluded.duration_seconds");
    q.bind(1, r.sessionId)
        .bind(2, r.buyIns)
        .bind(3, r.cashOut)
        .bind(4, r.handsPlayed)
        .bind(5, r.durationSeconds)
        .run();
}

std::optional<SessionResultRecord> Database::sessionResult(Id sessionId) const {
    sql::Statement q(*db_,
                     "SELECT session_id, buy_ins, cash_out, hands_played, duration_seconds FROM "
                     "session_results WHERE session_id = ?");
    q.bind(1, sessionId);
    if (!q.step()) {
        return std::nullopt;
    }
    return SessionResultRecord{q.integer(0), q.integer(1), q.integer(2),
                               static_cast<int>(q.integer(3)), q.integer(4)};
}

}  // namespace poker::storage
