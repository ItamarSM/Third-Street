#pragma once

// Settings for the Study review verdicts (M10a), read from data/review/review_settings.txt.
// Display choices, not poker statistics.

#include <string>
#include <string_view>

namespace poker::app {

struct ReviewSettings {
    double mixMatchMin = 0.10;      // in the advice's mix at least this often counts as matching
    double sizeTolerance = 1.0 / 3;  // a matching bet or raise more than this share off the advised size is flagged

    // Throws std::runtime_error naming `name` and the line.
    static ReviewSettings parse(std::string_view text, const std::string& name);
};

}  // namespace poker::app
