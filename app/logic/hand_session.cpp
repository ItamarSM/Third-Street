#include "app/logic/hand_session.h"

#include <algorithm>
#include <utility>

#include "core/state/next_hand.h"

namespace poker::app {

std::string conflictReason(const Conflict& conflict, const std::vector<Event>& events) {
    if (!conflict.eventIndex || *conflict.eventIndex >= events.size()) return conflict.reason;
    const std::string prefix = describe(events[*conflict.eventIndex]) + ": ";
    return conflict.reason.rfind(prefix, 0) == 0 ? conflict.reason.substr(prefix.size()) : conflict.reason;
}

HandSession::HandSession(storage::Database database) : db_(std::move(database)) {}

std::optional<UnfinishedHand> HandSession::findUnfinishedHand() const {
    const auto sessions = db_.sessions();
    if (sessions.empty()) return std::nullopt;
    const auto latest = std::max_element(sessions.begin(), sessions.end(),
                                         [](const auto& a, const auto& b) { return a.id < b.id; });
    const auto hands = db_.hands(latest->id);
    if (hands.empty()) return std::nullopt;
    const auto last = std::max_element(hands.begin(), hands.end(),
                                       [](const auto& a, const auto& b) { return a.handNumber < b.handNumber; });
    if (last->complete) return std::nullopt;
    const auto loaded = db_.loadHand(last->id);
    return UnfinishedHand{last->id, latest->id, last->handNumber, loaded.events.size(), latest->startedAt};
}

void HandSession::load(storage::Id handId) {
    storage::LoadedHand hand = db_.loadHand(handId);
    handId_ = hand.id;
    sessionId_ = hand.sessionId;
    handNumber_ = hand.handNumber;
    table_ = hand.table;
    events_ = std::move(hand.events);
    replay_ = std::move(hand.replay);
    if (const auto record = db_.session(sessionId_)) mode_ = record->mode;
    ++revision_;
}

void HandSession::resume(storage::Id handId) { load(handId); }

void HandSession::setMode(storage::Mode mode) {
    mode_ = mode;
    if (sessionId_ != 0) db_.setSessionMode(sessionId_, mode);
}

std::optional<std::string> HandSession::startTable(const TableState& table, std::int64_t now, storage::Mode mode) {
    if (auto problem = validate(table)) return problem;
    const storage::Id session = db_.createSession(table.config, mode, now);
    load(db_.saveHand(session, 1, table, {}));
    return postRequired();
}

std::optional<std::string> HandSession::startNextHand() {
    if (!hasHand()) return "there is no hand yet";
    const auto next = poker::startNextHand(state());
    if (!next) return "the hand is not finished yet";
    if (auto problem = validate(*next)) return problem;
    load(db_.saveHand(sessionId_, handNumber_ + 1, *next, {}));
    return postRequired();
}

void HandSession::store(const EditResult& edit) {
    const std::vector<Event>& next = edit.result.events;
    const bool appendedOne = next.size() == events_.size() + 1 && std::equal(events_.begin(), events_.end(), next.begin());
    if (appendedOne) {
        db_.appendEvent(handId_, next.back());
    } else {
        db_.rewriteEvents(handId_, next);
    }
    events_ = next;
    replay_ = edit.result;
    ++revision_;
}

std::optional<std::string> HandSession::append(const Event& event) {
    if (!hasHand()) return "there is no hand yet";
    const EditResult edit = appendEvent(table_, events_, event);
    const auto& conflict = edit.result.conflict;
    if (conflict && (!conflict->eventIndex || *conflict->eventIndex >= events_.size())) {
        return conflictReason(*conflict, edit.result.events);
    }
    store(edit);
    return std::nullopt;
}

std::optional<std::string> HandSession::postRequired() {
    for (const RequiredPost& post : state().requiredPosts()) {
        const Event event = post.kind == RequiredPost::Kind::Ante ? Event{Ante{post.seat, post.amount}}
                                                                   : Event{PostBlind{post.seat, post.amount}};
        if (auto error = append(event)) return error;
    }
    return std::nullopt;
}

bool HandSession::undo() {
    if (!hasHand() || events_.empty()) return false;
    store(undoLast(table_, events_));
    return true;
}

void HandSession::replace(std::size_t index, const Event& event) { store(replaceEvent(table_, events_, index, event)); }
void HandSession::insert(std::size_t index, const Event& event) { store(insertEvent(table_, events_, index, event)); }
void HandSession::erase(std::size_t index) { store(eraseEvent(table_, events_, index)); }

}  // namespace poker::app
