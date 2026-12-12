#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/advice/advice.h"
#include "core/cards/card.h"
#include "core/state/events.h"
#include "core/state/replay.h"
#include "core/state/table_state.h"
#include "core/storage/storage_error.h"

namespace poker::storage {

namespace sql {
class Connection;
}

using Id = std::int64_t;

// Stored with each session since schema version 1. The app has a single mode and always
// writes Study; the column is kept so the schema does not change.
enum class Mode : std::uint8_t { Study, Live };
enum class NoteSource : std::uint8_t { Auto, User };

struct SessionRecord {
    Id id = 0;
    TableConfig config;
    Mode mode = Mode::Study;
    std::int64_t startedAt = 0;  // Unix seconds, supplied by the caller
    friend bool operator==(const SessionRecord&, const SessionRecord&) = default;
};

struct PlayerRecord {
    Id id = 0;
    Id sessionId = 0;
    int seat = 0;
    std::string nickname;
    std::string tags;  // comma-separated quick tags, e.g. "tilt"
    friend bool operator==(const PlayerRecord&, const PlayerRecord&) = default;
};

struct NoteRecord {
    Id id = 0;
    Id playerId = 0;
    std::optional<Id> handId;
    std::optional<int> eventIndex;
    NoteSource source = NoteSource::User;
    std::string label;
    double nudge = 0.0;  // size of the stat nudge; its meaning is defined by M8
    std::string text;
    std::int64_t createdAt = 0;  // Unix seconds
    // An automatic note the user deleted: kept, so analysing the hand again does not bring it
    // back, but never shown or counted (schema version 2).
    bool dismissed = false;
    friend bool operator==(const NoteRecord&, const NoteRecord&) = default;
};

// A note with the number of its hand, for the notes panel.
struct NoteListing {
    NoteRecord note;
    std::optional<int> handNumber;
};

struct SessionResultRecord {
    Id sessionId = 0;
    Chips buyIns = 0;
    Chips cashOut = 0;
    int handsPlayed = 0;
    std::int64_t durationSeconds = 0;
    friend bool operator==(const SessionResultRecord&, const SessionResultRecord&) = default;
};

// The advice shown for one of hero's decisions (schema version 3): `eventIndex` is the index of
// hero's action in the hand's events, so the advice was for the events before it. A row is
// outdated when an earlier step of the hand was edited after it was written.
struct AdviceLogRecord {
    Id id = 0;
    Id handId = 0;
    int eventIndex = 0;
    Advice advice;  // every field round-trips except equityTrials' upper bits (stored as int64)
    std::string appVersion;
    std::int64_t createdAt = 0;  // Unix seconds
    bool outdated = false;
    friend bool operator==(const AdviceLogRecord&, const AdviceLogRecord&) = default;
};

// How a hand's events changed, for keeping its advice log in step: events [0, prefix) are
// unchanged, the events from `changedEnd` (an index in the old list) to the end are unchanged
// but moved by `shift`, and the ones in between were replaced. Rows in the replaced range are
// deleted, except the row at `keep` (hero's action replaced by another action of hero's: the
// advice still fits the spot). Rows after it are moved and marked outdated.
struct AdviceLogEdit {
    std::size_t prefix = 0;
    std::size_t changedEnd = 0;
    std::ptrdiff_t shift = 0;
    std::optional<std::size_t> keep;
};

// Which stored player sits in each seat at the start of a hand (optional).
using SeatPlayers = std::array<std::optional<Id>, kMaxSeats>;

// List view of a hand. Everything except the ids, number and button is cached from the
// replay when the hand is saved; the events stay the source of truth.
struct HandSummary {
    Id id = 0;
    Id sessionId = 0;
    int handNumber = 0;
    int buttonSeat = 0;
    std::optional<std::array<Card, 2>> heroCards;
    std::vector<Card> board;
    bool complete = false;
    std::optional<Chips> heroNet;  // hero's final stack minus starting stack, once complete
    friend bool operator==(const HandSummary&, const HandSummary&) = default;
};

struct LoadedHand {
    Id id = 0;
    Id sessionId = 0;
    int handNumber = 0;
    TableState table;
    SeatPlayers players{};
    std::vector<Event> events;
    ReplayResult replay;  // recomputed from table and events on every load
};

// The app's local database. One open connection; not thread-safe. Every write that touches
// several rows runs in one transaction. Errors throw StorageError.
class Database {
public:
    // 1: first schema. 2: player_notes.dismissed. 3: advice_log.
    static constexpr int kSchemaVersion = 3;

    // Opens or creates the database at `path` (":memory:" for a private in-memory one) and
    // creates or upgrades the schema. Refuses a database whose schema is newer than this app.
    // Before upgrading a file made by an older schema, copies it next to itself as
    // "<path>.schema-v<old>-backup" (with "-2", "-3", ... if that name is taken).
    static Database open(const std::string& path);
    // The backup made by open(), if it upgraded the file.
    const std::optional<std::string>& backupPath() const { return backup_; }

    Database(Database&&) noexcept;
    Database& operator=(Database&&) noexcept;
    ~Database();

    int schemaVersion() const;

    // Sessions.
    Id createSession(const TableConfig& config, Mode mode, std::int64_t startedAt);
    std::optional<SessionRecord> session(Id id) const;
    std::vector<SessionRecord> sessions() const;
    // Deletes the session with its players, hands, events, notes and result.
    void deleteSession(Id id);

    // Players.
    Id addPlayer(Id sessionId, int seat, const std::string& nickname, const std::string& tags = {});
    std::vector<PlayerRecord> players(Id sessionId) const;
    // Every player record in every session. The same name (ignoring case of ASCII letters) is
    // the same player across sessions; see app/logic/player_book.h.
    std::vector<PlayerRecord> allPlayers() const;
    // Renames a player: every player record named `from` (ignoring case), the seat names of the
    // hands those records played, and the seat names of hands saved without a player record
    // under that name. Only in `sessionId` when given. Returns the number of records renamed.
    int renamePlayer(const std::string& from, const std::string& to, std::optional<Id> sessionId = std::nullopt);
    // Moves a player's history to another name without changing the seat names of hands that
    // have player records, so those hands count for `to` while the seats still show `from`
    // (used to reset a player's stats). Hands saved without a player record are renamed.
    int renamePlayerHistory(const std::string& from, const std::string& to, std::optional<Id> sessionId = std::nullopt);
    // Which player record sat in a seat of a hand.
    void setHandSeatPlayer(Id handId, int seat, std::optional<Id> playerId);

    // Hands. A hand is its starting table plus its events. The table's config is taken from
    // the session. Hands with conflicts can be saved (the user may be in the middle of fixing
    // them). Hand numbers are unique per session.
    Id saveHand(Id sessionId, int handNumber, const TableState& start, std::span<const Event> events,
                const SeatPlayers& players = {});
    LoadedHand loadHand(Id handId) const;
    std::vector<HandSummary> hands(Id sessionId) const;
    void appendEvent(Id handId, const Event& event);
    // Removes the newest event. Throws if the hand has none.
    void undoLastEvent(Id handId);
    // Replaces all of a hand's events, for example with EditResult::result.events.
    void rewriteEvents(Id handId, std::span<const Event> events);

    // Notes.
    Id addNote(const NoteRecord& note);
    std::vector<NoteRecord> notes(Id playerId) const;
    // Every note, dismissed ones included, oldest first, with the hand number when it has a hand.
    std::vector<NoteListing> allNotes() const;
    std::vector<NoteRecord> handNotes(Id handId) const;
    void deleteNote(Id noteId);
    void dismissNote(Id noteId);
    // Removes a hand's automatic notes that are not dismissed (before analysing it again).
    void deleteAutoNotes(Id handId);

    // Advice log (schema version 3). logAdvice replaces any row for the same hand and event.
    void logAdvice(Id handId, int eventIndex, const Advice& advice, const std::string& appVersion, std::int64_t createdAt);
    std::vector<AdviceLogRecord> adviceLog(Id handId) const;  // by event index
    void adjustAdviceLog(Id handId, const AdviceLogEdit& edit);

    // Session results.
    void saveSessionResult(const SessionResultRecord& result);
    std::optional<SessionResultRecord> sessionResult(Id sessionId) const;

private:
    explicit Database(std::unique_ptr<sql::Connection> connection);
    void migrate();
    void refreshSummary(Id handId);
    void insertEvents(Id handId, std::size_t firstIndex, std::span<const Event> events);
    std::vector<Event> loadEvents(Id handId) const;

    std::unique_ptr<sql::Connection> db_;
    std::optional<std::string> backup_;
};

}  // namespace poker::storage
