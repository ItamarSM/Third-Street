#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/cards/card.h"

namespace poker {

// The 169 preflop hand classes: 13 pairs ("AA", 6 combos each), 78 suited ("AKs", 4 each)
// and 78 offsuit ("AKo", 12 each). The higher rank always comes first.
std::string handClass(Card a, Card b);

// True for a valid class written as above ("AKs", "TT", "72o"; ranks upper case).
bool isHandClass(std::string_view text);

// All 169 classes, pairs from AA down, then suited, then offsuit.
const std::vector<std::string>& allHandClasses();

}  // namespace poker
