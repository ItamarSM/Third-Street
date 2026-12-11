#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "core/cards/card.h"
#include "core/cards/card_set.h"
#include "core/equity/combo.h"

namespace poker {

class Range;

struct RangeParseResult;

// An opponent's possible hole cards: a weight in [0, 1] for each of the 1,326 combos
// (0 = never, 1 = always; in between = played that share of the time).
class Range {
public:
    Range() = default;  // empty: every weight 0

    static Range random();  // any two cards, weight 1
    static Range single(Card a, Card b);

    // Range text: comma-separated items, each optionally followed by ":weight" (0 to 1, default
    // 1). Later items override earlier ones for the same combos. Items:
    //   random         any two cards
    //   AhKh           one exact combo
    //   QQ  AKs  AKo   a pair, suited or offsuit hand; AK means both suited and offsuit
    //   QQ+            QQ, KK, AA
    //   ATs+  ATo+     same top card, kicker from T up to one below the top: ATs, AJs, AQs, AKs
    //   22-55          pairs from 22 to 55
    //   A2s-A5s        same top card and suitedness, kickers from 2 to 5
    // Ranks and suits are case-insensitive ("qq", "akS").
    static RangeParseResult parse(std::string_view text);

    double weight(int combo) const { return weights_[static_cast<std::size_t>(combo)]; }
    double weight(Card a, Card b) const { return weight(comboIndex(a, b)); }
    // Precondition: 0 <= w <= 1.
    void setWeight(int combo, double w) { weights_[static_cast<std::size_t>(combo)] = w; }

    // Sets to 0 every combo that uses one of `cards`.
    void removeCards(CardSet cards);
    Range without(CardSet cards) const;

    int comboCount() const;  // combos with weight > 0
    double totalWeight() const;
    bool empty() const { return comboCount() == 0; }

    friend bool operator==(const Range&, const Range&) = default;

private:
    std::array<double, kComboCount> weights_{};
};

struct RangeParseResult {
    std::optional<Range> range;  // nullopt if the text is invalid
    std::string error;           // why, when range is nullopt
};

}  // namespace poker
