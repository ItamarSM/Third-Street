#pragma once

// The accuracy benchmark (docs/accuracy_plan.md, part 6): a fixed set of spots, each with a
// reference answer and the source of that answer, run through the app's own advice.
//
// Spot file (data/benchmark/spots_v1.txt):
//
//   format poker-benchmark 1
//   source <id> <description: what the reference is and how strong it is>
//   spot <id>
//   category <name>
//   source <source id>
//   table <seats> <small blind> <big blind> <button seat> <hero seat> <stack> <stack> ...
//   events <command>; <command>; ...     the palette's command syntax (app/logic/event_text.h),
//                                         seats 1-based, e.g. "post 1 1; post 2 2; allin 1; hero Ah Ad"
//   answer <group>[:<frequency>] ...      groups: fold, checkcall, betraise
//   notcomparable <group> ...             optional: groups the reference's game does not contain
//                                         (an app answer in one of them is "not comparable", not a
//                                         disagreement; e.g. a limp against a push/fold chart)
//   note <text>                           optional, for people
//   group <text>                          optional, a finer breakdown in the report
//   end
//   generate pushfold-call <source id> <category> margin <bb> stacks <bb> <bb> ...
//   generate pushfold-push <source id> <category> margin <bb> stacks <bb> <bb> ...
//
// An answer without frequencies is a set of equally correct groups. With frequencies it is a
// reference mix. Agreement: the app's advised group is one the answer accepts (frequency at
// least ReviewSettings::mixMatchMin, the review's 10%). Top agreement: it is the answer's most
// frequent group (any of a set). A bet, raise or all-in that raises is "betraise"; a check, call
// or all-in that only calls is "checkcall".
//
// The generators read the heads-up push/fold reference (data/reference/...): for each listed
// stack and each class whose published threshold is at least `margin` big blinds away from it
// (so rounding and mixed hands do not decide), a heads-up spot at blinds 1/2:
//   pushfold-call: the big blind (hero) facing the small blind's all-in; answer call or fold.
//   pushfold-push: the small blind (hero) first to act; answer all-in or fold.

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "app/logic/advice_runner.h"
#include "app/logic/review.h"
#include "core/state/events.h"
#include "core/state/table_state.h"

namespace poker::app {

struct BenchmarkSpot {
    std::string id;
    std::string category;
    std::string source;
    TableState table;
    std::vector<Event> events;
    std::map<ActionGroup, double> answer;  // group -> frequency (a set: all equal)
    bool answerIsSet = false;
    std::set<ActionGroup> notComparable;   // groups the reference's game does not contain
    std::string note;
    std::string group;  // optional finer breakdown within the category ("8 bb" for generated spots; "group <text>" in a spot)
    int line = 0;       // where it was written or generated
};

struct BenchmarkSet {
    std::map<std::string, std::string> sources;  // id -> description
    std::vector<BenchmarkSpot> spots;
};

// Parses a spot file; `readFile` reads a path under data/ (for the generators' reference files).
// Throws std::runtime_error naming the file and line.
BenchmarkSet parseBenchmark(std::string_view text, const std::string& name,
                            const std::function<std::optional<std::string>(const std::string&)>& readFile);

struct SpotResult {
    const BenchmarkSpot* spot = nullptr;
    std::optional<ActionGroup> ours;  // nullopt: no advice (or an error)
    std::string ourText;              // "Raise to $5", or the error
    bool agreed = false;
    bool topAgreed = false;
    bool comparable = true;  // false: the app's answer is outside the reference's game
};

// Counts of comparable spots only. Spots whose answer the reference cannot judge are counted in
// `excluded`, and listed as their own "<category>:not-comparable" category row (notComparable set).
struct CategoryResult {
    std::string category;
    std::string source;  // the sources used in it, comma-separated
    int spots = 0;
    int agreed = 0;
    int topAgreed = 0;
    int excluded = 0;
    bool notComparable = false;
};

struct BenchmarkResult {
    std::vector<SpotResult> spots;
    std::vector<CategoryResult> categories;  // in order of first appearance
    std::vector<CategoryResult> groups;      // per category and group ("category / group"), for spots with a group
    int spotsTotal = 0;  // comparable spots
    int excludedTotal = 0;
    int agreedTotal = 0;
    int topAgreedTotal = 0;
    double seconds = 0.0;
};

// Runs every spot (or every `stride`-th, for quick checks) through computeAdvice with a seed
// fixed per spot id, so the result is reproducible.
BenchmarkResult runBenchmark(const BenchmarkSet& set, const AdviceData& data, const ReviewSettings& settings,
                             std::size_t stride = 1);

// The quick regression subset used by the tests: every spot of categories with at most
// kSmallCategory spots, and every kQuickStride-th spot of the larger ones.
constexpr int kSmallCategory = 50;
constexpr std::size_t kQuickStride = 7;
BenchmarkResult runQuickBenchmark(const BenchmarkSet& set, const AdviceData& data, const ReviewSettings& settings);

// "fold", "checkcall", "betraise".
std::string_view groupName(ActionGroup group) noexcept;

}  // namespace poker::app
