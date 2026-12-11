#include "core/state/edit.h"

#include <stdexcept>
#include <vector>

namespace poker {

namespace {

EditResult rerun(const TableState& table, const std::vector<Event>& events, std::size_t first) {
    return EditResult{first, replay(table, events, ReplayOptions{.autoFix = true})};
}

auto offset(std::size_t index) { return static_cast<std::ptrdiff_t>(index); }

}  // namespace

EditResult appendEvent(const TableState& table, std::span<const Event> events, const Event& event) {
    std::vector<Event> next(events.begin(), events.end());
    next.push_back(event);
    return rerun(table, next, events.size());
}

EditResult undoLast(const TableState& table, std::span<const Event> events) {
    if (events.empty()) {
        throw std::out_of_range("undo with no events");
    }
    const std::vector<Event> next(events.begin(), events.end() - 1);
    return rerun(table, next, next.size());
}

EditResult replaceEvent(const TableState& table, std::span<const Event> events, std::size_t index,
                        const Event& event) {
    if (index >= events.size()) {
        throw std::out_of_range("replaceEvent index");
    }
    std::vector<Event> next(events.begin(), events.end());
    next[index] = event;
    return rerun(table, next, index);
}

EditResult insertEvent(const TableState& table, std::span<const Event> events, std::size_t index,
                       const Event& event) {
    if (index > events.size()) {
        throw std::out_of_range("insertEvent index");
    }
    std::vector<Event> next(events.begin(), events.end());
    next.insert(next.begin() + offset(index), event);
    return rerun(table, next, index);
}

EditResult eraseEvent(const TableState& table, std::span<const Event> events, std::size_t index) {
    if (index >= events.size()) {
        throw std::out_of_range("eraseEvent index");
    }
    std::vector<Event> next(events.begin(), events.end());
    next.erase(next.begin() + offset(index));
    return rerun(table, next, index);
}

}  // namespace poker
