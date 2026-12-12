#pragma once

// Text the screen shows. Amounts are whole chips shown with a "$" sign ("$1,250"); the table's
// smallest unit is one dollar for now.

#include <span>
#include <string>
#include <string_view>

#include "core/advice/advice.h"
#include "core/cards/card.h"
#include "core/state/events.h"
#include "core/state/hand_state.h"

namespace poker::app {

std::string formatChips(Chips amount);           // "$1,250"
std::string displayCard(Card card);              // "A♥"
std::string displayCards(std::span<const Card> cards);  // "A♥ K♦"
bool isRed(Card card);                           // hearts and diamonds
std::string sentenceCase(std::string_view text);  // first letter upper case
std::string streetName(Street street);            // "Preflop", "Flop", ...

// The name shown for a seat: "You" for hero, else the player's name, else "Seat 4".
std::string playerName(const HandState& state, int seat);

// Timeline label for `event`, given the state just before it was applied, e.g. "Mika raises
// to $6", "Sam calls $6", "Flop Q♠ 9♦ 4♣".
std::string eventLabel(const HandState& before, const Event& event);

// What a seat did, for its seat card: "Raised to $6", "Called $6", "Posted $1", "Folded".
std::string seatActionLabel(const HandState& before, const Event& event);

// Advice headline: "Raise to $24", "Call $6", "Check", "All-in $250".
std::string adviceHeadline(const Advice& advice);
// "Mix: raise 70%, call 30%." or empty when the advice has no mix.
std::string adviceMix(const Advice& advice);
std::string percent(double share);  // "41%"

}  // namespace poker::app
