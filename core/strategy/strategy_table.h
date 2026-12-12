#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/cards/card.h"
#include "core/state/position.h"
#include "core/strategy/history.h"

namespace poker {

// Where a table's numbers come from. Taken from the table file's header and carried on every
// lookup, so the advice and the UI can label placeholder and approximate strategy clearly.
//   Placeholder  hand-written, not computed
//   Solver       an equilibrium of the full game (none yet)
//   Approximate  an equilibrium of a simplified game (M11: no betting after the flop)
//   Imported     a chart you supplied (core/strategy/chart.h), labelled with your source name
enum class StrategySource : std::uint8_t { Placeholder, Solver, Approximate, Imported };

std::string_view toString(StrategySource source) noexcept;  // "placeholder", "solver", "approximate", "imported"

enum class StrategyAction : std::uint8_t { Fold, Check, Call, Raise, AllIn };

std::string_view toString(StrategyAction action) noexcept;  // "fold", "check", ...

struct ActionFrequency {
    StrategyAction action;
    std::optional<double> sizeBB;  // Raise only: the raise-to total in big blinds
    double frequency;              // 0..1; a hand's frequencies sum to 1
    friend bool operator==(const ActionFrequency&, const ActionFrequency&) = default;
};

// Effective-stack bucket in big blinds: [low, high), or [low, infinity) when high is empty.
struct StackBucket {
    std::string label;  // as written in the file, e.g. "60-150" or "150+"
    double low;
    std::optional<double> high;
    friend bool operator==(const StackBucket&, const StackBucket&) = default;
};

// One decision point: number of players dealt in, hero's position, stack bucket and the
// action before hero (see history.h for the key's form).
struct SpotKey {
    int players;
    Position position;
    std::string bucket;   // a StackBucket label
    std::string history;  // "-" when nobody has entered the pot
    friend bool operator==(const SpotKey&, const SpotKey&) = default;
    friend auto operator<=>(const SpotKey&, const SpotKey&) = default;
};

struct StrategyTableInfo {
    int format = 1;  // the text format version: 1 (history without sizes) or 2 (with sizes)
    std::string name;
    int version = 0;  // the table data's version; AdviceLog records it
    StrategySource source = StrategySource::Placeholder;
    std::string label;  // a source name for people ("Coach X 6-max 100bb"); required for imported tables
    std::vector<StackBucket> buckets;
};

struct SpotQuery {
    int players;  // HandState::playersDealt
    Position position;
    double effectiveStackBB;
    std::string history;  // preflopHistory(): format 1 tables match on this
    std::array<Card, 2> hero;
    std::vector<HistoryStep> steps;  // preflopSteps(): format 2 tables match on these
};

struct StrategyLookup {
    std::vector<ActionFrequency> actions;
    StrategySource source;  // always the source of the table that answered
    std::string label;      // that table's label (empty when it has none)
    std::string tableName;
    int tableVersion;
    SpotKey spot;  // the spot used; for a format 2 table, the history after size mapping
    std::string handClass;
};

// A loaded strategy table. The text format below is the only implementation for now; real
// solver tables will need a compact binary format, added as another implementation behind
// this interface without changing callers.
class StrategyTable {
public:
    virtual ~StrategyTable() = default;
    virtual const StrategyTableInfo& info() const = 0;
    // Every spot in the table.
    virtual std::vector<SpotKey> spots() const = 0;
    // nullopt when the stack is outside every bucket, the spot is not in the table, or the
    // spot has no entry for hero's hand class.
    virtual std::optional<StrategyLookup> lookup(const SpotQuery& query) const = 0;
};

// A table that answers spots with exactly two players dealt in and an effective stack of at most
// `maxStackBB` from `headsUp`, and every other spot (and any heads-up spot `headsUp` does not
// have) from `main`. Either may be null. info() is main's (headsUp's when main is null); each
// lookup carries the source, name and version of the table that answered it.
std::unique_ptr<StrategyTable> combineHeadsUp(std::unique_ptr<StrategyTable> main, std::unique_ptr<StrategyTable> headsUp,
                                              double maxStackBB);

// A table that answers from `first` when it can, and otherwise from `then`. Either may be null.
std::unique_ptr<StrategyTable> combineFirst(std::unique_ptr<StrategyTable> first, std::unique_ptr<StrategyTable> then);

// The bucket label for a stack in big blinds, or nullopt if no bucket covers it.
std::optional<std::string> bucketFor(const StrategyTableInfo& info, double effectiveStackBB);

// Thrown when a table cannot be loaded. The message names the file and line.
class StrategyLoadError : public std::runtime_error {
public:
    explicit StrategyLoadError(const std::string& message) : std::runtime_error(message) {}
};

// Reads a table file, choosing the reader from the file's format line.
std::unique_ptr<StrategyTable> loadStrategyTable(const std::string& path);

// Text format ("poker-strategy"), versions 1 and 2. `sourceName` is used in error messages.
//
//   # PLACEHOLDER: ...              first line, required when the source is placeholder
//   format poker-strategy 1
//   name preflop_placeholder        a name containing "placeholder" must have source placeholder
//   version 1
//   source placeholder              placeholder | solver | approximate | imported
//   label Coach X 6-max 100bb       optional; required with source imported
//   buckets 0-30 30-60 60-150 150+  big blinds of effective stack, [low, high)
//   spot 6 UTG 60-150 -             players, position, bucket label, history key (the rest of
//                                   the line; it may contain spaces)
//   AA raise:2.5bb:1                hand class, then action[:size]:frequency items
//   A5s raise:8bb:0.5 fold:0.5
//   * fold:1                        every class not listed in this spot
//
// Lines starting with '#' and blank lines are ignored. Actions: fold, check, call, allin
// (no size) and raise (size required, in big blinds, written like "2.5bb").
//
// A name containing "approximate" must have source approximate, and the other way round, so an
// approximate table can never be read as solver output.
//
// Version 2 differs only in the history key, which carries sizes: each item is
// "<position>:limp", "<position>:call", "<position>:allin" (an all-in that raises) or
// "<position>:<open|3bet|4bet|5bet>:<size>bb" (the raise-to total), e.g.
//   spot 2 BB 8-12.5 BTN:open:2.5bb
//   spot 2 BTN 8-12.5 BTN:open:2.5bb BB:3bet:7.5bb
// A lookup matches the query's steps item by item: limps and calls must match exactly; a raise
// or all-in in the query goes to the raise or all-in in the table, from the same position,
// whose size is nearest on a log scale (an all-in in the table counts as a raise to the
// query's effective stack). The query's history string is not used.
std::unique_ptr<StrategyTable> parseTextStrategyTable(std::string_view text,
                                                      const std::string& sourceName);

}  // namespace poker
