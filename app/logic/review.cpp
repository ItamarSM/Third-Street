#include "app/logic/review.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

#include "app/logic/format.h"
#include "core/state/replay.h"
#include "core/state/rules.h"

namespace poker::app {

namespace {

bool voluntaryBy(const Event& e, int seat) {
    const bool voluntary = std::holds_alternative<Fold>(e) || std::holds_alternative<Check>(e) ||
                           std::holds_alternative<Call>(e) || std::holds_alternative<Bet>(e) ||
                           std::holds_alternative<Raise>(e) || std::holds_alternative<AllIn>(e);
    return voluntary && seatOf(e) == seat;
}

std::string lowerFirst(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[0])));
    return s;
}

const char* groupName(ActionGroup g) {
    switch (g) {
        case ActionGroup::Fold: return "fold";
        case ActionGroup::CheckCall: return "check or call";
        case ActionGroup::BetRaise: return "bet or raise";
    }
    return "?";
}

// Hero's action as a group, an amount and words, from the state before it.
void describeYours(const HandState& before, const Event& e, DecisionReview& d) {
    d.yourText = lowerFirst(seatActionLabel(before, e));
    if (std::holds_alternative<Fold>(e)) {
        d.yours = ActionGroup::Fold;
    } else if (std::holds_alternative<Check>(e)) {
        d.yours = ActionGroup::CheckCall;
    } else if (const auto* c = std::get_if<Call>(&e)) {
        d.yours = ActionGroup::CheckCall;
        d.yourAmount = std::min(before.amountToCall(c->seat), before.seat(c->seat).stack);
    } else if (const auto* b = std::get_if<Bet>(&e)) {
        d.yours = ActionGroup::BetRaise;
        d.yourAmount = b->to;
    } else if (const auto* r = std::get_if<Raise>(&e)) {
        d.yours = ActionGroup::BetRaise;
        d.yourAmount = r->to;
    } else if (const auto* a = std::get_if<AllIn>(&e)) {
        const SeatState& me = before.seat(a->seat);
        const Chips to = me.streetCommitted + me.stack;
        if (to > before.currentBet) {
            d.yours = ActionGroup::BetRaise;
            d.yourAmount = to;
        } else {
            d.yours = ActionGroup::CheckCall;
            d.yourAmount = me.stack;
        }
    }
}

}  // namespace

ActionGroup groupOf(AdviceAction action) noexcept {
    switch (action) {
        case AdviceAction::Fold: return ActionGroup::Fold;
        case AdviceAction::Check:
        case AdviceAction::Call: return ActionGroup::CheckCall;
        default: return ActionGroup::BetRaise;
    }
}

ActionGroup groupOf(AdviceAction action, Chips amount, Chips currentBet) noexcept {
    if (action == AdviceAction::AllIn && amount <= currentBet) return ActionGroup::CheckCall;
    return groupOf(action);
}

Judgement judge(const Advice& advice, ActionGroup yours, Chips amount, const std::string& yourText,
                const ReviewSettings& settings, Chips currentBet) {
    Judgement j;
    const ActionGroup advised = groupOf(advice.action, advice.amount, currentBet);
    const std::string advisedText = lowerFirst(adviceHeadline(advice));
    // The advised size for a matching bet or raise: the advice's own, or its mix's.
    std::optional<Chips> advisedSize;
    double mixShare = 0.0;
    if (advised == yours) {
        j.verdict = Verdict::Matched;
        if (yours == ActionGroup::BetRaise) advisedSize = advice.amount;
    } else {
        for (const MixOption& m : advice.mix) {
            if (groupOf(m.action, m.amount, currentBet) != yours) continue;
            mixShare += m.frequency;
            if (yours == ActionGroup::BetRaise && !advisedSize) advisedSize = m.amount;
        }
        if (mixShare >= settings.mixMatchMin - 1e-12) j.verdict = Verdict::Matched;
    }
    if (j.verdict != Verdict::Matched) {
        j.verdict = Verdict::Differed;
        j.text = "Differed: the advice was " + advisedText + "; you " + yourText + ".";
        return j;
    }
    j.text = advised == yours ? "Matched the advice (" + advisedText + ")"
                              : "Matched: " + std::string(groupName(yours)) + " is in the advice's mix (" + percent(mixShare) + ")";
    if (advisedSize && *advisedSize > 0 &&
        std::abs(static_cast<double>(amount - *advisedSize)) > settings.sizeTolerance * static_cast<double>(*advisedSize)) {
        j.sizeDiffers = true;
        j.text += "; your size differs: " + formatChips(amount) + " against " + formatChips(*advisedSize);
    }
    j.text += ".";
    return j;
}

std::vector<std::size_t> heroDecisions(const TableState& table, std::span<const Event> events) {
    std::vector<std::size_t> out;
    const ReplayResult full = replay(table, events);
    HandState s = startHand(table, full.state.overrides);
    const int hero = table.config.heroSeat;
    for (std::size_t i = 0; i < full.applied; ++i) {
        if (s.toAct && *s.toAct == hero && voluntaryBy(full.events[i], hero)) out.push_back(i);
        if (applyEvent(s, full.events[i])) break;
    }
    return out;
}

StudyReview::StudyReview(const storage::Database& db, std::shared_ptr<const AdviceData> data, ReviewSettings settings,
                         StatsForHand stats)
    : db_(db), data_(std::move(data)), settings_(settings), stats_(std::move(stats)) {}

std::vector<HandListing> StudyReview::hands(std::optional<storage::Id> session, ReviewFilter filter) const {
    std::vector<HandListing> out;
    for (const storage::SessionRecord& rec : db_.sessions()) {
        if (session && rec.id != *session) continue;
        for (const storage::HandSummary& h : db_.hands(rec.id)) {
            HandListing l;
            l.handId = h.id;
            l.sessionId = rec.id;
            l.handNumber = h.handNumber;
            l.sessionStartedAt = rec.startedAt;
            l.heroCards = h.heroCards;
            l.heroNet = h.heroNet;
            l.complete = h.complete;
            const storage::LoadedHand loaded = db_.loadHand(h.id);
            const auto decisions = heroDecisions(loaded.table, loaded.events);
            l.decisions = static_cast<int>(decisions.size());
            std::map<int, const storage::AdviceLogRecord*> rows;
            const auto log = db_.adviceLog(h.id);
            for (const auto& r : log) rows[r.eventIndex] = &r;
            int differed = 0;
            const ReplayResult full = replay(loaded.table, loaded.events);
            HandState s = startHand(loaded.table, full.state.overrides);
            std::size_t next = 0;
            for (std::size_t i = 0; i < full.applied && next < decisions.size(); ++i) {
                if (i == decisions[next]) {
                    ++next;
                    if (const auto it = rows.find(static_cast<int>(i)); it != rows.end()) {
                        ++l.logged;
                        DecisionReview d;
                        describeYours(s, full.events[i], d);
                        if (judge(it->second->advice, d.yours, d.yourAmount, d.yourText, settings_, s.currentBet).verdict == Verdict::Differed) {
                            ++differed;
                        }
                    }
                }
                if (applyEvent(s, full.events[i])) break;
            }
            if (l.logged == l.decisions) l.differed = differed;
            if (filter == ReviewFilter::Differed && (!l.differed || *l.differed == 0)) continue;
            out.push_back(l);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const HandListing& a, const HandListing& b) {
        if (a.sessionStartedAt != b.sessionStartedAt) return a.sessionStartedAt > b.sessionStartedAt;
        if (a.sessionId != b.sessionId) return a.sessionId > b.sessionId;
        return a.handNumber > b.handNumber;
    });
    return out;
}

HandReview StudyReview::hand(storage::Id handId, bool recomputeOutdated) const {
    const storage::LoadedHand loaded = db_.loadHand(handId);
    HandReview r;
    r.handId = handId;
    r.sessionId = loaded.sessionId;
    r.handNumber = loaded.handNumber;
    r.heroCards = loaded.replay.state.heroCards;
    r.complete = loaded.replay.state.complete;
    if (r.complete) {
        const int hero = loaded.table.config.heroSeat;
        r.heroNet = loaded.replay.state.seat(hero).stack - loaded.table.seats[static_cast<std::size_t>(hero)].stack;
    }
    const auto decisions = heroDecisions(loaded.table, loaded.events);
    std::map<int, storage::AdviceLogRecord> rows;
    for (auto& row : db_.adviceLog(handId)) rows[row.eventIndex] = row;
    std::optional<OpponentStats> stats;  // computed once, only if something is recomputed

    const ReplayResult full = replay(loaded.table, loaded.events);
    HandState s = startHand(loaded.table, full.state.overrides);
    std::size_t next = 0;
    for (std::size_t i = 0; i < full.applied && next < decisions.size(); ++i) {
        if (i == decisions[next]) {
            ++next;
            DecisionReview d;
            d.eventIndex = i;
            d.street = s.street;
            d.board = s.board;
            d.pot = s.pot();
            d.toCall = s.amountToCall(loaded.table.config.heroSeat);
            d.action = full.events[i];
            describeYours(s, full.events[i], d);
            const auto row = rows.find(static_cast<int>(i));
            if (row != rows.end() && !(row->second.outdated && recomputeOutdated)) {
                d.advice = row->second.advice;
                d.origin = row->second.outdated ? AdviceOrigin::Outdated : AdviceOrigin::Logged;
                if (row->second.outdated) d.originText = "Outdated: an earlier step was edited after this advice";
            } else {
                if (!stats) stats = stats_ ? stats_(loaded) : OpponentStats{};
                const std::vector<Event> prefix(loaded.events.begin(), loaded.events.begin() + static_cast<std::ptrdiff_t>(i));
                const AdviceResult result = computeAdvice(*data_, {0, loaded.table, prefix, adviceSeed(handId, i), *stats});
                d.advice = result.advice;
                d.error = result.error;
                d.origin = AdviceOrigin::Recomputed;
                d.originText = "Recomputed now, not what was shown";
                ++r.recomputed;
            }
            if (d.advice) {
                d.judgement = judge(*d.advice, d.yours, d.yourAmount, d.yourText, settings_, s.currentBet);
            } else {
                d.judgement.text = "No advice for this spot.";
            }
            if (d.judgement.verdict == Verdict::Differed) ++r.differed;
            r.decisions.push_back(std::move(d));
        }
        if (applyEvent(s, full.events[i])) break;
    }
    return r;
}

}  // namespace poker::app
