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

namespace poker {

// Where a table's numbers come from. Taken from the table file's header and carried on every
// lookup, so the advice and the UI can label placeholder strategy clearly.
enum class StrategySource : std::uint8_t { Placeholder, Solver };

std::string_view toString(StrategySource source) noexcept;  // "placeholder", "solver"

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
    std::string name;
    int version = 0;  // the table data's version; AdviceLog records it
    StrategySource source = StrategySource::Placeholder;
    std::vector<StackBucket> buckets;
};

struct SpotQuery {
    int players;  // HandState::playersDealt
    Position position;
    double effectiveStackBB;
    std::string history;
    std::array<Card, 2> hero;
};

struct StrategyLookup {
    std::vector<ActionFrequency> actions;
    StrategySource source;  // always the table's source
    std::string tableName;
    int tableVersion;
    SpotKey spot;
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

// The bucket label for a stack in big blinds, or nullopt if no bucket covers it.
std::optional<std::string> bucketFor(const StrategyTableInfo& info, double effectiveStackBB);

// Thrown when a table cannot be loaded. The message names the file and line.
class StrategyLoadError : public std::runtime_error {
public:
    explicit StrategyLoadError(const std::string& message) : std::runtime_error(message) {}
};

// Reads a table file, choosing the reader from the file's format line.
std::unique_ptr<StrategyTable> loadStrategyTable(const std::string& path);

// Text format, version 1 ("poker-strategy"). `sourceName` is used in error messages.
//
//   # PLACEHOLDER: ...              first line, required when the source is placeholder
//   format poker-strategy 1
//   name preflop_placeholder        a name containing "placeholder" must have source placeholder
//   version 1
//   source placeholder              placeholder | solver
//   buckets 0-30 30-60 60-150 150+  big blinds of effective stack, [low, high)
//   spot 6 UTG 60-150 -             players, position, bucket label, history key
//   AA raise:2.5bb:1                hand class, then action[:size]:frequency items
//   A5s raise:8bb:0.5 fold:0.5
//   * fold:1                        every class not listed in this spot
//
// Lines starting with '#' and blank lines are ignored. Actions: fold, check, call, allin
// (no size) and raise (size required, in big blinds, written like "2.5bb").
std::unique_ptr<StrategyTable> parseTextStrategyTable(std::string_view text,
                                                      const std::string& sourceName);

}  // namespace poker
