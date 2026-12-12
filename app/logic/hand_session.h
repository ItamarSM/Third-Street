#pragma once

// The hand being entered: its table, its events and where they are stored. Qt-free, so the
// whole entry flow can be tested without a window. Every change replays the hand (edit.h) and
// is written to the database at once, so a crash loses nothing.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/state/edit.h"
#include "core/state/events.h"
#include "core/state/replay.h"
#include "core/state/table_state.h"
#include "core/storage/database.h"

namespace poker::app {

// The newest hand in the database that is not finished, offered for resuming at start-up.
struct UnfinishedHand {
    storage::Id handId = 0;
    storage::Id sessionId = 0;
    int handNumber = 0;
    std::size_t eventCount = 0;
    std::int64_t sessionStartedAt = 0;
    friend bool operator==(const UnfinishedHand&, const UnfinishedHand&) = default;
};

// The reason of a replay conflict without the engine's own description of the event in front
// ("seat 6 folds: it is seat 4's turn" becomes "it is seat 4's turn"); the screen names the
// event itself.
std::string conflictReason(const Conflict& conflict, const std::vector<Event>& events);

class HandSession {
public:
    explicit HandSession(storage::Database database);

    std::optional<UnfinishedHand> findUnfinishedHand() const;
    void resume(storage::Id handId);

    // Starts a new session in `mode` at this table with its first hand, and posts the blinds.
    // Returns why the table cannot start a hand, if it cannot.
    std::optional<std::string> startTable(const TableState& table, std::int64_t now,
                                          storage::Mode mode = storage::Mode::Study);
    // Study or Live. Both work the same; the mode is saved with the session.
    storage::Mode mode() const { return mode_; }
    void setMode(storage::Mode mode);
    // Starts the session's next hand once the current one is complete, and posts the blinds.
    std::optional<std::string> startNextHand();

    bool hasHand() const { return handId_ != 0; }
    const TableState& table() const { return table_; }
    const std::vector<Event>& events() const { return events_; }
    const ReplayResult& replay() const { return replay_; }
    const HandState& state() const { return replay_.state; }
    storage::Id handId() const { return handId_; }
    storage::Id sessionId() const { return sessionId_; }
    int handNumber() const { return handNumber_; }
    // Goes up by one on every change to the hand (or a switch to another hand).
    std::uint64_t revision() const { return revision_; }

    // Adds an event at the end. Refused, with the reason, if it is illegal here.
    std::optional<std::string> append(const Event& event);
    // Posts every ante and blind the hand still needs.
    std::optional<std::string> postRequired();
    // Removes the newest event; false if there is none.
    bool undo();
    // Edits. Later events that no longer fit are reported by replay().conflict and kept, so the
    // user can fix them.
    void replace(std::size_t index, const Event& event);
    void insert(std::size_t index, const Event& event);
    void erase(std::size_t index);
    // Stores an edit computed with edit.h against the current events (the edit dialog previews
    // one, then commits it).
    void commit(const EditResult& edit) { store(edit); }

private:
    void store(const EditResult& edit);
    void load(storage::Id handId);

    storage::Database db_;
    storage::Id sessionId_ = 0;
    storage::Id handId_ = 0;
    int handNumber_ = 0;
    TableState table_;
    std::vector<Event> events_;
    ReplayResult replay_;
    std::uint64_t revision_ = 0;
    storage::Mode mode_ = storage::Mode::Study;
};

}  // namespace poker::app
