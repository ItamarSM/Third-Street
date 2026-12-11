#pragma once

// Tie handling for tools/hand_order, kept apart so it can be tested.
//
// Neighbouring classes whose equities stay closer than the required number of standard errors
// even at the sample cap are "tied". Tied neighbours form groups (a chain of tied pairs is one
// group); inside a group the order follows a fixed rule instead of the noisy equities: the order
// of allHandClasses() (pairs from AA down, then suited, then offsuit, higher ranks first).

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "core/strategy/hand_class.h"

namespace poker::tools {

struct RankedClass {
    std::string cls;
    double equity;
};

// `ranked` is sorted by equity, best first; `tiedWithNext[k]` says whether ranked[k] and
// ranked[k + 1] are tied. Returns the final order, with each tied group in the fixed order, and
// the group number of each class in that order (-1 when not tied).
struct TiedOrder {
    std::vector<std::string> order;
    std::vector<int> group;
};

inline int fixedRank(const std::string& cls) {
    const auto& all = allHandClasses();
    return static_cast<int>(std::find(all.begin(), all.end(), cls) - all.begin());
}

inline TiedOrder orderWithTies(const std::vector<RankedClass>& ranked, const std::vector<bool>& tiedWithNext) {
    TiedOrder out;
    int groups = 0;
    std::size_t k = 0;
    while (k < ranked.size()) {
        std::size_t end = k + 1;
        while (end < ranked.size() && tiedWithNext[end - 1]) ++end;
        std::vector<std::string> block;
        for (std::size_t i = k; i < end; ++i) block.push_back(ranked[i].cls);
        const int group = block.size() > 1 ? groups++ : -1;
        if (block.size() > 1) {
            std::sort(block.begin(), block.end(),
                      [](const std::string& a, const std::string& b) { return fixedRank(a) < fixedRank(b); });
        }
        for (const std::string& cls : block) {
            out.order.push_back(cls);
            out.group.push_back(group);
        }
        k = end;
    }
    return out;
}

// True when every pair of classes that is not tied in either run is in the same order in both.
inline bool sameOrderExceptTies(const TiedOrder& a, const TiedOrder& b) {
    if (a.order.size() != b.order.size()) return false;
    std::vector<std::size_t> posB(a.order.size());
    std::vector<int> groupB(a.order.size());
    std::vector<int> groupA(a.order.size());
    std::vector<std::string> names = a.order;
    for (std::size_t i = 0; i < a.order.size(); ++i) {
        const auto it = std::find(b.order.begin(), b.order.end(), a.order[i]);
        if (it == b.order.end()) return false;
        const auto j = static_cast<std::size_t>(it - b.order.begin());
        posB[i] = j;
        groupA[i] = a.group[i];
        groupB[i] = b.group[j];
    }
    for (std::size_t x = 0; x < a.order.size(); ++x) {
        for (std::size_t y = x + 1; y < a.order.size(); ++y) {
            const bool tiedInA = groupA[x] >= 0 && groupA[x] == groupA[y];
            const bool tiedInB = groupB[x] >= 0 && groupB[x] == groupB[y];
            if (!tiedInA && !tiedInB && posB[x] > posB[y]) return false;
        }
    }
    return true;
}

}  // namespace poker::tools
