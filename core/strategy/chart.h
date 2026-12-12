#pragma once

// Preflop charts you supply (accuracy plan, part 1): the "poker-chart 1" text format, its
// validator, and the range text it reads hands from. The guide is docs/charts.md.
//
//   format poker-chart 1
//   name coach_x_6max_100          one word
//   source Coach X 6-max 100bb     your label, shown in the advice
//   kind imported                  imported (default) | solver (only when you write it)
//   players 6                      2 to 9
//   stack 100                      big blinds
//   situation UTG open                         hero's position, then the situation:
//   situation BB vs-open UTG 2.5                 open | vs-open <opener> <open size>
//   situation UTG vs-3bet BTN 2.5 8              | vs-3bet <3-bettor> <open size> <3-bet size>
//   situation BTN vs-4bet UTG 2.5 8 20           | vs-4bet <4-bettor> <open> <3-bet> <4-bet size>
//   raise 2.5 AA,KK,AQs:0.5        an action ([size in bb for raise]) and hands
//   call 22+,A2s+,KTo-K8o           hands: classes (AKs, AKo, AK = both, 77), with ":frequency"
//   fold rest                      "rest": what is left of every class (1 minus its frequencies so far)
//   raise 2.5 from utg_open.txt    hands read from a range file in the same folder: Pio/Monker-style
//                                  range text ("AKs:0.5,QQ,JTs:0.25", commas or line breaks between
//                                  hands). Combos like AhKh:0.5 are averaged into their class, the
//                                  class's missing combos counting as 0. Lines starting with '#' are skipped.
//
// Sizes are raise-to totals in big blinds; "allin" may stand for a size in a situation line.
// Actions: fold, call, allin, raise <size>. Every class's frequencies in a situation must add up
// to 1. Lines starting with '#' and blank lines are ignored.

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/position.h"
#include "core/strategy/strategy_table.h"

namespace poker {

struct ChartError {
    int line = 0;  // 0: the file as a whole
    std::string message;
    friend bool operator==(const ChartError&, const ChartError&) = default;
};

struct ChartAction {
    std::string kind;  // fold, call, allin, raise
    double sizeBB = 0.0;  // raise only
    friend bool operator==(const ChartAction&, const ChartAction&) = default;
};

struct ChartSituation {
    Position hero;
    std::string kind;            // open, vs-open, vs-3bet, vs-4bet
    std::optional<Position> villain;
    std::vector<std::string> sizes;  // as written: "2.5", "allin"
    std::string historyKey;      // the format 2 history key, e.g. "UTG:open:2.5bb"
    int line = 0;
    // class -> action index -> frequency (classes with no frequency are absent)
    std::map<std::string, std::map<std::size_t, double>> hands;
    std::vector<ChartAction> actions;
};

struct Chart {
    std::string name;
    std::string source;
    bool solver = false;  // "kind solver"
    int players = 0;
    double stackBB = 0.0;
    std::vector<ChartSituation> situations;
};

struct ChartLoad {
    std::optional<Chart> chart;     // set only when there are no errors
    std::vector<ChartError> errors;  // every error found, by line
};

// Reads a chart and reports every error by line. `readFile` reads a range file named in a "from"
// line (a plain file name, in the chart's folder); without it, "from" lines are errors.
using ReadRangeFile = std::function<std::optional<std::string>(const std::string& fileName)>;
ChartLoad parseChart(std::string_view text, const ReadRangeFile& readFile = {});

// Range text: hands separated by commas or line breaks, with optional ":frequency" (classes,
// shorthand, or combos like AhKh, averaged into their class). Returns class -> frequency, or the error.
struct RangeParse {
    std::map<std::string, double> classes;
    std::string error;  // empty when it parsed
};
RangeParse parseRangeText(std::string_view text);

// The chart as a strategy table (format 2, source imported, or solver with "kind solver"; label:
// the chart's source). It answers at the chart's stack and deeper.
std::unique_ptr<StrategyTable> chartTable(const Chart& chart);

// The charts you supplied, together. A lookup uses the charts for the query's number of players
// whose stack is the nearest at or below the effective stack; the first of them with the spot
// answers. Below the smallest stack, no chart answers.
class ChartSet final : public StrategyTable {
public:
    ChartSet();
    // Adds a chart, or returns why not: a name already used, or a situation another chart for
    // the same players and stack already gives.
    std::optional<std::string> add(const Chart& chart);
    bool empty() const { return charts_.empty(); }
    std::size_t size() const { return charts_.size(); }

    const StrategyTableInfo& info() const override { return info_; }
    std::vector<SpotKey> spots() const override;
    std::optional<StrategyLookup> lookup(const SpotQuery& query) const override;

private:
    struct Entry {
        Chart chart;
        std::unique_ptr<StrategyTable> table;
    };
    std::vector<Entry> charts_;
    StrategyTableInfo info_;
};

// "file.chart:12: message" lines, for people.
std::string formatChartErrors(const std::string& fileName, const std::vector<ChartError>& errors);

}  // namespace poker
