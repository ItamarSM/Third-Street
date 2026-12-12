#pragma once

// Study review logic (M10a): saved hands, and for each of hero's decisions the app's advice
// beside what hero did. Qt-free; the screen comes in M10b.
//
// Where the advice comes from, per decision:
//   Logged      the advice that was on screen when hero acted (the advice log, schema v3)
//   Outdated    logged, but an earlier step of the hand was edited afterwards
//   Recomputed  no log row (a hand saved before v3, or hero acted before advice was ready):
//               computed now with the same seed, today's data and today's opponent stats.
//               Labelled "Recomputed now, not what was shown".
//
// Verdict: your action matches when it is in the same group as the advice (fold; check or
// call; bet, raise or all-in that raises), or when that group is in the advice's mix at least
// ReviewSettings::mixMatchMin of the time. A matching bet or raise is flagged when its size
// differs from the advised size by more than ReviewSettings::sizeTolerance of it.

#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/logic/advice_runner.h"
#include "app/logic/review_settings.h"
#include "core/advice/advice.h"
#include "core/storage/database.h"

namespace poker::app {

enum class ActionGroup : std::uint8_t { Fold, CheckCall, BetRaise };
enum class AdviceOrigin : std::uint8_t { Logged, Outdated, Recomputed };
enum class Verdict : std::uint8_t { Matched, Differed, NoAdvice };

ActionGroup groupOf(AdviceAction action) noexcept;
// The group of an advised action in a spot whose current bet is `currentBet`: an all-in that does
// not go above the current bet only calls (for example the advice facing an all-in).
ActionGroup groupOf(AdviceAction action, Chips amount, Chips currentBet) noexcept;

struct Judgement {
    Verdict verdict = Verdict::NoAdvice;
    bool sizeDiffers = false;
    std::string text;  // "Matched the advice", "Differed: the advice was fold; you called $4.", ...
};

// `yours` and `amount` describe hero's action (amount: the raise-to total for BetRaise, the
// chips called for CheckCall, 0 otherwise); `yourText` is how it reads ("called $4");
// `currentBet` is the spot's current bet, so an advised all-in that only calls counts as a call.
Judgement judge(const Advice& advice, ActionGroup yours, Chips amount, const std::string& yourText,
                const ReviewSettings& settings, Chips currentBet);

// The indexes of hero's decisions: voluntary actions by hero while hero was to act, up to the
// first illegal event.
std::vector<std::size_t> heroDecisions(const TableState& table, std::span<const Event> events);

struct DecisionReview {
    std::size_t eventIndex = 0;
    Street street = Street::Preflop;
    std::vector<Card> board;
    Chips pot = 0;     // before hero's action
    Chips toCall = 0;  // what hero had to call
    std::optional<Advice> advice;
    AdviceOrigin origin = AdviceOrigin::Recomputed;
    std::string originText;  // "", "Outdated: an earlier step was edited after this advice", "Recomputed now, not what was shown"
    std::string error;       // set when recomputing failed
    Event action;
    ActionGroup yours = ActionGroup::Fold;
    Chips yourAmount = 0;
    std::string yourText;  // "called $4"
    Judgement judgement;
};

struct HandReview {
    storage::Id handId = 0;
    storage::Id sessionId = 0;
    int handNumber = 0;
    std::optional<std::array<Card, 2>> heroCards;
    std::optional<Chips> heroNet;
    bool complete = false;
    std::vector<DecisionReview> decisions;
    int differed = 0;
    int recomputed = 0;
};

struct HandListing {
    storage::Id handId = 0;
    storage::Id sessionId = 0;
    int handNumber = 0;
    std::int64_t sessionStartedAt = 0;
    std::optional<std::array<Card, 2>> heroCards;
    std::optional<Chips> heroNet;
    bool complete = false;
    int decisions = 0;
    int logged = 0;  // decisions with a log row (outdated ones included)
    // Known when every decision has a log row; otherwise the hand must be opened (recomputed).
    std::optional<int> differed;
};

enum class ReviewFilter : std::uint8_t { All, Differed };

// Opponent stats to recompute a hand's advice with (today's stats for its players).
using StatsForHand = std::function<OpponentStats(const storage::LoadedHand&)>;

class StudyReview {
public:
    StudyReview(const storage::Database& db, std::shared_ptr<const AdviceData> data, ReviewSettings settings,
                StatsForHand stats);

    // Newest first (by session start, then hand number); one session or all. With
    // ReviewFilter::Differed, only hands known to have a decision that differed.
    std::vector<HandListing> hands(std::optional<storage::Id> session = std::nullopt,
                                   ReviewFilter filter = ReviewFilter::All) const;

    // A hand's decisions. Decisions without a log row are recomputed; with `recomputeOutdated`,
    // outdated rows are recomputed too.
    HandReview hand(storage::Id handId, bool recomputeOutdated = false) const;

private:
    const storage::Database& db_;
    std::shared_ptr<const AdviceData> data_;
    ReviewSettings settings_;
    StatsForHand stats_;
};

}  // namespace poker::app
