#include "app/logic/player_book.h"

#include <cctype>

namespace poker::app {

namespace {

std::string lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

bool isDefaultSeatName(const std::string& name) {
    const std::string l = lower(name);
    if (l.rfind("seat ", 0) != 0 || l.size() == 5) return false;
    for (std::size_t i = 5; i < l.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(l[i]))) return false;
    }
    return true;
}

std::string identityKey(const std::string& name, storage::Id sessionId) {
    if (isDefaultSeatName(name)) return "#" + std::to_string(sessionId) + ":" + lower(name);
    return lower(name);
}

std::string PlayerBook::seatKey(const storage::Database&, storage::Id sessionId, const TableState& table,
                                const storage::SeatPlayers& players, int seat) const {
    const auto& id = players[static_cast<std::size_t>(seat)];
    if (id) {
        if (const auto it = nicknames_.find(*id); it != nicknames_.end()) return identityKey(it->second, sessionId);
    }
    return identityKey(table.seats[static_cast<std::size_t>(seat)].name, sessionId);
}

std::vector<PlayerBook::SeatLine> PlayerBook::linesFor(const storage::Database& db, const storage::LoadedHand& hand) const {
    std::vector<SeatLine> lines;
    if (!hand.replay.state.complete) return lines;
    const HandCounts counts = countHand(hand.table, hand.events);
    for (int seat = 0; seat < hand.table.config.seatCount; ++seat) {
        const auto k = static_cast<std::size_t>(seat);
        if (!counts.dealtIn[k]) continue;
        const auto& id = hand.players[k];
        std::string name = hand.table.seats[k].name;
        if (id) {
            if (const auto it = nicknames_.find(*id); it != nicknames_.end()) name = it->second;
        }
        lines.push_back({seatKey(db, hand.sessionId, hand.table, hand.players, seat), name, counts.seats[k]});
    }
    return lines;
}

void PlayerBook::add(const std::vector<SeatLine>& lines, int sign) {
    for (const SeatLine& line : lines) {
        PlayerTotals& t = totals_[line.key];
        t.hands += sign;
        for (std::size_t i = 0; i < kStatCount; ++i) {
            t.counts[i].chances += sign * line.counts[i].chances;
            t.counts[i].times += sign * line.counts[i].times;
        }
        if (sign > 0) t.name = line.name;
        if (t.hands == 0) totals_.erase(line.key);
    }
}

void PlayerBook::rebuild(const storage::Database& db) {
    perHand_.clear();
    totals_.clear();
    nicknames_.clear();
    for (const storage::PlayerRecord& p : db.allPlayers()) nicknames_[p.id] = p.nickname;
    for (const storage::SessionRecord& session : db.sessions()) {
        for (const storage::HandSummary& summary : db.hands(session.id)) {
            if (!summary.complete) continue;
            const auto lines = linesFor(db, db.loadHand(summary.id));
            add(lines, +1);
            perHand_[summary.id] = lines;
        }
    }
}

void PlayerBook::updateHand(const storage::Database& db, storage::Id handId) {
    if (const auto it = perHand_.find(handId); it != perHand_.end()) {
        add(it->second, -1);
        perHand_.erase(it);
    }
    for (const storage::PlayerRecord& p : db.allPlayers()) nicknames_[p.id] = p.nickname;
    const auto lines = linesFor(db, db.loadHand(handId));
    if (!lines.empty()) {
        add(lines, +1);
        perHand_[handId] = lines;
    }
}

int PlayerBook::handsAfter(const std::string& key, storage::Id handId) const {
    int n = 0;
    for (auto it = perHand_.upper_bound(handId); it != perHand_.end(); ++it) {
        for (const SeatLine& line : it->second) {
            if (line.key == key) {
                ++n;
                break;
            }
        }
    }
    return n;
}

const PlayerTotals* PlayerBook::totals(const std::string& key) const {
    const auto it = totals_.find(key);
    return it == totals_.end() ? nullptr : &it->second;
}

}  // namespace poker::app
