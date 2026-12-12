#pragma once

// Automatic player notes (M8b): what a shown hand reveals about how the player bet it.
//
// For each opponent whose cards were shown in a finished hand, the shown hand is put in its
// board group (core/ranges/hand_groups.h) and compared with the betting:
//   river_bluff    the last river bet or raise was made with air (no made hand worth betting)
//   value_overbet  the last river bet added more than the pot, with a strong made hand
//   thin_value     the last river bet or raise was made with a medium or weak made hand
//   slow_play      a strong made hand on the flop that only checked or called the flop
// Each note is one data point for a note stat: river_bluff counts as a river bet that was a
// bluff, thin_value and value_overbet as river bets that were not; slow_play as a strong flop
// hand played slowly. Pure: the same hand always gives the same notes.

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/opponent/opponent_stats.h"
#include "core/ranges/range_data.h"
#include "core/state/events.h"
#include "core/state/table_state.h"

namespace poker {

enum class NoteKind : std::uint8_t { RiverBluff, ValueOverbet, ThinValue, SlowPlay };

std::string_view noteLabel(NoteKind kind) noexcept;  // "river_bluff", ...
std::optional<NoteKind> parseNoteLabel(std::string_view label) noexcept;

// The note stat a note feeds, and whether it counts as "did" (1) or "did not" (0).
NoteStat noteStatOf(NoteKind kind) noexcept;
bool noteCountsAsDid(NoteKind kind) noexcept;

struct AutoNote {
    int seat;
    NoteKind kind;
    std::size_t eventIndex;  // the event the note is about
    std::string text;        // what the app saw, for the user
    friend bool operator==(const AutoNote&, const AutoNote&) = default;
};

// Notes for a finished hand (none for an unfinished one, or for hero).
std::vector<AutoNote> analyseShowdown(const TableState& table, std::span<const Event> events,
                                      const PostflopActionModel& model);

}  // namespace poker
