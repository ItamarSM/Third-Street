#include "core/strategy/hand_class.h"

namespace poker {

std::string handClass(Card a, Card b) {
    Rank hi = a.rank();
    Rank lo = b.rank();
    if (hi < lo) {
        std::swap(hi, lo);
    }
    std::string out{toChar(hi), toChar(lo)};
    if (hi != lo) {
        out += a.suit() == b.suit() ? 's' : 'o';
    }
    return out;
}

bool isHandClass(std::string_view text) {
    const auto& all = allHandClasses();
    for (const std::string& c : all) {
        if (c == text) {
            return true;
        }
    }
    return false;
}

const std::vector<std::string>& allHandClasses() {
    static const std::vector<std::string> classes = [] {
        std::vector<std::string> out;
        for (int r = kRankCount - 1; r >= 0; --r) {
            const char c = toChar(static_cast<Rank>(r));
            out.push_back({c, c});
        }
        for (const char suffix : {'s', 'o'}) {
            for (int hi = kRankCount - 1; hi >= 1; --hi) {
                for (int lo = hi - 1; lo >= 0; --lo) {
                    out.push_back({toChar(static_cast<Rank>(hi)), toChar(static_cast<Rank>(lo)), suffix});
                }
            }
        }
        return out;
    }();
    return classes;
}

}  // namespace poker
