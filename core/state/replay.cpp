#include "core/state/replay.h"

#include "core/state/rules.h"

namespace poker {

ReplayResult replay(const TableState& table, std::span<const Event> events) {
    ReplayResult result;
    if (auto err = validate(table)) {
        result.state.config = table.config;
        result.conflict = Conflict{std::nullopt, *err};
        return result;
    }
    result.state = startHand(table);
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (auto err = applyEvent(result.state, events[i])) {
            result.conflict = Conflict{i, describe(events[i]) + ": " + *err};
            return result;
        }
        ++result.applied;
    }
    return result;
}

}  // namespace poker
