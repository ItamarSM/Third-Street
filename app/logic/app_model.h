#pragma once

// Everything the main screen shows and does, without Qt: the hand session, keyboard input and
// background advice, plus view() which turns them into plain text and flags. The Qt layer
// (app/hand_controller.*) converts view() to QML values and forwards key presses and clicks.

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "app/logic/advice_runner.h"
#include "app/logic/review.h"
#include "app/logic/event_text.h"
#include "app/logic/hand_session.h"
#include "app/logic/input.h"
#include "app/logic/player_book.h"

namespace poker::app {

struct CardView {
    std::string text;  // "A♥"
    bool red = false;
    bool pending = false;  // being entered, not yet in the hand
};

struct SeatView {
    int seat = 0;
    int slot = 0;  // place around the table: 0 is hero at the bottom, then clockwise
    bool occupied = false;
    std::string name;
    std::string position;  // "BTN", "UTG", ... or empty before the hand starts
    std::string stack;     // "$212"
    std::string action;    // "Raised to $6", "Folded", ...
    bool hero = false;
    bool folded = false;
    bool allIn = false;
    bool toAct = false;
    bool button = false;
    bool selected = false;
    bool sittingOut = false;
    // "May owe a blind" (the missed-blind hint, M9), "Sits out next hand", "Back next hand".
    std::string hint;
    std::vector<CardView> cards;  // hero's cards or cards shown
};

struct TimelineItem {
    std::string text;
    bool adjusted = false;      // the engine changed this event to fit (see ReplayOptions)
    std::string originalText;   // what was entered, when adjusted
    bool conflict = false;      // the first illegal event
    bool notApplied = false;    // after a conflict: not applied
    bool selected = false;      // the step selected for editing
};

struct AdviceView {
    enum class State : std::uint8_t { Empty, Computing, Ready, Error };
    State state = State::Empty;
    bool stale = false;    // showing the previous advice while new advice computes
    std::string message;   // Empty and Error: why there is no advice
    std::string headline;  // "Raise to $24"
    std::string mix;
    std::string confidence;  // "Confidence: high"
    std::vector<std::string> confidenceNotes;
    std::string reason;
    std::string tendency;
    std::string placeholderNote;  // set when placeholder data or an approximate table fed the advice
    std::string recommended;  // "fold", "checkcall" or "raise": the action-entry button to highlight
    bool hasEquity = false;
    double equity = 0.0;
    std::string equityText;  // "41%"
    std::string equityDetail;  // "exact" or "Monte Carlo, ±0.3%"
    bool hasRequired = false;
    double required = 0.0;
    std::string requiredText;
    std::string requiredLabel;  // "Equity needed to just call $6"
};

struct ChipView {
    std::string text;  // "4× $24"
    bool selected = false;
};

struct ActionView {
    bool active = false;  // a betting action is expected
    std::string header;   // "Action for: You (BTN)"
    std::string actor;    // "You": the seat to act, for the timeline
    std::string prompt;   // what to enter now
    bool canFold = false;
    bool canCheckCall = false;
    bool canRaise = false;
    std::string checkCallText;  // "Call $6" or "Check"
    std::string raiseText;      // "Raise", "Bet" or "All-in"
    bool raising = false;
    std::vector<ChipView> chips;
    std::string amountLabel;  // "Raise to" or "Bet"
    std::string amountText;
    std::string hint;  // "Only legal actions are offered. Min raise is $10."
};

struct PickerView {
    bool active = false;  // cards are expected
    std::string inUse;    // "In use: A♥ K♦"
    int pendingRank = -1;  // Rank index (0 = Two .. 12 = Ace), -1 for none
    std::array<bool, 4> suitEnabled{};  // clubs, diamonds, hearts, spades
    std::vector<CardView> pending;
};

enum class EditOp : std::uint8_t { Replace, Insert, Erase, Append };

struct FieldView {
    std::string key;
    std::string label;
    std::string value;
};

// The edit dialog, the table tools and the command palette: what the change is and what it does
// to the hand, shown before it is applied.
struct EditorView {
    bool open = false;
    bool palette = false;  // the Ctrl+K command palette (typed command) instead of the form
    std::string op;        // "replace", "insert", "erase" or "append"
    std::string title;     // "Edit step 4", "Rebuy", ...
    std::string kind;      // event kind id (event_text.h)
    std::vector<FieldView> fields;
    std::string command;   // palette text
    std::string error;     // the fields do not make a legal change, and why
    std::string oldText;   // the step as it is
    std::string newText;   // the step after the change
    std::string potText;   // "Pot $15 → $43"
    std::string adviceBefore;
    std::string adviceAfter;
    bool adviceComputing = false;
    std::string statsText;
    std::string note;      // for example "Takes effect at the next hand."
    std::vector<std::string> fixes;  // events the engine will change to fit
    std::string conflictText;        // the first later event that becomes illegal
    bool canApply = false;
    std::string applyText;  // "Apply", "Insert", "Delete", "Add"
};

struct NoteView {
    std::int64_t id = 0;
    std::string title;  // "Auto · hand 11" or "Note · hand 7"
    std::string text;
    bool automatic = false;
};

// The selected player's stats (notes and stats panel).
struct StatsView {
    std::string handsText;  // "8 hands seen"
    std::vector<std::string> chips;  // "VPIP 38% (3/8)"
    std::string usedText;   // what the advice uses, shrunk toward the priors
    std::string emptyText;  // when nothing is known yet
    std::string playerName; // for rename, merge and reset
    std::vector<NoteView> notes;  // newest first; dismissed notes are not listed
    std::string notesText;        // when there are none, or the note stats used
    bool canAddNote = false;
};

// Session profit (top bar).
struct ProfitView {
    bool known = false;
    std::string text;   // "+$84 · +42 bb"
    std::string sub;    // "Session profit · 2h 10m · 14 hands"
    bool negative = false;
    Chips trackedStack = 0;  // buy-ins plus profit
};

// The Study review screen (M10b). Read-only: it never changes the live hand.
struct ReviewRowView {
    std::int64_t handId = 0;
    std::string title;      // "Hand 3 · 12 Dec 16:40"
    std::string cards;      // "A♥ K♦", or "Cards not entered"
    std::string result;     // "+$12", "-$20", "Unfinished"
    std::string decisions;  // "2 decisions · 1 differed", "3 decisions · open to recompute"
    bool differed = false;
    bool negative = false;
    bool selected = false;
    bool open = false;      // the hand shown on the right
};

struct ReviewDecisionView {
    std::string title;      // "Decision 2 · Flop · pot $14 · $6 to call"
    std::string advice;     // "Raise to $15"
    std::string mix;        // "Mix: raise to $15 70%, call $4 30%"
    std::string equity;     // "Equity 41% · needed 25%"
    std::string reason;
    std::string label;      // source label, or "Recomputed now, not what was shown", or the outdated note
    std::string yours;      // "You called $4"
    std::string verdict;    // "Matched the advice (call $4)."
    bool differed = false;
    bool sizeDiffers = false;
    bool recomputed = false;
    bool outdated = false;
    bool selected = false;
};

struct ReviewView {
    bool open = false;
    std::vector<ReviewRowView> rows;
    int selectedRow = -1;
    bool differedOnly = false;
    std::string listTitle;  // "Saved hands · 24", "Hands that differed · 3"
    std::string emptyText;  // when there are no rows
    bool handOpen = false;
    std::string handTitle;  // "Hand 3 · 12 Dec 16:40"
    std::string handSub;    // "A♥ K♦ · +$12 · 2 decisions, 1 differed"
    std::string stepText;   // "Decision 2 of 3"
    int decision = -1;
    std::vector<ReviewDecisionView> decisions;
    // The table as hero faced the selected decision.
    std::string potText;
    std::vector<CardView> board;
    std::vector<SeatView> seats;
    std::string help;       // the keys
};

struct ScreenView {
    bool hasHand = false;
    Expect expect = Expect::NoHand;
    std::string tableText;  // "$1 / $2 · 6 players · Hand 14"
    std::string streetText;
    std::string potText;
    std::vector<CardView> board;  // dealt cards, then pending ones
    std::vector<SeatView> seats;  // occupied and empty seats, seat order
    std::string timelineTitle;
    std::vector<TimelineItem> timeline;
    AdviceView advice;
    ActionView action;
    PickerView picker;
    std::string message;  // the last refused input, or empty
    int selectedSeat = -1;
    std::string notesTitle;  // "Mika · UTG · notes and stats"
    int selectedStep = -1;
    EditorView editor;
    StatsView stats;
    ProfitView profit;
    ReviewView review;
};

class AppModel {
public:
    // `resultReady` runs on the worker thread when advice is ready; the caller then calls
    // deliverResults() on its own thread.
    AppModel(storage::Database database, std::shared_ptr<const AdviceData> data, std::function<void()> resultReady);
    ~AppModel();

    std::optional<UnfinishedHand> findUnfinishedHand() const { return session_.findUnfinishedHand(); }
    void resume(storage::Id handId);
    std::optional<std::string> startTable(const TableState& table, std::int64_t now);

    // Input. Each returns whether it was used; advice is requested after any change.
    bool press(const KeyPress& key);
    bool pickRank(Rank rank);
    bool pickSuit(Suit suit);
    bool fold();
    bool checkOrCall();
    bool raise();
    void selectChip(int index);
    void setAmountText(const std::string& text);
    bool confirm();
    bool escape();
    bool undo();
    void selectSeat(int seat);
    // Changes an earlier event at once, without the dialog; the hand replays and advice
    // recomputes.
    void replaceEvent(std::size_t index, const Event& event);

    // Timeline steps: -1 clears the selection.
    void selectStep(int index);
    int selectedStep() const { return selectedStep_; }

    // The edit dialog. Replace, Insert (before) and Erase act on `index`, or on the selected step
    // (else the newest); Append adds a step at the end (table tools). `kind` presets the kind.
    void openEditor(EditOp op, std::optional<std::size_t> index = std::nullopt, const std::string& kind = {});
    // `prefill` starts the palette with that text (for example "rename Mika to ").
    void openPalette(const std::string& prefill = {});
    // The stats of the player in `seat` (finished hands, shrunk toward the priors), if known.
    std::optional<PlayerStats> statsForSeat(int seat) const;
    const PlayerBook& book() const { return book_; }

    // Notes (M8b). A manual note is for the selected player: shown, never used in the math.
    std::optional<std::string> addNote(const std::string& text);
    // Deletes a manual note; an automatic one is dismissed, so it does not come back.
    void deleteNote(std::int64_t noteId);
    // Weighted note data points for a player (automatic notes, not dismissed, fading).
    NoteCounts noteCounts(const std::string& key) const;

    // Session money: buy-ins (starting stack, rebuys, add-ons) and profit (finished hands).
    struct Money {
        Chips buyIns = 0;
        Chips profit = 0;
        int hands = 0;  // finished hands hero was dealt into
    };
    Money sessionMoney() const;
    // The clock (Unix seconds) for session time; tests set their own.
    void setClock(std::function<std::int64_t()> clock) { clock_ = std::move(clock); }
    void setDraftField(const std::string& key, const std::string& value);  // "kind" changes the kind
    void setCommand(const std::string& text);                               // palette
    // Applies the previewed change; returns why it cannot be applied, or nullopt.
    std::optional<std::string> applyEdit();
    void closeEditor();
    bool editorOpen() const { return editor_.open; }
    // Tests: waits until the preview's advice is computed (or none is needed).
    bool waitForPreviewAdvice(std::chrono::milliseconds timeout);

    // Takes finished advice from the worker; true when what the screen shows changed.
    bool deliverResults();
    // Tests: waits until advice for the current generation is shown (or no advice is pending).
    bool waitForAdvice(std::chrono::milliseconds timeout);
    // Goes up on every change to the hand; advice results for older generations are dropped.
    std::uint64_t generation() const { return generation_; }
    bool adviceRequested() const { return requested_ == generation_; }
    const std::optional<AdviceResult>& shownAdvice() const { return shown_; }

    // Study review (M10a): today's opponent stats for a saved hand's players, and a review over
    // this database using them.
    OpponentStats statsForHand(const storage::LoadedHand& hand) const;
    StudyReview review() const;

    // The Study review screen (M10b). While it is open, keys go to it: Up/Down choose a hand,
    // Enter opens it, Left/Right (Home/End) move between its decisions, F shows only hands that
    // differed, R recomputes outdated advice, Esc returns to the live table.
    void openReview();
    void closeReview();
    bool reviewOpen() const { return reviewOpen_; }
    void reviewSelectRow(int row);
    void reviewOpenHand(int row);
    void reviewStep(int delta);           // to the previous or next decision
    void reviewSelectDecision(int index);
    void reviewSetDifferedOnly(bool only);
    void reviewRecomputeOutdated();
    std::uint64_t adviceComputed() const { return runner_->computed(); }

    HandSession& session() { return session_; }
    const HandSession& session() const { return session_; }
    const InputController& input() const { return input_; }
    const AdviceData& data() const { return *data_; }

    ScreenView view() const;

private:
    template <class F>
    auto change(F&& f);
    void afterChange();
    // Keeps the advice log in step with the hand (M10a): records the advice hero acted on, and
    // after an edit deletes, moves or marks outdated the rows that no longer fit.
    void updateAdviceLog(const std::vector<Event>& before, bool heroToAct, const std::optional<Advice>& advice);
    void refreshPreview();

    struct Editor {
        bool open = false;
        bool palette = false;
        EditOp op = EditOp::Append;
        std::size_t index = 0;
        Draft draft;
        std::string command;
        std::optional<Event> event;
        std::optional<EditResult> result;
        std::string error;
        bool canApply = false;
        std::uint64_t generation = 0;
        bool adviceRequested = false;
        std::optional<AdviceResult> advice;
        // A player command typed in the palette (rename, merge, reset) instead of a step.
        std::string playerCommand;
        std::string playerFrom;
        std::string playerTo;
        Chips cashOut = 0;  // "end <amount>"
    };
    struct NoteEntry {
        storage::Id id = 0;
        std::string key;  // player identity
        storage::NoteSource source = storage::NoteSource::User;
        std::string label;
        std::string text;
        std::optional<storage::Id> handId;
        std::optional<int> handNumber;
    };
    void refreshNotes();
    void regenerateNotes();
    void requestAdvice();
    bool canEndSession() const;
    OpponentStats tableStats() const;
    std::string seatKey(int seat) const;
    std::optional<std::string> findPlayerName(const std::string& name) const;

    HandSession session_;
    InputController input_;
    std::shared_ptr<const AdviceData> data_;
    std::function<void()> resultReady_;
    std::uint64_t seenRevision_ = 0;
    std::uint64_t generation_ = 0;
    std::uint64_t requested_ = 0;  // generation of the last job submitted (0: none)
    std::optional<AdviceResult> shown_;
    // Study review state.
    bool pressReview(const KeyPress& key);
    void fillReview(ReviewView& v) const;
    void loadReviewRows();
    bool reviewOpen_ = false;
    bool reviewDifferedOnly_ = false;
    std::vector<HandListing> reviewRows_;
    int reviewRow_ = -1;
    std::optional<HandReview> reviewHand_;
    std::optional<storage::LoadedHand> reviewLoaded_;  // the open hand, for its table
    int reviewDecision_ = -1;
    int selectedSeat_ = -1;
    int selectedStep_ = -1;
    Editor editor_;
    PlayerBook book_;
    std::vector<NoteEntry> notes_;  // not dismissed, oldest first
    std::function<std::int64_t()> clock_;
    mutable std::map<storage::Id, std::pair<Chips, Chips>> handMoney_;  // finished hand: hero net, hero rebuys
    mutable std::map<storage::Id, Chips> startingStack_;                // session: hero's first stack
    std::uint64_t previewGeneration_ = 0;

    std::mutex inboxMutex_;
    std::condition_variable inboxReady_;
    std::vector<AdviceResult> inbox_;
    std::vector<AdviceResult> previewInbox_;
    std::unique_ptr<AdviceRunner> runner_;  // last: stopped first, before the inboxes go away
    std::unique_ptr<AdviceRunner> previewRunner_;  // advice after a previewed edit
};

}  // namespace poker::app
