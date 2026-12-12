#include "app/logic/app_model.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <utility>

#include "app/logic/format.h"
#include "core/state/rules.h"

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
}

AppModel::~AppModel() { runner_.reset(); }

template <class F>
auto AppModel::change(F&& f) {
    auto result = f();
    afterChange();
    return result;
}

void AppModel::afterChange() {
    input_.sync();
    if (session_.revision() == seenRevision_) return;
    seenRevision_ = session_.revision();
    ++generation_;
    input_.setSuggestedRaise(std::nullopt);
    const HandState& s = session_.state();
    selectedSeat_ = s.toAct ? *s.toAct : s.config.heroSeat;
    const bool heroTurn = session_.hasHand() && !session_.replay().conflict && s.toAct &&
                          *s.toAct == s.config.heroSeat && s.heroCards.has_value();
    if (heroTurn) {
        requested_ = generation_;
        runner_->submit({generation_, session_.table(), session_.events(),
                         adviceSeed(session_.handId(), session_.events().size())});
    }
}

void AppModel::resume(storage::Id handId) {
    change([&] {
        session_.resume(handId);
        return 0;
    });
}

std::optional<std::string> AppModel::startTable(const TableState& table, std::int64_t now) {
    return change([&] { return session_.startTable(table, now, session_.mode()); });
}

bool AppModel::press(const KeyPress& key) { return change([&] { return input_.press(key); }); }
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
    {
        std::lock_guard lock(inboxMutex_);
        results.swap(inbox_);
    }
    bool changed = false;
    for (AdviceResult& r : results) {
        if (r.generation != generation_) continue;  // an older spot: the hand has moved on
        shown_ = std::move(r);
        changed = true;
    }
    if (changed && shown_->advice) {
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

ScreenView AppModel::view() const {
    ScreenView v;
    const Expectation e = input_.expectation();
    v.expect = e.kind;
    v.message = input_.message();
    v.hasHand = session_.hasHand();
    v.live = session_.mode() == storage::Mode::Live;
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

    // Timeline and each seat's latest action, by stepping through the events.
    struct SeatAction {
        std::string text;
        Street street;
    };
    std::array<SeatAction, kMaxSeats> lastAction{};
    std::map<std::size_t, const Adjustment*> adjusted;
    for (const Adjustment& a : r.adjustments) adjusted[a.eventIndex] = &a;
    HandState step = startHand(session_.table(), s.overrides);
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
            if (const auto seat = seatOf(event); seat && !seatText.empty()) lastAction[static_cast<std::size_t>(*seat)] = {seatText, street};
        } else {
            item.conflict = r.conflict && r.conflict->eventIndex == i;
            item.notApplied = true;
        }
        v.timeline.push_back(std::move(item));
    }
    v.timelineTitle = "Hand " + std::to_string(session_.handNumber()) + " timeline";

    // Seats.
    const int selected = selectedSeat_ >= 0 ? selectedSeat_ : hero;
    for (int i = 0; i < config.seatCount; ++i) {
        const SeatState& seat = s.seat(i);
        SeatView sv;
        sv.seat = i;
        sv.slot = (i - hero + config.seatCount) % config.seatCount;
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
        if (const auto known = s.knownCards(i)) sv.cards = cardViews(*known);
        v.seats.push_back(std::move(sv));
    }
    v.selectedSeat = selected;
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
    } else if (r.conflict) {
        adv.message = "Fix the highlighted step to get advice.";
    } else if (s.complete) {
        adv.message = "Hand complete.";
    } else if (!s.seat(hero).dealtIn) {
        adv.message = "You are not dealt in this hand.";
    } else if (s.seat(hero).folded) {
        adv.message = "You folded.";
    } else if (!s.heroCards) {
        adv.message = input_.heroCardsSkipped() ? "Enter your cards (press H) to get advice." : "Enter your cards to get advice.";
    } else {
        adv.message = "Advice appears when it is your turn.";
    }
    return v;
}

}  // namespace poker::app
