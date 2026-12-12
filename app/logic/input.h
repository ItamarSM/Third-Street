#pragma once

// What the hand needs entered next, and the keyboard state machine that enters it. Mouse clicks
// in the UI call the same functions as the keys, so both paths behave the same. The key map is
// documented in docs/ui.md ("Keyboard").

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "app/logic/hand_session.h"
#include "core/cards/card.h"
#include "core/cards/card_set.h"

namespace poker::app {

enum class Expect : std::uint8_t {
    NoHand,     // no table yet
    Conflict,   // the hand has an illegal event to fix first
    Posts,      // antes and blinds still to post (Enter posts them)
    HeroCards,  // hero's two cards (Esc skips)
    Action,     // a betting action by `seat`
    Board,      // flop (3 cards), turn or river (1)
    ShowCards,  // cards shown by `seat` at showdown (Esc: mucked)
    AwardPot,   // who wins pot `pot` (when the shown cards cannot decide it)
    Complete,   // hand over (Enter starts the next hand)
};

struct Expectation {
    Expect kind = Expect::NoHand;
    int seat = -1;
    int cards = 0;  // cards to enter for HeroCards, Board and ShowCards
    int pot = -1;
    std::string problem;  // for Conflict
};

// A raise size shortcut. `to` is the street total, already made legal.
struct SizeChip {
    std::string label;  // "Min", "3x", "4x", "1/2 pot", "Pot", "All-in"
    Chips to = 0;
    friend bool operator==(const SizeChip&, const SizeChip&) = default;
};

// Raise shortcuts for the seat to act: facing a bet, Min, 3x and 4x the bet, All-in; with no
// bet yet, Min, 1/2 pot, Pot, All-in. Each is clamped to the legal range and chips that land on
// the same amount are merged (the first label is kept). Empty when the seat cannot bet or raise.
std::vector<SizeChip> sizeChips(const HandState& state);

struct KeyPress {
    enum class Kind : std::uint8_t { Text, Enter, Escape, Backspace, Left, Right, Undo, Delete, Palette, Up, Down, Home, End };
    Kind kind = Kind::Text;
    char ch = 0;  // for Text
};

class InputController {
public:
    explicit InputController(HandSession& session) : session_(session) {}

    Expectation expectation() const;

    // Keyboard. Returns true when the key was used.
    bool press(const KeyPress& key);

    // The same steps, for the mouse.
    bool pickRank(Rank rank);
    bool pickSuit(Suit suit);
    bool fold();
    bool checkOrCall();
    // Opens raise entry with the chip matching the suggested raise (the advice) selected, or
    // Min. Pressed again while raise entry is open, it confirms.
    bool raise();
    void selectChip(int index);
    void setAmountText(const std::string& text);
    bool confirm();  // Enter
    bool escape();   // Esc
    bool undo();     // Ctrl+Z
    bool toggleAwardSeat(int seat);
    // Reopens hero card entry after it was skipped.
    bool enterHeroCards();

    // State for the screen.
    std::optional<Rank> pendingRank() const { return pendingRank_; }
    const std::vector<Card>& pendingCards() const { return pendingCards_; }
    bool raising() const { return raising_; }
    const std::string& amountText() const { return amountText_; }
    int selectedChip() const { return chip_; }
    const std::vector<int>& awardSeats() const { return awardSeats_; }
    bool heroCardsSkipped() const { return heroSkipped_; }
    bool mucked(int seat) const { return mucked_.count(seat) > 0; }
    // Message from the last refused key or click ("Ah is already in use"); empty when fine.
    const std::string& message() const { return message_; }
    // Cards on the table, hero's cards, shown cards and the cards being entered.
    CardSet usedCards() const;
    bool suitAvailable(Suit suit) const;  // for the pending rank

    // Forgets the per-hand memory (skipped cards, mucked seats, pending input) when the session
    // has moved to another hand. Every mutating call does this first.
    void sync();
    // The advised raise total, preselected when raise entry opens.
    void setSuggestedRaise(std::optional<Chips> to) { suggested_ = to; }

private:
    bool sameHand() const { return handId_ == session_.handId(); }
    void clearPending();
    bool takeCard(Card card);
    bool act(const Event& event);
    bool typeDigit(char digit);

    HandSession& session_;
    storage::Id handId_ = 0;
    bool heroSkipped_ = false;
    std::set<int> mucked_;
    std::optional<Rank> pendingRank_;
    std::vector<Card> pendingCards_;
    bool raising_ = false;
    bool typed_ = false;  // the amount was typed (the first digit replaces a chip's amount)
    std::string amountText_;
    int chip_ = -1;
    std::vector<int> awardSeats_;
    std::string message_;
    std::optional<Chips> suggested_;
};

}  // namespace poker::app
