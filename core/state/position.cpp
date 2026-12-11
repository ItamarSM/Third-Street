#include "core/state/position.h"

#include <algorithm>

namespace poker {

std::string_view toString(Position position) noexcept {
    switch (position) {
        case Position::BTN: return "BTN";
        case Position::SB: return "SB";
        case Position::BB: return "BB";
        case Position::UTG: return "UTG";
        case Position::UTG1: return "UTG+1";
        case Position::UTG2: return "UTG+2";
        case Position::LJ: return "LJ";
        case Position::HJ: return "HJ";
        case Position::CO: return "CO";
    }
    return "?";
}

std::optional<Position> parsePosition(std::string_view text) noexcept {
    for (int i = 0; i <= static_cast<int>(Position::CO); ++i) {
        const auto p = static_cast<Position>(i);
        if (toString(p) == text) {
            return p;
        }
    }
    return std::nullopt;
}

std::vector<Position> positionLabels(int players) {
    if (players == 2) {
        return {Position::BTN, Position::BB};
    }
    std::vector<Position> labels{Position::BTN, Position::SB, Position::BB};
    const int middle = std::clamp(players, 3, 9) - 3;  // seats between BB and BTN
    if (middle == 0) {
        return labels;
    }
    labels.push_back(Position::UTG);
    const int after = middle - 1;  // seats after UTG, before the button
    const int early = std::max(0, after - 3);
    const Position earlyLabels[] = {Position::UTG1, Position::UTG2};
    for (int i = 0; i < early; ++i) {
        labels.push_back(earlyLabels[i]);
    }
    const Position lateLabels[] = {Position::LJ, Position::HJ, Position::CO};
    const int late = std::min(after, 3);
    for (int i = 3 - late; i < 3; ++i) {
        labels.push_back(lateLabels[i]);
    }
    return labels;
}

}  // namespace poker
