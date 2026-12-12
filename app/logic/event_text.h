#pragma once

// Events as editable fields and as short typed commands, for the edit dialog, the table tools
// and the Ctrl+K command palette. Seats are 1-based here, as the user sees them.
//
// Command form: the kind, then its fields in order, separated by spaces; the last field takes
// the rest of the line (cards, winners, a name with spaces). Examples:
//   raise 4 20        seat 4 raises to 20          board Qs 9d 4c    the flop
//   call 6            seat 6 calls                 show 4 Jh Jd      seat 4 shows
//   hero Ah Kd        your cards                   award 1 4 6       main pot split by seats 4 and 6
//   sit 7 200 Dana    Dana sits in seat 7 with 200 blinds 0 3       dead small blind, big blind seat 3
//   rebuy 4 100       button 3      stand 5       move 2 8

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/events.h"

namespace poker::app {

struct FieldSpec {
    std::string key;    // "seat", "amount", "cards", "name", "seat2", "pot", "winners"
    std::string label;  // shown next to the field
};

struct EventKind {
    std::string id;     // command word: "raise", "sit", ...
    std::string label;  // "Raise", "Seat player", ...
    std::vector<FieldSpec> fields;  // in command order
};

const std::vector<EventKind>& eventKinds();
const EventKind* findKind(std::string_view id);  // also accepts a few aliases ("dealer", "all-in")

// An event being edited: "kind" plus the field values as typed.
using Draft = std::map<std::string, std::string>;

Draft draftFor(const Event& event);

struct ParsedEvent {
    std::optional<Event> event;
    std::string error;  // why the fields do not make an event
};

ParsedEvent eventFromDraft(const Draft& draft);
ParsedEvent parseCommand(std::string_view text);
std::string commandFor(const Event& event);

}  // namespace poker::app
