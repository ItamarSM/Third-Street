#include "core/ranges/hand_groups.h"

#include <algorithm>
#include <vector>

#include "core/cards/card_set.h"
#include "core/equity/hand_evaluator.h"

namespace poker {

std::array<std::optional<HandGroup>, kComboCount> groupCombos(std::span<const Card> board,
                                                              const PostflopActionModel& model) {
    std::array<std::optional<HandGroup>, kComboCount> out{};
    const CardSet boardSet(board);
    std::vector<int> combos;
    std::vector<HandRank> ranks;
    for (int c = 0; c < kComboCount; ++c) {
        if ((comboCards(c) & boardSet).empty()) {
            combos.push_back(c);
            ranks.push_back(evaluate(comboCards(c) | boardSet));
        }
    }
    std::vector<HandRank> sorted = ranks;
    std::sort(sorted.begin(), sorted.end());
    const double others = static_cast<double>(combos.size() - 1);

    const bool drawsPossible = board.size() < 5;
    std::vector<Card> remaining;
    if (drawsPossible) {
        (CardSet::all() - boardSet).forEach([&](Card c) { remaining.push_back(c); });
    }

    for (std::size_t k = 0; k < combos.size(); ++k) {
        const auto lower = std::lower_bound(sorted.begin(), sorted.end(), ranks[k]) - sorted.begin();
        const auto upper = std::upper_bound(sorted.begin(), sorted.end(), ranks[k]) - sorted.begin();
        const double beaten = static_cast<double>(lower) + 0.5 * static_cast<double>(upper - lower - 1);
        const double percentile = others > 0 ? beaten / others : 0.0;

        int outs = 0;
        if (drawsPossible && ranks[k].category() < HandCategory::Straight) {
            const CardSet hole = comboCards(combos[k]);
            for (const Card next : remaining) {
                if (hole.contains(next)) continue;
                CardSet withNext = boardSet;
                withNext.insert(next);
                const HandRank after = evaluate(hole | withNext);
                const bool straightOrBetter = after.category() >= HandCategory::Straight &&
                                              after.category() != HandCategory::FullHouse &&
                                              after.category() != HandCategory::FourOfAKind;
                if (!straightOrBetter) continue;
                if (withNext.size() == 5 && evaluate(withNext) == after) continue;  // the board plays
                ++outs;
            }
        }

        HandGroup g = HandGroup::Air;
        if (percentile >= model.strongMade()) g = HandGroup::StrongMade;
        else if (percentile >= model.mediumMade()) g = HandGroup::MediumMade;
        else if (outs >= model.strongDrawOuts()) g = HandGroup::StrongDraw;
        else if (percentile >= model.weakMade()) g = HandGroup::WeakMade;
        else if (outs >= model.weakDrawOuts()) g = HandGroup::WeakDraw;
        out[static_cast<std::size_t>(combos[k])] = g;
    }
    return out;
}

}  // namespace poker
