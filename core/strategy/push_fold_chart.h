#pragma once

// A published heads-up push/fold Nash chart (data/reference/hu_push_fold_holdemresources.txt,
// cited in that file), used by the M11 solver check and the accuracy benchmark.

#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace poker {

constexpr int kHandClasses = 169;  // indexes as in allHandClasses()

// For each class, the stacks (big blinds, before posting) at which the published chart pushes
// or calls: closed intervals [low, high]; "20+" is [0, infinity).
struct PushFoldReference {
    std::string source;  // the citation lines from the file header
    std::array<std::vector<std::pair<double, double>>, kHandClasses> push, call;
};
PushFoldReference parsePushFoldReference(std::string_view text);  // throws std::runtime_error
bool inChart(const std::vector<std::pair<double, double>>& intervals, double stack);

}  // namespace poker
