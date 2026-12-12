#pragma once

// Every player's stat counts across all sessions, from the stored hands (Qt-free).
//
// Identity: the same name, ignoring case (ASCII letters), is the same player in every session.
// Names the app gives unnamed seats ("Seat 4") are kept per session, so two unnamed players in
// different sessions are never merged. A seat's name comes from its player record when the hand
// has one, else from the seat name saved with the hand (hands saved before player records).
// Only finished hands count; counting is in core/opponent/hand_stats.h, so a hand that is
// edited is simply counted again.

#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/opponent/hand_stats.h"
#include "core/storage/database.h"

namespace poker::app {

bool isDefaultSeatName(const std::string& name);  // "Seat 4", any case
std::string identityKey(const std::string& name, storage::Id sessionId);

struct PlayerTotals {
    std::string name;  // as last seen
    int hands = 0;     // finished hands dealt in
    StatCounts counts{};
};

class PlayerBook {
public:
    // Reads every finished hand in the database.
    void rebuild(const storage::Database& db);
    // Counts (or recounts, or removes if no longer finished) one hand.
    void updateHand(const storage::Database& db, storage::Id handId);
    // The key of the player in `seat` of a hand.
    std::string seatKey(const storage::Database& db, storage::Id sessionId, const TableState& table,
                        const storage::SeatPlayers& players, int seat) const;

    const PlayerTotals* totals(const std::string& key) const;
    bool counts(storage::Id handId) const { return perHand_.count(handId) > 0; }
    // Finished hands the player has played after `handId` (later hands have larger ids).
    int handsAfter(const std::string& key, storage::Id handId) const;
    std::size_t handsCounted() const { return perHand_.size(); }

private:
    struct SeatLine {
        std::string key;
        std::string name;
        StatCounts counts;
    };
    void add(const std::vector<SeatLine>& lines, int sign);
    std::vector<SeatLine> linesFor(const storage::Database& db, const storage::LoadedHand& hand) const;

    std::map<storage::Id, std::vector<SeatLine>> perHand_;
    std::map<std::string, PlayerTotals> totals_;
    std::map<storage::Id, std::string> nicknames_;  // player id -> name, refreshed on rebuild
};

}  // namespace poker::app
