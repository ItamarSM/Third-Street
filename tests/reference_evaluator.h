#pragma once

#include <span>

#include "core/cards/card.h"
#include "core/equity/hand_evaluator.h"

namespace poker::testing {

// Deliberately slow, obvious evaluator used only to check the fast one.
// It scores every 5-card subset by sorting and grouping ranks, and keeps the best.
HandRank referenceEvaluate5(std::span<const Card> five);
HandRank referenceEvaluate(std::span<const Card> cards);  // 5 to 7 cards

}  // namespace poker::testing
