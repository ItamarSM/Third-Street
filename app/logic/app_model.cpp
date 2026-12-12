#include "app/logic/app_model.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <map>
#include <utility>

#include "app/logic/format.h"
#include "core/opponent/notes.h"
#include "core/state/rules.h"
#include "core/version.h"

namespace poker::app {

AppModel::AppModel(storage::Database database, std::shared_ptr<const AdviceData> data, std::function<void()> resultReady)
    : session_(std::move(database)), input_(session_), data_(std::move(data)), resultReady_(std::move(resultReady)) {
    runner_ = std::make_unique<AdviceRunner>(data_, [this](AdviceResult result) {
        {
            std::lock_guard lock(inboxMutex_);
            inbox_.push_back(std::move(result));
        }
        inboxReady_.notify_all();
        if (resultReady_) resultReady_();
    });
    clock_ = [] { return static_cast<std::int64_t>(std::time(nullptr)); };
    book_.rebuild(session_.database());
    refreshNotes();
    previewRunner_ = std::make_unique<AdviceRunner>(data_, [this](AdviceResult result) {
        {
            std::lock_guard lock(inboxMutex_);
            previewInbox_.push_back(std::move(result));
        }
        inboxReady_.notify_all();
        if (resultReady_) resultReady_();
    });
}

AppModel::~AppModel() {
    runner_.reset();
    previewRunner_.reset();
}

template <class F>
auto AppModel::change(F&& f) {
    // What the hand looked like before, for the advice log (M10a).
    deliverResults();
    const bool had = session_.hasHand();
    const storage::Id handBefore = had ? session_.handId() : 0;
    const std::vector<Event> before = had ? session_.events() : std::vector<Event>{};
    const bool heroToAct = had && session_.state().toAct && *session_.state().toAct == session_.state().config.heroSeat;
    const std::optional<Advice> advice =
        shown_ && shown_->generation == generation_ && shown_->advice ? shown_->advice : std::nullopt;
    auto result = f();
    if (had && session_.hasHand() && session_.handId() == handBefore) {
        updateAdviceLog(before, heroToAct, advice);
    }
    afterChange();
    return result;
}

namespace {

// A voluntary action by `seat` (what a decision of hero's ends with).
bool actionBy(const Event& e, int seat) {
    const bool voluntary = std::holds_alternative<Fold>(e) || std::holds_alternative<Check>(e) ||
                           std::holds_alternative<Call>(e) || std::holds_alternative<Bet>(e) ||
                           std::holds_alternative<Raise>(e) || std::holds_alternative<AllIn>(e);
    return voluntary && seatOf(e) == seat;
}

}  // namespace

void AppModel::updateAdviceLog(const std::vector<Event>& before, bool heroToAct, const std::optional<Advice>& advice) {
    const std::vector<Event>& after = session_.events();
    if (after == before) return;
    storage::Database& db = session_.database();
    const storage::Id hand = session_.handId();
    const int hero = session_.table().config.heroSeat;
    // Hero acted on the advice on screen: record it.
    if (after.size() == before.size() + 1 && std::equal(before.begin(), before.end(), after.begin())) {
        if (heroToAct && advice && actionBy(after.back(), hero)) {
            db.logAdvice(hand, static_cast<int>(before.size()), *advice, std::string(poker::version()), clock_());
        }
        return;
    }
    // An edit: keep the rows that still fit.
    std::size_t prefix = 0;
    while (prefix < before.size() && prefix < after.size() && before[prefix] == after[prefix]) ++prefix;
    std::size_t suffix = 0;
    while (suffix < before.size() - prefix && suffix < after.size() - prefix &&
           before[before.size() - 1 - suffix] == after[after.size() - 1 - suffix]) {
        ++suffix;
    }
    storage::AdviceLogEdit e;
    e.prefix = prefix;
    e.changedEnd = before.size() - suffix;
    e.shift = static_cast<std::ptrdiff_t>(after.size()) - static_cast<std::ptrdiff_t>(before.size());
    if (e.shift == 0 && e.changedEnd == prefix + 1 && actionBy(before[prefix], hero) && actionBy(after[prefix], hero)) {
        e.keep = prefix;  // hero's own action changed: the advice still fits that spot
    }
    db.adjustAdviceLog(hand, e);
}

void AppModel::afterChange() {
    input_.sync();
    if (session_.revision() == seenRevision_) return;
    seenRevision_ = session_.revision();
    // A finished hand counts toward the players' stats; recount it if it was edited.
    if (session_.hasHand() && (session_.state().complete || book_.counts(session_.handId()))) {
        book_.updateHand(session_.database(), session_.handId());
    }
    regenerateNotes();
    ++generation_;
    input_.setSuggestedRaise(std::nullopt);
    const HandState& s = session_.state();
    selectedSeat_ = s.toAct ? *s.toAct : s.config.heroSeat;
    // Keep the step selection valid; after an edit that broke a later step, select that step.
    const auto& conflict = session_.replay().conflict;
    if (conflict && conflict->eventIndex) {
        selectedStep_ = static_cast<int>(*conflict->eventIndex);
    } else if (selectedStep_ >= static_cast<int>(session_.events().size())) {
        selectedStep_ = -1;
    }
    requestAdvice();
}

void AppModel::requestAdvice() {
    if (!session_.hasHand()) return;
    const HandState& s = session_.state();
    const bool heroTurn = !session_.replay().conflict && s.toAct && *s.toAct == s.config.heroSeat && s.heroCards.has_value();
    if (heroTurn) {
        requested_ = generation_;
        runner_->submit({generation_, session_.table(), session_.events(),
                         adviceSeed(session_.handId(), session_.events().size()), tableStats()});
    }
}

void AppModel::regenerateNotes() {
    if (!session_.hasHand() || !data_->postflop) return;
    storage::Database& db = session_.database();
    const storage::Id hand = session_.handId();
    const auto existing = db.handNotes(hand);
    const bool hadAuto = std::any_of(existing.begin(), existing.end(), [](const storage::NoteRecord& n) {
        return n.source == storage::NoteSource::Auto && !n.dismissed;
    });
    if (!session_.state().complete) {
        if (hadAuto) {
            db.deleteAutoNotes(hand);
            refreshNotes();
        }
        return;
    }
    db.deleteAutoNotes(hand);
    for (const AutoNote& n : analyseShowdown(session_.table(), session_.events(), *data_->postflop)) {
        const auto& player = session_.seatPlayers()[static_cast<std::size_t>(n.seat)];
        if (!player) continue;
        const std::string label(noteLabel(n.kind));
        const bool dismissed = std::any_of(existing.begin(), existing.end(), [&](const storage::NoteRecord& e) {
            return e.dismissed && e.playerId == *player && e.label == label;
        });
        if (dismissed) continue;  // the user deleted this note; analysing again does not bring it back
        db.addNote({0, *player, hand, static_cast<int>(n.eventIndex), storage::NoteSource::Auto, label, 1.0, n.text, clock_(), false});
    }
    refreshNotes();
}

void AppModel::refreshNotes() {
    notes_.clear();
    const storage::Database& db = session_.database();
    std::map<storage::Id, std::string> keyOf;
    for (const storage::PlayerRecord& p : db.allPlayers()) keyOf[p.id] = identityKey(p.nickname, p.sessionId);
    for (const storage::NoteListing& l : db.allNotes()) {
        if (l.note.dismissed) continue;
        const auto it = keyOf.find(l.note.playerId);
        if (it == keyOf.end()) continue;
        notes_.push_back({l.note.id, it->second, l.note.source, l.note.label, l.note.text, l.note.handId, l.handNumber});
    }
}

NoteCounts AppModel::noteCounts(const std::string& key) const {
    NoteCounts counts{};
    if (!data_->priors || !data_->priors->hasNoteStats()) return counts;
    for (const NoteEntry& n : notes_) {
        if (n.key != key || n.source != storage::NoteSource::Auto) continue;
        const auto kind = parseNoteLabel(n.label);
        if (!kind) continue;
        const double w = data_->priors->noteWeight(n.handId ? book_.handsAfter(key, *n.handId) : 0);
        WeightedCount& c = counts[static_cast<std::size_t>(noteStatOf(*kind))];
        c.chances += w;
        if (noteCountsAsDid(*kind)) c.times += w;
    }
    return counts;
}

std::optional<std::string> AppModel::addNote(const std::string& text) {
    const auto b = text.find_first_not_of(" \t");
    if (b == std::string::npos) return "Type the note first.";
    if (!session_.hasHand()) return "There is no table yet.";
    const int seat = selectedSeat_ >= 0 ? selectedSeat_ : session_.state().config.heroSeat;
    const auto& player = session_.seatPlayers()[static_cast<std::size_t>(seat)];
    if (!player) return "This seat has no player.";
    const auto e = text.find_last_not_of(" \t");
    session_.database().addNote({0, *player, session_.handId(), std::nullopt, storage::NoteSource::User, "note", 0.0,
                                 text.substr(b, e - b + 1), clock_(), false});
    refreshNotes();
    return std::nullopt;
}

void AppModel::deleteNote(std::int64_t noteId) {
    const auto it = std::find_if(notes_.begin(), notes_.end(), [&](const NoteEntry& n) { return n.id == noteId; });
    if (it == notes_.end()) return;
    if (it->source == storage::NoteSource::Auto) {
        session_.database().dismissNote(noteId);  // kept, so analysing the hand again does not bring it back
    } else {
        session_.database().deleteNote(noteId);
    }
    refreshNotes();
    ++generation_;  // the stats changed: advice again
    requestAdvice();
}

AppModel::Money AppModel::sessionMoney() const {
    Money m;
    if (!session_.hasHand()) return m;
    const storage::Database& db = session_.database();
    const storage::Id sid = session_.sessionId();
    const int hero = session_.table().config.heroSeat;
    const auto rebuys = [&](const std::vector<Event>& events) {
        Chips total = 0;
        for (const Event& e : events) {
            if (const auto* r = std::get_if<Rebuy>(&e); r && r->seat == hero) total += r->amount;
            if (const auto* a = std::get_if<AddOn>(&e); a && a->seat == hero) total += a->amount;
        }
        return total;
    };
    const auto hands = db.hands(sid);
    if (!startingStack_.count(sid) && !hands.empty()) {
        const auto first = std::min_element(hands.begin(), hands.end(), [](const auto& a, const auto& b) { return a.handNumber < b.handNumber; });
        startingStack_[sid] = db.loadHand(first->id).table.seats[static_cast<std::size_t>(hero)].stack;
    }
    m.buyIns = startingStack_.count(sid) ? startingStack_[sid] : 0;
    for (const storage::HandSummary& h : hands) {
        if (h.id == session_.handId()) {
            m.buyIns += rebuys(session_.events());
            if (session_.state().complete) {
                m.profit += h.heroNet.value_or(0);
                ++m.hands;
            }
            continue;
        }
        if (!handMoney_.count(h.id)) handMoney_[h.id] = {h.complete ? h.heroNet.value_or(0) : 0, rebuys(db.loadHand(h.id).events)};
        m.buyIns += handMoney_[h.id].second;
        if (h.complete) {
            m.profit += handMoney_[h.id].first;
            ++m.hands;
        }
    }
    return m;
}

bool AppModel::canEndSession() const {
    if (!session_.hasHand()) return false;
    if (session_.state().complete) return true;
    // A hand with nothing played yet (blinds, cards, table changes) can be left behind.
    return std::none_of(session_.events().begin(), session_.events().end(), [](const Event& e) {
        return std::holds_alternative<Fold>(e) || std::holds_alternative<Check>(e) || std::holds_alternative<Call>(e) ||
               std::holds_alternative<Bet>(e) || std::holds_alternative<Raise>(e) || std::holds_alternative<AllIn>(e) ||
               std::holds_alternative<Board>(e) || std::holds_alternative<Showdown>(e);
    });
}

void AppModel::resume(storage::Id handId) {
    change([&] {
        session_.resume(handId);
        return 0;
    });
}

std::optional<std::string> AppModel::startTable(const TableState& table, std::int64_t now) {
    return change([&] { return session_.startTable(table, now); });
}

bool AppModel::press(const KeyPress& key) {
    using K = KeyPress::Kind;
    if (editor_.open) {
        if (key.kind == K::Enter) {
            applyEdit();
            return true;
        }
        if (key.kind == K::Escape) {
            closeEditor();
            return true;
        }
        return false;  // the dialog's fields take the other keys
    }
    if (reviewOpen_) return pressReview(key);
    if (key.kind == K::Palette) {
        openPalette();
        return true;
    }
    const bool inputBusy = input_.raising() || input_.pendingRank() || !input_.pendingCards().empty();
    if (key.kind == K::Escape && selectedStep_ >= 0 && !inputBusy) {
        selectedStep_ = -1;
        return true;
    }
    if (change([&] { return input_.press(key); })) return true;

    // Keys the hand entry did not use: timeline steps.
    const int count = session_.hasHand() ? static_cast<int>(session_.events().size()) : 0;
    if (count == 0) return false;
    switch (key.kind) {
        case K::Left:
            selectStep(selectedStep_ < 0 ? count - 1 : std::max(0, selectedStep_ - 1));
            return true;
        case K::Right:
            if (selectedStep_ < 0) return false;
            selectStep(std::min(count - 1, selectedStep_ + 1));
            return true;
        case K::Delete:
            if (selectedStep_ < 0) return false;
            openEditor(EditOp::Erase);
            return true;
        case K::Text:
            if (key.ch == 'e' || key.ch == 'E') {
                openEditor(EditOp::Replace);
                return true;
            }
            if (key.ch == 'i' || key.ch == 'I') {
                openEditor(selectedStep_ >= 0 ? EditOp::Insert : EditOp::Append);
                return true;
            }
            return false;
        default: return false;
    }
}
bool AppModel::pickRank(Rank rank) { return change([&] { return input_.pickRank(rank); }); }
bool AppModel::pickSuit(Suit suit) { return change([&] { return input_.pickSuit(suit); }); }
bool AppModel::fold() { return change([&] { return input_.fold(); }); }
bool AppModel::checkOrCall() { return change([&] { return input_.checkOrCall(); }); }
bool AppModel::raise() { return change([&] { return input_.raise(); }); }
bool AppModel::confirm() { return change([&] { return input_.confirm(); }); }
bool AppModel::escape() { return change([&] { return input_.escape(); }); }
bool AppModel::undo() { return change([&] { return input_.undo(); }); }
void AppModel::selectChip(int index) { input_.selectChip(index); }
void AppModel::setAmountText(const std::string& text) { input_.setAmountText(text); }

void AppModel::replaceEvent(std::size_t index, const Event& event) {
    change([&] {
        session_.replace(index, event);
        return 0;
    });
}

void AppModel::selectSeat(int seat) {
    if (session_.hasHand() && seat >= 0 && seat < session_.state().config.seatCount) selectedSeat_ = seat;
}

bool AppModel::deliverResults() {
    std::vector<AdviceResult> results;
    std::vector<AdviceResult> previews;
    {
        std::lock_guard lock(inboxMutex_);
        results.swap(inbox_);
        previews.swap(previewInbox_);
    }
    bool changed = false;
    for (AdviceResult& r : previews) {
        if (!editor_.open || r.generation != editor_.generation) continue;
        editor_.advice = std::move(r);
        changed = true;
    }
    for (AdviceResult& r : results) {
        if (r.generation != generation_) continue;  // an older spot: the hand has moved on
        shown_ = std::move(r);
        changed = true;
    }
    if (changed && shown_ && shown_->generation == generation_ && shown_->advice) {
        const Advice& a = *shown_->advice;
        const bool sized = a.action == AdviceAction::Bet || a.action == AdviceAction::Raise || a.action == AdviceAction::AllIn;
        input_.setSuggestedRaise(sized ? std::optional<Chips>(a.amount) : std::nullopt);
    }
    return changed;
}

bool AppModel::waitForAdvice(std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (true) {
        deliverResults();
        if (requested_ != generation_ || (shown_ && shown_->generation == generation_)) return true;
        std::unique_lock lock(inboxMutex_);
        if (!inboxReady_.wait_until(lock, deadline, [&] { return !inbox_.empty(); })) return false;
    }
}

namespace {

std::vector<CardView> cardViews(std::span<const Card> cards, bool pending = false) {
    std::vector<CardView> out;
    for (const Card c : cards) out.push_back({displayCard(c), isRed(c), pending});
    return out;
}

std::string positionOf(const HandState& s, int seat) {
    const auto& p = s.seat(seat).position;
    return p ? std::string(toString(*p)) : std::string();
}

std::string nameWithPosition(const HandState& s, int seat) {
    const std::string pos = positionOf(s, seat);
    return playerName(s, seat) + (pos.empty() ? "" : " (" + pos + ")");
}

std::string payoutText(const HandState& s) {
    std::string out;
    for (std::size_t i = 0; i < s.payouts.size(); ++i) {
        if (i > 0) out += ", ";
        const Payout& p = s.payouts[i];
        out += playerName(s, p.seat) + (p.seat == s.config.heroSeat ? " win " : " wins ") + formatChips(p.amount);
    }
    return out;
}

// "45m", "2h 05m".
std::string durationText(std::int64_t seconds) {
    if (seconds < 3600) return std::to_string(seconds / 60) + "m";
    const auto minutes = seconds % 3600 / 60;
    return std::to_string(seconds / 3600) + "h " + (minutes < 10 ? "0" : "") + std::to_string(minutes) + "m";
}

// Profit in big blinds: "+1.5", "-10", "0".
std::string bigBlindsText(Chips profit, Chips bigBlind) {
    if (profit == 0 || bigBlind <= 0) return "0";
    char text[32];
    std::snprintf(text, sizeof text, "%+.1f", static_cast<double>(profit) / static_cast<double>(bigBlind));
    std::string out = text;
    if (out.size() > 2 && out.substr(out.size() - 2) == ".0") out.resize(out.size() - 2);
    return out;
}

struct SeatAction {
    std::string text;
    Street street = Street::Preflop;
};

// Timeline labels for every event, and each seat's latest action, by stepping through the hand.
struct Steps {
    std::vector<TimelineItem> items;
    std::array<SeatAction, kMaxSeats> lastAction{};
};

Steps stepThrough(const TableState& table, const ReplayResult& r) {
    Steps out;
    std::map<std::size_t, const Adjustment*> adjusted;
    for (const Adjustment& a : r.adjustments) adjusted[a.eventIndex] = &a;
    HandState step = startHand(table, r.state.overrides);
    for (std::size_t i = 0; i < r.events.size(); ++i) {
        const Event& event = r.events[i];
        TimelineItem item;
        item.text = eventLabel(step, event);
        if (const auto it = adjusted.find(i); it != adjusted.end()) {
            item.adjusted = true;
            item.originalText = eventLabel(step, it->second->original);
        }
        if (i < r.applied) {
            const std::string seatText = seatActionLabel(step, event);
            const Street street = step.street;
            applyEvent(step, event);
            if (const auto seat = seatOf(event); seat && !seatText.empty()) {
                out.lastAction[static_cast<std::size_t>(*seat)] = {seatText, street};
            }
        } else {
            item.conflict = r.conflict && r.conflict->eventIndex == i;
            item.notApplied = true;
        }
        out.items.push_back(std::move(item));
    }
    return out;
}

Chips potOf(const HandState& s) { return s.complete ? s.finalPot : s.pot(); }

bool isHeroTurn(const ReplayResult& r) {
    const HandState& s = r.state;
    return !r.conflict && s.toAct && *s.toAct == s.config.heroSeat && s.heroCards.has_value();
}

// Why there is no advice for this hand state.
std::string noAdviceReason(const ReplayResult& r, bool heroSkipped) {
    const HandState& s = r.state;
    const int hero = s.config.heroSeat;
    if (r.conflict) return "Fix the highlighted step to get advice.";
    if (s.complete) return "Hand complete.";
    if (!s.seat(hero).dealtIn) return "You are not dealt in this hand.";
    if (s.seat(hero).folded) return "You folded.";
    if (!s.heroCards) return heroSkipped ? "Enter your cards (press H) to get advice." : "Enter your cards to get advice.";
    if (isHeroTurn(r)) return "Advice for your turn.";
    return "Advice appears when it is your turn.";
}

std::string prompt(const Expectation& e, const HandState& s, const InputController& input) {
    switch (e.kind) {
        case Expect::NoHand: return "Set up a table to start.";
        case Expect::Conflict: return "Fix this first: " + e.problem + ".";
        case Expect::Posts: return "Press Enter to post the blinds.";
        case Expect::HeroCards: return "Enter your cards: rank, then suit. Esc skips.";
        case Expect::Board:
            return s.board.empty() ? "Enter the flop: three cards, rank then suit."
                   : s.board.size() == 3 ? "Enter the turn: rank, then suit."
                                         : "Enter the river: rank, then suit.";
        case Expect::ShowCards:
            return e.seat == s.config.heroSeat ? "Enter your cards for the showdown. Esc if you mucked."
                                               : "Cards shown by " + playerName(s, e.seat) + ": rank, then suit. Esc if mucked.";
        case Expect::AwardPot: {
            std::string text = std::string("Who wins the ") + (e.pot == 0 ? "main pot" : "side pot " + std::to_string(e.pot)) +
                               "? Type seat numbers, then Enter.";
            if (!input.awardSeats().empty()) {
                text += " Chosen:";
                for (const int seat : input.awardSeats()) text += " " + playerName(s, seat);
            }
            return text;
        }
        case Expect::Complete: return "Hand complete: " + payoutText(s) + ". Press Enter for the next hand.";
        case Expect::Action: return "";
    }
    return "";
}

}  // namespace

// Seat cards for a hand state: names, stacks, positions, each seat's latest action, hints.
std::vector<SeatView> seatViews(const HandState& s, const std::array<SeatAction, kMaxSeats>& lastAction, int selected) {
    std::vector<SeatView> out;
    const int hero = s.config.heroSeat;
    for (int i = 0; i < s.config.seatCount; ++i) {
        const SeatState& seat = s.seat(i);
        SeatView sv;
        sv.seat = i;
        sv.slot = (i - hero + s.config.seatCount) % s.config.seatCount;
        sv.occupied = seat.status != SeatStatus::Empty || seat.dealtIn;
        sv.name = sv.occupied ? playerName(s, i) : "Empty seat " + std::to_string(i + 1);
        sv.position = positionOf(s, i);
        sv.stack = sv.occupied ? formatChips(seat.stack) : "";
        sv.hero = i == hero;
        sv.folded = seat.folded;
        sv.allIn = seat.allIn;
        sv.toAct = s.toAct && *s.toAct == i;
        sv.button = s.button == i && s.seat(i).dealtIn;
        sv.selected = i == selected;
        sv.sittingOut = seat.status == SeatStatus::SittingOut || (sv.occupied && !seat.dealtIn && s.started);
        const SeatAction& last = lastAction[static_cast<std::size_t>(i)];
        if (sv.folded) {
            sv.action = "Folded";
        } else if (!last.text.empty() && (last.street == s.street || sv.allIn)) {
            sv.action = last.text;
        } else if (sv.sittingOut) {
            sv.action = "Sitting out";
        }
        if (sv.occupied) {
            std::vector<std::string> hints;
            if (seat.pendingStatus == SeatStatus::SittingOut) hints.push_back("Sits out next hand");
            if (seat.pendingStatus == SeatStatus::Active) hints.push_back("Back next hand");
            if (seat.pendingStatus == SeatStatus::WaitingForBB) hints.push_back("Back next hand, waiting for the big blind");
            if (seat.missedBlind) hints.push_back("May owe a blind");
            for (const auto& h : hints) sv.hint += (sv.hint.empty() ? "" : " · ") + h;
        }
        if (const auto known = s.knownCards(i)) sv.cards = cardViews(*known);
        out.push_back(std::move(sv));
    }
    return out;
}

namespace {

// "12 Dec 16:40" in local time.
std::string dateText(std::int64_t unixSeconds) {
    const std::time_t t = static_cast<std::time_t>(unixSeconds);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%d %b %H:%M", &local);
    return buf;
}

std::string resultText(const std::optional<Chips>& net, bool complete) {
    if (!complete || !net) return "Unfinished";
    return (*net > 0 ? "+" : *net < 0 ? "-" : "") + formatChips(*net < 0 ? -*net : *net);
}

std::string cardsText(const std::optional<std::array<Card, 2>>& cards) {
    if (!cards) return "Cards not entered";
    return displayCard((*cards)[0]) + " " + displayCard((*cards)[1]);
}

std::string decisionsText(int decisions, std::optional<int> differed) {
    if (decisions == 0) return "No decisions of yours";
    std::string out = std::to_string(decisions) + (decisions == 1 ? " decision" : " decisions");
    if (!differed) return out + " · open to recompute";
    return out + (*differed == 0 ? " · all matched" : " · " + std::to_string(*differed) + " differed");
}

}  // namespace

void AppModel::loadReviewRows() {
    const std::optional<std::int64_t> keep =
        reviewRow_ >= 0 && reviewRow_ < static_cast<int>(reviewRows_.size()) ? std::optional(reviewRows_[static_cast<std::size_t>(reviewRow_)].handId)
                                                                            : std::nullopt;
    reviewRows_ = review().hands(std::nullopt, reviewDifferedOnly_ ? ReviewFilter::Differed : ReviewFilter::All);
    reviewRow_ = reviewRows_.empty() ? -1 : 0;
    for (std::size_t i = 0; keep && i < reviewRows_.size(); ++i) {
        if (reviewRows_[i].handId == *keep) reviewRow_ = static_cast<int>(i);
    }
}

void AppModel::openReview() {
    if (editor_.open) closeEditor();
    reviewOpen_ = true;
    reviewRow_ = -1;
    reviewHand_.reset();
    reviewLoaded_.reset();
    reviewDecision_ = -1;
    loadReviewRows();
}

void AppModel::closeReview() {
    reviewOpen_ = false;
    reviewRows_.clear();
    reviewHand_.reset();
    reviewLoaded_.reset();
    reviewRow_ = reviewDecision_ = -1;
}

void AppModel::reviewSelectRow(int row) {
    if (reviewRows_.empty()) return;
    reviewRow_ = std::clamp(row, 0, static_cast<int>(reviewRows_.size()) - 1);
}

void AppModel::reviewOpenHand(int row) {
    reviewSelectRow(row);
    if (reviewRow_ < 0) return;
    HandListing& listing = reviewRows_[static_cast<std::size_t>(reviewRow_)];
    reviewHand_ = review().hand(listing.handId);
    reviewLoaded_ = session_.database().loadHand(listing.handId);
    reviewDecision_ = reviewHand_->decisions.empty() ? -1 : 0;
    // Once opened, the hand's count is known (recomputed decisions included).
    listing.differed = reviewHand_->differed;
}

void AppModel::reviewSelectDecision(int index) {
    if (!reviewHand_ || reviewHand_->decisions.empty()) return;
    reviewDecision_ = std::clamp(index, 0, static_cast<int>(reviewHand_->decisions.size()) - 1);
}

void AppModel::reviewStep(int delta) { reviewSelectDecision(reviewDecision_ + delta); }

void AppModel::reviewSetDifferedOnly(bool only) {
    reviewDifferedOnly_ = only;
    loadReviewRows();
}

void AppModel::reviewRecomputeOutdated() {
    if (!reviewHand_) return;
    reviewHand_ = review().hand(reviewHand_->handId, true);
    reviewSelectDecision(reviewDecision_);
}

bool AppModel::pressReview(const KeyPress& key) {
    using K = KeyPress::Kind;
    switch (key.kind) {
        case K::Up: reviewSelectRow(reviewRow_ - 1); break;
        case K::Down: reviewSelectRow(reviewRow_ + 1); break;
        case K::Enter: reviewOpenHand(reviewRow_); break;
        case K::Left: reviewStep(-1); break;
        case K::Right: reviewStep(+1); break;
        case K::Home: reviewSelectDecision(0); break;
        case K::End:
            if (reviewHand_) reviewSelectDecision(static_cast<int>(reviewHand_->decisions.size()) - 1);
            break;
        case K::Escape: closeReview(); break;
        case K::Text:
            if (key.ch == 'f' || key.ch == 'F') reviewSetDifferedOnly(!reviewDifferedOnly_);
            if (key.ch == 'r' || key.ch == 'R') reviewRecomputeOutdated();
            break;
        default: break;
    }
    return true;  // the review takes every key: the live hand is never changed from here
}

void AppModel::fillReview(ReviewView& v) const {
    v.open = reviewOpen_;
    if (!reviewOpen_) return;
    v.differedOnly = reviewDifferedOnly_;
    v.listTitle = std::string(reviewDifferedOnly_ ? "Hands that differed" : "Saved hands") + " · " + std::to_string(reviewRows_.size());
    if (reviewRows_.empty()) {
        v.emptyText = reviewDifferedOnly_ ? "No hand is known to differ from the advice. Press F to show every hand."
                                          : "No saved hands yet. Hands appear here as you play them.";
    }
    v.selectedRow = reviewRow_;
    for (std::size_t i = 0; i < reviewRows_.size(); ++i) {
        const HandListing& h = reviewRows_[i];
        ReviewRowView r;
        r.handId = h.handId;
        r.title = "Hand " + std::to_string(h.handNumber) + " · session " + dateText(h.sessionStartedAt);
        r.cards = cardsText(h.heroCards);
        r.result = resultText(h.heroNet, h.complete);
        r.negative = h.heroNet && *h.heroNet < 0;
        r.decisions = decisionsText(h.decisions, h.logged == h.decisions || h.differed ? h.differed : std::nullopt);
        r.differed = h.differed && *h.differed > 0;
        r.selected = static_cast<int>(i) == reviewRow_;
        r.open = reviewHand_ && reviewHand_->handId == h.handId;
        v.rows.push_back(std::move(r));
    }
    bool anyOutdated = false;
    if (reviewHand_ && reviewLoaded_) {
        const HandReview& h = *reviewHand_;
        v.handOpen = true;
        v.handTitle = "Hand " + std::to_string(h.handNumber);
        for (const HandListing& l : reviewRows_) {
            if (l.handId == h.handId) v.handTitle += " · session " + dateText(l.sessionStartedAt);
        }
        v.handSub = cardsText(h.heroCards) + " · " + resultText(h.heroNet, h.complete) + " · " +
                    decisionsText(static_cast<int>(h.decisions.size()), h.differed);
        if (h.recomputed > 0) v.handSub += " · " + std::to_string(h.recomputed) + " recomputed";
        v.decision = reviewDecision_;
        for (std::size_t i = 0; i < h.decisions.size(); ++i) {
            const DecisionReview& d = h.decisions[i];
            ReviewDecisionView dv;
            dv.title = "Decision " + std::to_string(i + 1) + " · " + streetName(d.street) + " · pot " + formatChips(d.pot) +
                       (d.toCall > 0 ? " · " + formatChips(d.toCall) + " to call" : "");
            if (d.advice) {
                const Advice& a = *d.advice;
                dv.advice = adviceHeadline(a);
                dv.mix = adviceMix(a);
                if (a.equity) {
                    dv.equity = "Equity " + percent(*a.equity) + (a.requiredEquity ? " · needed " + percent(*a.requiredEquity) : "");
                }
                dv.reason = a.reason;
            } else {
                dv.advice = "No advice";
                dv.reason = d.error.empty() ? "The app gives no advice for this spot." : "Could not compute the advice: " + d.error;
            }
            dv.recomputed = d.origin == AdviceOrigin::Recomputed;
            dv.outdated = d.origin == AdviceOrigin::Outdated;
            anyOutdated = anyOutdated || dv.outdated;
            if (!d.originText.empty()) {
                dv.label = d.originText;
            } else if (d.advice && d.advice->strategySource == StrategySource::Approximate) {
                dv.label = "Approximate chart: solved without betting after the flop, not full solver output.";
            } else if (d.advice && d.advice->strategySource == StrategySource::Imported) {
                dv.label = "Imported chart, not checked by the app.";
            } else if (d.advice && d.advice->placeholder) {
                dv.label = "Placeholder data: not solver output.";
            }
            dv.yours = "You " + d.yourText;
            dv.verdict = d.judgement.text;
            dv.differed = d.judgement.verdict == Verdict::Differed;
            dv.sizeDiffers = d.judgement.sizeDiffers;
            dv.selected = static_cast<int>(i) == reviewDecision_;
            v.decisions.push_back(std::move(dv));
        }
        if (!h.decisions.empty()) {
            v.stepText = "Decision " + std::to_string(reviewDecision_ + 1) + " of " + std::to_string(h.decisions.size());
        } else {
            v.stepText = "No decisions of yours in this hand";
        }
        // The table as hero faced the selected decision (or the hand's end without decisions).
        const storage::LoadedHand& loaded = *reviewLoaded_;
        const std::size_t upTo = reviewDecision_ >= 0 ? h.decisions[static_cast<std::size_t>(reviewDecision_)].eventIndex
                                                      : loaded.events.size();
        const std::vector<Event> prefix(loaded.events.begin(), loaded.events.begin() + static_cast<std::ptrdiff_t>(upTo));
        const ReplayResult r = replay(loaded.table, prefix);
        const Steps steps = stepThrough(loaded.table, r);
        v.seats = seatViews(r.state, steps.lastAction, r.state.toAct.value_or(loaded.table.config.heroSeat));
        v.board = cardViews(r.state.board);
        v.potText = "Pot " + formatChips(r.state.complete ? r.state.finalPot : r.state.pot());
    }
    v.help = "\u2191 \u2193 choose a hand \u00b7 Enter open \u00b7 \u2190 \u2192 decisions \u00b7 F only hands that differed";
    if (anyOutdated) v.help += " \u00b7 R recompute outdated";
    v.help += " \u00b7 Esc back to the table";
}

ScreenView AppModel::view() const {
    ScreenView v;
    fillReview(v.review);
    const Expectation e = input_.expectation();
    v.expect = e.kind;
    v.message = input_.message();
    v.hasHand = session_.hasHand();
    v.action.prompt = prompt(e, session_.state(), input_);
    v.action.header = "Action";
    v.advice.message = "Advice appears once a table is set up.";
    if (!v.hasHand) return v;

    const ReplayResult& r = session_.replay();
    const HandState& s = r.state;
    const TableConfig& config = s.config;
    const int hero = config.heroSeat;

    // Top bar.
    int players = s.playersDealt;
    if (players == 0) {
        for (int i = 0; i < config.seatCount; ++i) players += s.seat(i).status == SeatStatus::Active ? 1 : 0;
    }
    v.tableText = formatChips(config.stakes.smallBlind) + " / " + formatChips(config.stakes.bigBlind) +
                  (config.stakes.ante > 0 ? " ante " + formatChips(config.stakes.ante) : "") + " · " +
                  std::to_string(players) + " players · Hand " + std::to_string(session_.handNumber());
    v.streetText = s.complete ? "Hand complete" : streetName(s.street);
    v.potText = s.complete ? "Pot " + formatChips(s.finalPot) : "Pot " + formatChips(s.pot());

    // Timeline and each seat's latest action.
    Steps steps = stepThrough(session_.table(), r);
    const auto& lastAction = steps.lastAction;
    v.timeline = std::move(steps.items);
    if (selectedStep_ >= 0 && selectedStep_ < static_cast<int>(v.timeline.size())) {
        v.timeline[static_cast<std::size_t>(selectedStep_)].selected = true;
        v.selectedStep = selectedStep_;
    }
    v.timelineTitle = "Hand " + std::to_string(session_.handNumber()) + " timeline";

    // Seats.
    const int selected = selectedSeat_ >= 0 ? selectedSeat_ : hero;
    v.seats = seatViews(s, lastAction, selected);
    v.selectedSeat = selected;
    {
        StatsView& st = v.stats;
        st.playerName = s.seat(selected).name.empty() ? playerName(s, selected) : session_.table().seats[static_cast<std::size_t>(selected)].name;
        const PlayerTotals* t = book_.totals(seatKey(selected));
        if (!t) {
            st.handsText = "0 hands seen";
            st.emptyText = isDefaultSeatName(st.playerName)
                               ? "No finished hands yet. Stats count finished hands; an unnamed seat is tracked in this session only."
                               : "No finished hands yet. Stats count finished hands, in every session under the same name.";
        } else {
            st.handsText = std::to_string(t->hands) + (t->hands == 1 ? " hand seen" : " hands seen");
            for (std::size_t i = 0; i < kStatCount; ++i) {
                const StatCount& c = t->counts[i];
                const std::string label(statLabel(static_cast<Stat>(i)));
                st.chips.push_back(c.chances == 0 ? label + " –"
                                                  : label + " " + percent(c.share()) + " (" + std::to_string(c.times) + "/" +
                                                        std::to_string(c.chances) + ")");
            }
            if (const auto ps = statsForSeat(selected)) {
                st.usedText = std::string("Used by the advice, shrunk toward ") +
                              (data_->priors && data_->priors->placeholder() ? "placeholder priors" : "priors") + ": ";
                for (std::size_t i = 0; i < kStatCount; ++i) {
                    st.usedText += (i ? " · " : "") + std::string(statLabel(static_cast<Stat>(i))) + " " + percent(ps->shrunk[i]);
                }
                if (ps->hasNoteStats && (ps->noteCounts[0].chances > 0 || ps->noteCounts[1].chances > 0)) {
                    for (std::size_t i = 0; i < kNoteStatCount; ++i) {
                        if (ps->noteCounts[i].chances <= 0) continue;
                        st.usedText += " · " + std::string(noteStatLabel(static_cast<NoteStat>(i))) + " " + percent(ps->noteShrunk[i]) +
                                       " (from notes)";
                    }
                }
            }
        }
        // Notes for this player, newest first.
        const std::string key = seatKey(selected);
        for (auto it = notes_.rbegin(); it != notes_.rend(); ++it) {
            if (it->key != key) continue;
            const bool automatic = it->source == storage::NoteSource::Auto;
            st.notes.push_back({it->id,
                                std::string(automatic ? "Auto" : "Note") + (it->handNumber ? " · hand " + std::to_string(*it->handNumber) : ""),
                                it->text, automatic});
        }
        st.canAddNote = session_.seatPlayers()[static_cast<std::size_t>(selected)].has_value();
        if (st.notes.empty()) st.notesText = "No notes yet. Shown hands add automatic notes; press N to add your own.";
    }
    {
        const Money money = sessionMoney();
        ProfitView& p = v.profit;
        p.known = true;
        p.negative = money.profit < 0;
        p.trackedStack = money.buyIns + money.profit;
        p.text = (money.profit > 0 ? "+" : "") + formatChips(money.profit) + " · " + bigBlindsText(money.profit, config.stakes.bigBlind) + " bb";
        const auto record = session_.database().session(session_.sessionId());
        const std::int64_t seconds = record ? std::max<std::int64_t>(0, clock_() - record->startedAt) : 0;
        p.sub = "Session profit · " + durationText(seconds) + " · " + std::to_string(money.hands) + (money.hands == 1 ? " hand" : " hands");
    }
    const std::string selectedPosition = positionOf(s, selected);
    v.notesTitle = playerName(s, selected) + (selectedPosition.empty() ? "" : " · " + selectedPosition) + " · notes and stats";

    // Board: dealt cards, then the ones being entered.
    v.board = cardViews(s.board);
    if (e.kind == Expect::Board) {
        for (CardView c : cardViews(input_.pendingCards(), true)) v.board.push_back(c);
    }

    // Card picker.
    const bool wantsCards = e.kind == Expect::HeroCards || e.kind == Expect::Board || e.kind == Expect::ShowCards;
    v.picker.active = wantsCards;
    const std::vector<Card> used = input_.usedCards().toVector();
    v.picker.inUse = used.empty() ? "No cards in use" : "In use: " + displayCards(used);
    v.picker.pendingRank = input_.pendingRank() ? static_cast<int>(*input_.pendingRank()) : -1;
    for (int suit = 0; suit < kSuitCount; ++suit) v.picker.suitEnabled[static_cast<std::size_t>(suit)] = wantsCards && input_.suitAvailable(static_cast<Suit>(suit));
    if (wantsCards) v.picker.pending = cardViews(input_.pendingCards(), true);

    // Action entry.
    if (e.kind == Expect::Action) {
        const LegalActions legal = s.legalActions();
        ActionView& a = v.action;
        a.active = true;
        a.header = "Action for: " + nameWithPosition(s, e.seat);
        a.actor = playerName(s, e.seat);
        a.canFold = legal.fold;
        a.canCheckCall = legal.check || legal.call;
        a.checkCallText = legal.check ? "Check" : "Call " + formatChips(legal.callAmount);
        const auto chips = sizeChips(s);
        a.canRaise = !chips.empty();
        a.raiseText = legal.bet ? "Bet" : legal.raise ? "Raise" : "All-in";
        a.raising = input_.raising();
        for (std::size_t i = 0; i < chips.size(); ++i) {
            a.chips.push_back({chips[i].label + " " + formatChips(chips[i].to), static_cast<int>(i) == input_.selectedChip()});
        }
        a.amountLabel = legal.bet ? "Bet" : "Raise to";
        a.amountText = input_.amountText();
        if (a.canRaise) {
            a.hint = "Only legal actions are offered. Min " + std::string(legal.bet ? "bet" : "raise") + " is " +
                     formatChips(chips.front().to) + ".";
        } else {
            a.hint = "Only legal actions are offered.";
        }
        if (input_.heroCardsSkipped() && !s.heroCards) a.hint += " Press H to enter your cards.";
    }

    // Advice.
    AdviceView& adv = v.advice;
    const bool requestedNow = requested_ == generation_;
    const bool current = shown_ && shown_->generation == generation_;
    const auto fill = [&](const AdviceResult& result) {
        if (!result.error.empty()) {
            adv.state = AdviceView::State::Error;
            adv.message = "Advice failed: " + result.error;
            return;
        }
        if (!result.advice) {
            adv.state = AdviceView::State::Empty;
            adv.message = "No advice for this spot.";
            return;
        }
        const Advice& a = *result.advice;
        adv.state = AdviceView::State::Ready;
        adv.headline = adviceHeadline(a);
        adv.recommended = a.action == AdviceAction::Fold                                    ? "fold"
                          : a.action == AdviceAction::Check || a.action == AdviceAction::Call ? "checkcall"
                                                                                             : "raise";
        adv.mix = adviceMix(a);
        adv.confidence = "Confidence: " + std::string(toString(a.confidence));
        adv.confidenceNotes = a.confidenceNotes;
        adv.reason = a.reason;
        adv.tendency = a.tendency.value_or("");
        if (a.placeholder) adv.placeholderNote = "Placeholder data: not solver output.";
        // A table that is not placeholder says what it is; placeholder ranges behind the equity
        // shown are still named.
        const std::string rangesNote = a.placeholder ? " The equity shown uses placeholder opponent ranges." : "";
        if (a.strategySource == StrategySource::Approximate) {
            adv.placeholderNote = "Approximate chart: solved without betting after the flop, not full solver output." + rangesNote;
        }
        if (a.strategySource == StrategySource::Imported) adv.placeholderNote = "Imported chart, not checked by the app." + rangesNote;
        if (a.equity) {
            adv.hasEquity = true;
            adv.equity = *a.equity;
            adv.equityText = percent(*a.equity);
            char detail[64];
            if (a.equityExact) {
                std::snprintf(detail, sizeof detail, "exact");
            } else {
                std::snprintf(detail, sizeof detail, "Monte Carlo, ±%.1f%%", 100.0 * 2.0 * a.equityStandardError);
            }
            adv.equityDetail = detail;
        }
        if (a.requiredEquity) {
            adv.hasRequired = true;
            adv.required = *a.requiredEquity;
            adv.requiredText = percent(*a.requiredEquity);
            adv.requiredLabel = "Equity needed to just call " + formatChips(s.legalActions().callAmount);
        }
    };
    if (requestedNow && current) {
        fill(*shown_);
    } else if (requestedNow) {
        adv.state = AdviceView::State::Computing;
        adv.message = "Computing advice…";
        if (shown_ && shown_->advice) {
            fill(*shown_);
            adv.state = AdviceView::State::Computing;
            adv.stale = true;
            adv.recommended.clear();  // the old advice may be for another spot
        }
    } else {
        adv.message = noAdviceReason(r, input_.heroCardsSkipped());
    }

    // Edit dialog, table tool or command palette.
    if (editor_.open) {
        EditorView& ed = v.editor;
        const auto& events = session_.events();
        const std::size_t n = events.size();
        ed.open = true;
        ed.palette = editor_.palette;
        ed.command = editor_.command;
        const std::string step = "step " + std::to_string(editor_.index + 1);
        switch (editor_.op) {
            case EditOp::Replace: ed.op = "replace"; ed.title = "Edit " + step; ed.applyText = "Apply"; break;
            case EditOp::Insert: ed.op = "insert"; ed.title = "Insert a step before " + step; ed.applyText = "Insert"; break;
            case EditOp::Erase: ed.op = "erase"; ed.title = "Delete " + step; ed.applyText = "Delete"; break;
            case EditOp::Append: ed.op = "append"; ed.applyText = "Add"; break;
        }
        const auto kindIt = editor_.draft.find("kind");
        ed.kind = kindIt == editor_.draft.end() ? "" : kindIt->second;
        const EventKind* kind = findKind(ed.kind);
        if (editor_.op == EditOp::Append) ed.title = editor_.palette ? "Command" : kind ? kind->label : "Add a step";
        if (kind && editor_.op != EditOp::Erase && !editor_.palette) {
            for (const FieldSpec& f : kind->fields) {
                const auto it = editor_.draft.find(f.key);
                ed.fields.push_back({f.key, f.label, it == editor_.draft.end() ? "" : it->second});
            }
        }
        ed.error = editor_.error;
        ed.canApply = editor_.canApply;
        ed.statsText = "Player stats: none recorded yet, so this change moves no stats.";
        ed.adviceBefore = adv.state == AdviceView::State::Ready ? adv.headline
                          : adv.state == AdviceView::State::Computing ? "Computing…"
                                                                      : adv.message;
        if (editor_.op == EditOp::Replace || editor_.op == EditOp::Erase) {
            if (editor_.index < v.timeline.size()) ed.oldText = v.timeline[editor_.index].text;
        }
        if (editor_.playerCommand == "review") {
            ed.newText = "Opens the Study review: your saved hands, with the app's advice beside what you did. Esc returns here.";
            ed.applyText = "Open review";
        } else if (editor_.playerCommand == "end" && editor_.canApply) {
            const Money money = sessionMoney();
            const Chips tracked = money.buyIns + money.profit;
            const Chips bb = s.config.stakes.bigBlind;
            const auto record = session_.database().session(session_.sessionId());
            const std::int64_t seconds = record ? std::max<std::int64_t>(0, clock_() - record->startedAt) : 0;
            const std::string duration = durationText(seconds);
            const std::string signedProfit = (money.profit > 0 ? "+" : "") + formatChips(money.profit);
            const std::string bbs = bigBlindsText(money.profit, bb);
            ed.newText = "Ends the session: " + std::to_string(money.hands) + (money.hands == 1 ? " hand" : " hands") + " in " +
                         duration + ". Buy-ins " + formatChips(money.buyIns) + ", tracked stack " + formatChips(tracked) +
                         " (profit " + signedProfit + ", " + bbs + " bb). Cash-out " + formatChips(editor_.cashOut) + ".";
            if (editor_.cashOut != tracked) {
                const Chips diff = editor_.cashOut - tracked;
                ed.conflictText = "Mismatch: you entered " + formatChips(editor_.cashOut) + ", but the tracked stack is " +
                                  formatChips(tracked) + " (" + formatChips(diff < 0 ? -diff : diff) + (diff < 0 ? " less" : " more") +
                                  "). A missed rebuy, add-on or pot can explain it; the session is saved with the amount you entered.";
            }
            ed.applyText = "End session";
        } else if (!editor_.playerCommand.empty() && editor_.canApply) {
            const PlayerTotals* t = book_.totals(identityKey(editor_.playerFrom, session_.sessionId()));
            const int hands = t ? t->hands : 0;
            const std::string handsText = std::to_string(hands) + (hands == 1 ? " finished hand" : " finished hands");
            const std::string where = isDefaultSeatName(editor_.playerFrom) ? " in this session" : " in every session";
            if (editor_.playerCommand == "rename") {
                ed.newText = "Renames " + editor_.playerFrom + " to " + editor_.playerTo + where + " (" + handsText + ").";
            } else if (editor_.playerCommand == "merge") {
                ed.newText = "Merges " + editor_.playerFrom + " into " + editor_.playerTo + ": " + editor_.playerTo +
                             "'s stats will include " + editor_.playerFrom + "'s " + handsText + ".";
            } else {
                ed.newText = "Starts " + editor_.playerFrom + "'s stats again. Their " + handsText +
                             " move to \u201c" + editor_.playerFrom + " (before reset)\u201d, which can be merged back later.";
            }
            ed.applyText = editor_.playerCommand == "rename" ? "Rename" : editor_.playerCommand == "merge" ? "Merge" : "Reset";
        }
        if (editor_.result) {
            const ReplayResult& after = editor_.result->result;
            const Steps afterSteps = stepThrough(session_.table(), after);
            const std::size_t at = editor_.op == EditOp::Append ? n : editor_.index;
            if (editor_.op == EditOp::Erase) {
                ed.newText = "Removed";
            } else if (at < afterSteps.items.size()) {
                ed.newText = afterSteps.items[at].text;
            }
            const Chips before = potOf(s);
            const Chips later = potOf(after.state);
            ed.potText = before == later ? "Pot stays " + formatChips(before)
                                         : "Pot " + formatChips(before) + " → " + formatChips(later);
            for (const Adjustment& a : after.adjustments) {
                if (a.eventIndex < editor_.result->firstChanged || a.eventIndex >= afterSteps.items.size()) continue;
                const TimelineItem& item = afterSteps.items[a.eventIndex];
                ed.fixes.push_back("Step " + std::to_string(a.eventIndex + 1) + ": \u201c" + item.originalText +
                                   "\u201d becomes \u201c" + item.text + "\u201d.");
            }
            if (r.conflict && !after.conflict) ed.fixes.push_back("The illegal step is fixed.");
            if (after.conflict && after.conflict->eventIndex) {
                const std::size_t c = *after.conflict->eventIndex;
                const std::string label = c < afterSteps.items.size() ? afterSteps.items[c].text : "";
                ed.conflictText = "\u201c" + label + "\u201d (step " + std::to_string(c + 1) + " after the change) becomes illegal: " +
                                  conflictReason(*after.conflict, after.events) + ". It stays in the timeline, highlighted, for you to fix.";
            }
            if (editor_.adviceRequested) {
                if (!editor_.advice) {
                    ed.adviceAfter = "Computing…";
                    ed.adviceComputing = true;
                } else if (!editor_.advice->error.empty()) {
                    ed.adviceAfter = "Advice failed: " + editor_.advice->error;
                } else {
                    ed.adviceAfter = editor_.advice->advice ? adviceHeadline(*editor_.advice->advice) : "No advice for this spot.";
                }
            } else {
                ed.adviceAfter = noAdviceReason(after, input_.heroCardsSkipped());
            }
            if (editor_.event && isTableEvent(*editor_.event) && s.started && !s.complete) {
                const Event& ev = *editor_.event;
                if (std::holds_alternative<Rebuy>(ev) || std::holds_alternative<AddOn>(ev) ||
                    std::holds_alternative<SitDown>(ev) || std::holds_alternative<MoveSeat>(ev)) {
                    ed.note = "This hand is in progress: the change takes effect at the next hand.";
                } else if (std::holds_alternative<StandUp>(ev)) {
                    ed.note = "Mid-hand, their cards fold now and their chips in the pot stay there. The seat is empty from the next hand.";
                }
            }
        }
    }
    return v;
}

void AppModel::selectStep(int index) {
    const int count = session_.hasHand() ? static_cast<int>(session_.events().size()) : 0;
    selectedStep_ = index >= 0 && index < count ? index : -1;
}

void AppModel::openEditor(EditOp op, std::optional<std::size_t> index, const std::string& kind) {
    if (!session_.hasHand()) return;
    const auto& events = session_.events();
    const HandState& s = session_.state();
    Editor ed;
    ed.open = true;
    ed.op = op;
    if (op != EditOp::Append) {
        if (events.empty()) return;
        std::size_t i = index ? *index : selectedStep_ >= 0 ? static_cast<std::size_t>(selectedStep_) : events.size() - 1;
        if (i >= events.size()) return;
        ed.index = i;
        ed.draft = draftFor(events[i]);
        selectedStep_ = static_cast<int>(i);
    } else {
        ed.index = events.size();
        ed.draft = {{"kind", kind.empty() ? "fold" : kind}};
        const int seat = selectedSeat_ >= 0 ? selectedSeat_ : s.config.heroSeat;
        ed.draft["seat"] = std::to_string(seat + 1);
        const std::string id = ed.draft["kind"];
        const Chips bb = s.config.stakes.bigBlind;
        if (id == "button") ed.draft["seat"] = std::to_string(s.button + 1);
        if (id == "blinds") {
            ed.draft["seat"] = s.smallBlindSeat < 0 ? "0" : std::to_string(s.smallBlindSeat + 1);
            ed.draft["seat2"] = std::to_string(s.bigBlindSeat + 1);
        }
        if (id == "rebuy" || id == "addon" || id == "sit") ed.draft["amount"] = std::to_string(100 * bb);
    }
    if (!kind.empty() && op != EditOp::Append) ed.draft["kind"] = kind;
    editor_ = std::move(ed);
    refreshPreview();
}

void AppModel::openPalette(const std::string& prefill) {
    if (!session_.hasHand()) return;
    Editor ed;
    ed.open = true;
    ed.palette = true;
    ed.op = EditOp::Append;
    ed.index = session_.events().size();
    ed.command = prefill;
    editor_ = std::move(ed);
    refreshPreview();
}

void AppModel::setDraftField(const std::string& key, const std::string& value) {
    if (!editor_.open || editor_.palette || editor_.op == EditOp::Erase) return;
    editor_.draft[key] = value;
    refreshPreview();
}

void AppModel::setCommand(const std::string& text) {
    if (!editor_.open || !editor_.palette) return;
    editor_.command = text;
    refreshPreview();
}

void AppModel::closeEditor() {
    editor_ = Editor{};
}

void AppModel::refreshPreview() {
    Editor& ed = editor_;
    ed.event.reset();
    ed.result.reset();
    ed.error.clear();
    ed.canApply = false;
    ed.adviceRequested = false;
    ed.advice.reset();
    ed.generation = ++previewGeneration_;
    ed.playerCommand.clear();
    const auto& events = session_.events();
    const TableState& table = session_.table();

    // Player commands: "rename A to B", "merge A into B", "reset A".
    if (ed.palette) {
        const std::string text = ed.command;
        const auto space = text.find_first_not_of(' ');
        const std::string trimmed = space == std::string::npos ? "" : text.substr(space);
        const auto wordEnd = trimmed.find(' ');
        std::string word = trimmed.substr(0, wordEnd);
        for (char& ch : word) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (word == "review") {
            ed.playerCommand = word;
            ed.canApply = true;
            return;
        }
        if (word == "end") {
            ed.playerCommand = word;
            std::string digits;
            for (const char ch : trimmed.substr(wordEnd == std::string::npos ? trimmed.size() : wordEnd)) {
                if (std::isdigit(static_cast<unsigned char>(ch))) digits.push_back(ch);
                else if (ch != ' ' && ch != '$' && ch != ',') digits = "x";
            }
            if (digits.empty() || digits.find('x') != std::string::npos || digits.size() > 12) {
                ed.error = "Type the cash-out amount, for example: end " + std::to_string(sessionMoney().buyIns + sessionMoney().profit) + ".";
            } else if (!canEndSession()) {
                ed.error = "Finish the current hand first (or undo it back to the blinds).";
            } else {
                ed.cashOut = std::stoll(digits);
                ed.canApply = true;
            }
            return;
        }
        if (word == "rename" || word == "merge" || word == "reset") {
            ed.playerCommand = word;
            // A space at the end lets "merge A into" (nothing after the separator yet) be read.
            const std::string rest = (wordEnd == std::string::npos ? "" : trimmed.substr(wordEnd + 1)) + " ";
            const auto strip = [](std::string s) {
                const auto b = s.find_first_not_of(' ');
                const auto e = s.find_last_not_of(' ');
                return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
            };
            const std::string sep = word == "rename" ? " to " : " into ";
            const auto at = word == "reset" ? std::string::npos : rest.find(sep);
            ed.playerFrom = strip(at == std::string::npos ? rest : rest.substr(0, at));
            ed.playerTo = at == std::string::npos ? "" : strip(rest.substr(at + sep.size()));
            const auto from = findPlayerName(ed.playerFrom);
            if (ed.playerFrom.empty()) {
                ed.error = word == "reset" ? "Type the player's name: reset <name>."
                                           : "Type: " + word + " <name>" + sep + "<name>.";
            } else if (!from) {
                ed.error = "No player named \u201c" + ed.playerFrom + "\u201d.";
            } else if (word != "reset" && ed.playerTo.empty()) {
                ed.error = word == "rename" ? "Type the new name after \u201cto\u201d." : "Type the player to merge into after \u201cinto\u201d.";
            } else {
                ed.playerFrom = *from;
                const auto to = word == "reset" ? std::nullopt : findPlayerName(ed.playerTo);
                const bool same = to && identityKey(*to, session_.sessionId()) == identityKey(*from, session_.sessionId());
                if (word == "rename" && to && !same) {
                    ed.error = "\u201c" + *to + "\u201d already exists: use merge " + *from + " into " + *to + ".";
                } else if (word == "merge" && !to) {
                    ed.error = "No player named \u201c" + ed.playerTo + "\u201d.";
                } else if (word == "merge" && same) {
                    ed.error = "That is the same player.";
                } else {
                    if (to) ed.playerTo = *to;
                    ed.canApply = true;
                }
            }
            return;
        }
    }

    if (ed.op != EditOp::Erase) {
        ParsedEvent parsed = ed.palette ? parseCommand(ed.command) : eventFromDraft(ed.draft);
        if (ed.palette && parsed.event) ed.draft = draftFor(*parsed.event);
        if (!parsed.event) {
            ed.error = parsed.error;
            return;
        }
        ed.event = parsed.event;
    }
    try {
        switch (ed.op) {
            case EditOp::Replace: ed.result = poker::replaceEvent(table, events, ed.index, *ed.event); break;
            case EditOp::Insert: ed.result = poker::insertEvent(table, events, ed.index, *ed.event); break;
            case EditOp::Erase: ed.result = poker::eraseEvent(table, events, ed.index); break;
            case EditOp::Append: ed.result = poker::appendEvent(table, events, *ed.event); break;
        }
    } catch (const std::exception& e) {
        ed.error = sentenceCase(e.what());
        return;
    }
    const auto& conflict = ed.result->result.conflict;
    const std::size_t edited = ed.op == EditOp::Append ? events.size() : ed.index;
    // Corrections to the button or blinds may break the posts already entered; the user then fixes
    // those, so they are allowed. Any other step that is illegal where it is put is refused.
    const bool correction = ed.event && (std::holds_alternative<SetButton>(*ed.event) || std::holds_alternative<SetBlinds>(*ed.event));
    if (conflict && !conflict->eventIndex) {
        ed.error = "The table setup would not be valid: " + conflict->reason + ".";
        return;
    }
    if (conflict && ed.op != EditOp::Erase && *conflict->eventIndex == edited && !correction) {
        ed.error = "Not legal here: " + conflictReason(*conflict, ed.result->result.events) + ".";
        return;
    }
    ed.canApply = true;
    const ReplayResult& after = ed.result->result;
    if (isHeroTurn(after)) {
        ed.adviceRequested = true;
        previewRunner_->submit({ed.generation, table, after.events, adviceSeed(session_.handId(), after.events.size()), tableStats()});
    }
}

std::optional<std::string> AppModel::applyEdit() {
    if (!editor_.open) return "Nothing to apply.";
    if (!editor_.playerCommand.empty()) {
        refreshPreview();
        if (!editor_.canApply) return editor_.error;
        const std::string command = editor_.playerCommand;
        const std::string from = editor_.playerFrom;
        const std::string to = editor_.playerTo;
        const Chips cashOut = editor_.cashOut;
        closeEditor();
        if (command == "review") {
            openReview();
            return std::nullopt;
        }
        if (command == "end") {
            const Money money = sessionMoney();
            storage::Database& db = session_.database();
            const auto record = db.session(session_.sessionId());
            const std::int64_t duration = record ? std::max<std::int64_t>(0, clock_() - record->startedAt) : 0;
            db.saveSessionResult({session_.sessionId(), money.buyIns, cashOut, money.hands, duration});
            change([&] {
                session_.closeSession();
                return 0;
            });
            return std::nullopt;
        }
        change([&] {
            if (command == "reset") {
                std::string archive;
                for (int k = 1;; ++k) {
                    archive = from + " (before reset " + std::to_string(k) + ")";
                    if (!findPlayerName(archive)) break;
                }
                session_.resetPlayer(from, archive);
            } else {
                session_.renamePlayer(from, to);  // a merge gives `from` the existing player's name
            }
            clock_ = [] { return static_cast<std::int64_t>(std::time(nullptr)); };
    book_.rebuild(session_.database());
    refreshNotes();
            return 0;
        });
        return std::nullopt;
    }
    if (!editor_.canApply || !editor_.result) return editor_.error.empty() ? "Nothing to apply." : editor_.error;
    // Recompute against the current events (they cannot change while the dialog is open, but a
    // stale preview must never be stored).
    refreshPreview();
    if (!editor_.canApply) return editor_.error;
    const EditResult result = *editor_.result;
    const EditOp op = editor_.op;
    const std::size_t index = editor_.index;
    closeEditor();
    change([&] {
        session_.commit(result);
        return 0;
    });
    if (!session_.replay().conflict) {
        selectStep(op == EditOp::Erase || op == EditOp::Append ? -1 : static_cast<int>(index));
    }
    return std::nullopt;
}

std::string AppModel::seatKey(int seat) const {
    return book_.seatKey(session_.database(), session_.sessionId(), session_.table(), session_.seatPlayers(), seat);
}

std::optional<std::string> AppModel::findPlayerName(const std::string& name) const {
    if (name.empty()) return std::nullopt;
    const std::string key = identityKey(name, session_.sessionId());
    if (const PlayerTotals* t = book_.totals(key)) return t->name;
    if (session_.hasHand()) {
        const TableState& t = session_.table();
        for (int seat = 0; seat < t.config.seatCount; ++seat) {
            const Seat& s = t.seats[static_cast<std::size_t>(seat)];
            if (s.status != SeatStatus::Empty && identityKey(s.name, session_.sessionId()) == key) return s.name;
        }
    }
    for (const storage::PlayerRecord& p : session_.database().allPlayers()) {
        if (identityKey(p.nickname, p.sessionId) == key) return p.nickname;
    }
    return std::nullopt;
}

std::optional<PlayerStats> AppModel::statsForSeat(int seat) const {
    if (!session_.hasHand() || !data_->priors) return std::nullopt;
    const std::string key = seatKey(seat);
    const PlayerTotals* t = book_.totals(key);
    if (!t) return std::nullopt;
    return makePlayerStats(t->name, t->hands, t->counts, *data_->priors, session_.table().config.stakes.bigBlind, noteCounts(key));
}

OpponentStats AppModel::statsForHand(const storage::LoadedHand& hand) const {
    OpponentStats out;
    if (!data_->priors) return out;
    out.limits = data_->priors->limits();
    const TableConfig& config = hand.table.config;
    for (int seat = 0; seat < config.seatCount; ++seat) {
        if (seat == config.heroSeat || hand.table.seats[static_cast<std::size_t>(seat)].status == SeatStatus::Empty) continue;
        const std::string key = book_.seatKey(session_.database(), hand.sessionId, hand.table, hand.players, seat);
        if (const PlayerTotals* t = book_.totals(key)) {
            out.seats[static_cast<std::size_t>(seat)] =
                makePlayerStats(t->name, t->hands, t->counts, *data_->priors, config.stakes.bigBlind, noteCounts(key));
        }
    }
    return out;
}

StudyReview AppModel::review() const {
    return StudyReview(session_.database(), data_, data_->review.value_or(ReviewSettings{}),
                       [this](const storage::LoadedHand& h) { return statsForHand(h); });
}

OpponentStats AppModel::tableStats() const {
    OpponentStats out;
    if (!session_.hasHand() || !data_->priors) return out;
    out.limits = data_->priors->limits();
    const TableConfig& config = session_.table().config;
    for (int seat = 0; seat < config.seatCount; ++seat) {
        if (seat == config.heroSeat || session_.table().seats[static_cast<std::size_t>(seat)].status == SeatStatus::Empty) continue;
        out.seats[static_cast<std::size_t>(seat)] = statsForSeat(seat);
    }
    return out;
}

bool AppModel::waitForPreviewAdvice(std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (true) {
        deliverResults();
        if (!editor_.open || !editor_.adviceRequested || editor_.advice) return true;
        std::unique_lock lock(inboxMutex_);
        if (!inboxReady_.wait_until(lock, deadline, [&] { return !previewInbox_.empty(); })) return false;
    }
}

}  // namespace poker::app
