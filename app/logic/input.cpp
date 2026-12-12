#include "app/logic/input.h"

#include <algorithm>
#include <cctype>

#include "app/logic/format.h"

namespace poker::app {

namespace {

bool needsCards(Expect kind) { return kind == Expect::HeroCards || kind == Expect::Board || kind == Expect::ShowCards; }

}  // namespace

std::vector<SizeChip> sizeChips(const HandState& state) {
    const LegalActions legal = state.legalActions();
    if (!legal.seat) return {};
    if (!legal.bet && !legal.raise) {
        // Only an all-in that puts in more than the bet counts as a raise.
        if (legal.allIn && legal.maxTo > state.currentBet) return {{"All-in", legal.maxTo}};
        return {};
    }
    const Chips mine = state.seat(*legal.seat).streetCommitted;
    std::vector<SizeChip> raw{{"Min", legal.minTo}};
    if (legal.raise && state.currentBet > 0) {
        raw.push_back({"3×", 3 * state.currentBet});
        raw.push_back({"4×", 4 * state.currentBet});
    } else {
        raw.push_back({"½ pot", mine + state.pot() / 2});
        raw.push_back({"Pot", mine + state.pot()});
    }
    raw.push_back({"All-in", legal.maxTo});

    std::vector<SizeChip> chips;
    for (SizeChip chip : raw) {
        chip.to = std::clamp(chip.to, legal.minTo, legal.maxTo);
        if (chip.to == legal.maxTo) chip.label = "All-in";
        const bool seen = std::any_of(chips.begin(), chips.end(), [&](const SizeChip& c) { return c.to == chip.to; });
        if (!seen) chips.push_back(chip);
    }
    return chips;
}

void InputController::sync() {
    if (sameHand()) return;
    handId_ = session_.handId();
    heroSkipped_ = false;
    mucked_.clear();
    clearPending();
    message_.clear();
}

void InputController::clearPending() {
    pendingRank_.reset();
    pendingCards_.clear();
    raising_ = false;
    typed_ = false;
    amountText_.clear();
    chip_ = -1;
    awardSeats_.clear();
}

Expectation InputController::expectation() const {
    Expectation e;
    if (!session_.hasHand()) return e;
    const ReplayResult& r = session_.replay();
    const HandState& s = r.state;
    if (r.conflict) {
        e.kind = Expect::Conflict;
        e.problem = conflictReason(*r.conflict, r.events);
        return e;
    }
    if (!s.requiredPosts().empty()) {
        e.kind = Expect::Posts;
        return e;
    }
    if (s.complete) {
        e.kind = Expect::Complete;
        return e;
    }
    const int hero = s.config.heroSeat;
    const bool heroIn = s.seat(hero).dealtIn && !s.seat(hero).folded;
    const bool skipped = sameHand() && heroSkipped_;
    if (heroIn && !s.heroCards && !skipped && s.street != Street::Showdown) {
        e.kind = Expect::HeroCards;
        e.seat = hero;
        e.cards = 2;
        return e;
    }
    if (s.toAct) {
        e.kind = Expect::Action;
        e.seat = *s.toAct;
        return e;
    }
    if (s.street == Street::Showdown) {
        for (std::size_t p = 0; p < s.showdownPots.size(); ++p) {
            if (s.potWinners[p]) continue;
            for (const int seat : s.showdownPots[p].eligible) {
                const bool isMucked = sameHand() && mucked_.count(seat) > 0;
                if (!s.knownCards(seat) && !isMucked) {
                    e.kind = Expect::ShowCards;
                    e.seat = seat;
                    e.cards = 2;
                    return e;
                }
            }
        }
        for (std::size_t p = 0; p < s.showdownPots.size(); ++p) {
            if (!s.potWinners[p]) {
                e.kind = Expect::AwardPot;
                e.pot = static_cast<int>(p);
                return e;
            }
        }
    }
    if (s.bettingClosed) {
        e.kind = Expect::Board;
        e.cards = s.board.empty() ? 3 : 1;
        return e;
    }
    e.kind = Expect::Conflict;
    e.problem = "the hand is waiting for something this screen cannot enter";
    return e;
}

CardSet InputController::usedCards() const {
    CardSet used = session_.hasHand() ? session_.state().usedCards() : CardSet{};
    if (sameHand()) {
        for (const Card c : pendingCards_) used.insert(c);
    }
    return used;
}

bool InputController::suitAvailable(Suit suit) const {
    return sameHand() && pendingRank_ && !usedCards().contains(Card(*pendingRank_, suit));
}

bool InputController::act(const Event& event) {
    if (auto error = session_.append(event)) {
        message_ = sentenceCase(*error);
        return false;
    }
    clearPending();
    message_.clear();
    return true;
}

bool InputController::press(const KeyPress& key) {
    sync();
    const Expectation e = expectation();
    switch (key.kind) {
        case KeyPress::Kind::Undo: return undo();
        case KeyPress::Kind::Enter: return confirm();
        case KeyPress::Kind::Escape: return escape();
        case KeyPress::Kind::Backspace:
            if (raising_) {
                if (!amountText_.empty()) amountText_.pop_back();
                typed_ = true;
                chip_ = -1;
                return true;
            }
            if (pendingRank_) {
                pendingRank_.reset();
                return true;
            }
            if (!pendingCards_.empty()) {
                pendingCards_.pop_back();
                return true;
            }
            if (!awardSeats_.empty()) {
                awardSeats_.pop_back();
                return true;
            }
            return false;
        case KeyPress::Kind::Left:
        case KeyPress::Kind::Right: {
            if (!raising_) return false;
            const auto chips = sizeChips(session_.state());
            if (chips.empty()) return false;
            const int n = static_cast<int>(chips.size());
            const int step = key.kind == KeyPress::Kind::Right ? 1 : -1;
            const int from = chip_ < 0 ? (step > 0 ? -1 : 0) : chip_;
            selectChip(((from + step) % n + n) % n);
            return true;
        }
        case KeyPress::Kind::Delete:
        case KeyPress::Kind::Palette:
        case KeyPress::Kind::Up:
        case KeyPress::Kind::Down:
        case KeyPress::Kind::Home:
        case KeyPress::Kind::End: return false;  // timeline, palette and review keys: AppModel
        case KeyPress::Kind::Text: break;
    }

    const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(key.ch)));
    if (needsCards(e.kind)) {
        if (const auto rank = parseRank(c)) return pickRank(*rank);
        if (const auto suit = parseSuit(c)) return pickSuit(*suit);
        return false;
    }
    if (e.kind == Expect::Action) {
        if (raising_) return std::isdigit(static_cast<unsigned char>(c)) ? typeDigit(c) : false;
        switch (c) {
            case 'f': return fold();
            case 'c': return checkOrCall();
            case 'r': return raise();
            case 'h': return enterHeroCards();
            default: return false;
        }
    }
    if (e.kind == Expect::AwardPot && c >= '1' && c <= '9') return toggleAwardSeat(c - '1');
    return false;
}

bool InputController::pickRank(Rank rank) {
    sync();
    if (!needsCards(expectation().kind)) return false;
    pendingRank_ = rank;
    message_.clear();
    return true;
}

bool InputController::pickSuit(Suit suit) {
    sync();
    if (!needsCards(expectation().kind)) return false;
    if (!pendingRank_) {
        message_ = "Type a rank first, then the suit.";
        return true;
    }
    const Card card(*pendingRank_, suit);
    if (usedCards().contains(card)) {
        message_ = displayCard(card) + " is already in use.";
        return true;
    }
    return takeCard(card);
}

bool InputController::takeCard(Card card) {
    const Expectation e = expectation();
    pendingRank_.reset();
    pendingCards_.push_back(card);
    message_.clear();
    if (static_cast<int>(pendingCards_.size()) < e.cards) return true;
    const std::vector<Card> cards = pendingCards_;
    Event event = Board{cards};
    if (e.kind == Expect::HeroCards || (e.kind == Expect::ShowCards && e.seat == session_.state().config.heroSeat)) {
        event = DealHero{cards[0], cards[1]};
    } else if (e.kind == Expect::ShowCards) {
        event = Showdown{e.seat, cards[0], cards[1]};
    }
    if (!act(event)) pendingCards_.clear();
    return true;
}

bool InputController::fold() {
    sync();
    const Expectation e = expectation();
    if (e.kind != Expect::Action || !session_.state().legalActions().fold) return false;
    return act(Fold{e.seat});
}

bool InputController::checkOrCall() {
    sync();
    const Expectation e = expectation();
    if (e.kind != Expect::Action) return false;
    const LegalActions legal = session_.state().legalActions();
    if (legal.check) return act(Check{e.seat});
    if (legal.call) return act(Call{e.seat});
    return false;
}

bool InputController::raise() {
    sync();
    if (raising_) return confirm();
    if (expectation().kind != Expect::Action) return false;
    const auto chips = sizeChips(session_.state());
    if (chips.empty()) {
        message_ = "No bet or raise is possible here.";
        return true;
    }
    raising_ = true;
    int index = 0;
    for (std::size_t i = 0; i < chips.size(); ++i) {
        if (suggested_ && chips[i].to == *suggested_) index = static_cast<int>(i);
    }
    selectChip(index);
    message_.clear();
    return true;
}

void InputController::selectChip(int index) {
    sync();
    if (!raising_) return;
    const auto chips = sizeChips(session_.state());
    if (index < 0 || index >= static_cast<int>(chips.size())) return;
    chip_ = index;
    amountText_ = std::to_string(chips[static_cast<std::size_t>(index)].to);
    typed_ = false;
}

bool InputController::typeDigit(char digit) {
    if (!typed_) {
        amountText_.clear();
        typed_ = true;
        chip_ = -1;
    }
    if (amountText_.size() < 12) amountText_.push_back(digit);
    return true;
}

void InputController::setAmountText(const std::string& text) {
    sync();
    if (!raising_) return;
    amountText_.clear();
    for (const char c : text) {
        if (std::isdigit(static_cast<unsigned char>(c)) && amountText_.size() < 12) amountText_.push_back(c);
    }
    typed_ = true;
    chip_ = -1;
    const auto chips = sizeChips(session_.state());
    for (std::size_t i = 0; i < chips.size(); ++i) {
        if (std::to_string(chips[i].to) == amountText_) chip_ = static_cast<int>(i);
    }
}

bool InputController::confirm() {
    sync();
    const Expectation e = expectation();
    switch (e.kind) {
        case Expect::Posts:
            if (auto error = session_.postRequired()) message_ = sentenceCase(*error);
            return true;
        case Expect::Complete:
            if (auto error = session_.startNextHand()) {
                message_ = sentenceCase(*error);
            } else {
                sync();
            }
            return true;
        case Expect::AwardPot:
            if (awardSeats_.empty()) {
                message_ = "Type the winner's seat number first.";
                return true;
            }
            return act(AwardPot{e.pot, awardSeats_});
        case Expect::Action: {
            if (!raising_) return false;
            if (amountText_.empty()) {
                message_ = "Type an amount.";
                return true;
            }
            const Chips to = std::stoll(amountText_);
            const LegalActions legal = session_.state().legalActions();
            if (to > legal.maxTo) {
                message_ = "The most is " + formatChips(legal.maxTo) + " (all-in).";
                return true;
            }
            if (to == legal.maxTo && legal.allIn) return act(AllIn{e.seat});
            if (to < legal.minTo || (!legal.bet && !legal.raise)) {
                message_ = "The minimum is " + formatChips(legal.minTo) + ".";
                return true;
            }
            return act(legal.bet ? Event{Bet{e.seat, to}} : Event{Raise{e.seat, to}});
        }
        default: return false;
    }
}

bool InputController::escape() {
    sync();
    const Expectation e = expectation();
    message_.clear();
    if (raising_) {
        raising_ = false;
        amountText_.clear();
        chip_ = -1;
        return true;
    }
    if (pendingRank_ || !pendingCards_.empty() || !awardSeats_.empty()) {
        clearPending();
        return true;
    }
    if (e.kind == Expect::HeroCards) {
        heroSkipped_ = true;
        return true;
    }
    if (e.kind == Expect::ShowCards) {
        mucked_.insert(e.seat);
        return true;
    }
    return false;
}

bool InputController::undo() {
    sync();
    clearPending();
    message_.clear();
    if (!session_.undo()) {
        message_ = "Nothing to undo.";
        return true;
    }
    return true;
}

bool InputController::toggleAwardSeat(int seat) {
    sync();
    const Expectation e = expectation();
    if (e.kind != Expect::AwardPot) return false;
    const auto& eligible = session_.state().showdownPots[static_cast<std::size_t>(e.pot)].eligible;
    if (std::find(eligible.begin(), eligible.end(), seat) == eligible.end()) {
        message_ = "Seat " + std::to_string(seat + 1) + " cannot win this pot.";
        return true;
    }
    const auto it = std::find(awardSeats_.begin(), awardSeats_.end(), seat);
    if (it == awardSeats_.end()) {
        awardSeats_.push_back(seat);
    } else {
        awardSeats_.erase(it);
    }
    message_.clear();
    return true;
}

bool InputController::enterHeroCards() {
    sync();
    if (!heroSkipped_ || !session_.hasHand() || session_.state().heroCards) return false;
    heroSkipped_ = false;
    return true;
}

}  // namespace poker::app
