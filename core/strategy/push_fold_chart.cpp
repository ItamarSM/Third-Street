#include "core/strategy/push_fold_chart.h"

#include <stdexcept>

#include "core/strategy/hand_class.h"
#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker {

namespace {

int classNumber(std::string_view name) {
    const auto& all = allHandClasses();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i] == name) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace

PushFoldReference parsePushFoldReference(std::string_view text) {
    PushFoldReference ref;
    std::array<bool, kHandClasses> havePush{}, haveCall{};
    bool format = false;
    std::size_t pos = 0;
    int lineNo = 0;
    const auto fail = [&](const std::string& m) { throw std::runtime_error("push/fold reference line " + std::to_string(lineNo) + ": " + m); };
    while (pos < text.size()) {
        const std::size_t end = std::min(text.find('\n', pos), text.size());
        const std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        ++lineNo;
        if (line.rfind("# Source:", 0) == 0 || line.rfind("# URL:", 0) == 0) ref.source += line.substr(2) + "\n";
        const auto words = splitWords(line);
        if (words.empty() || words[0].front() == '#') continue;
        if (!format) {
            if (words.size() != 3 || words[0] != "format" || words[1] != "hu-push-fold-reference" || words[2] != "1") {
                fail("expected 'format hu-push-fold-reference 1'");
            }
            format = true;
            continue;
        }
        if (words.size() < 3 || (words[0] != "push" && words[0] != "call")) fail("expected 'push|call <class> <stacks>'");
        const int cls = classNumber(words[1]);
        if (cls < 0) fail("unknown class '" + std::string(words[1]) + "'");
        auto& intervals = (words[0] == "push" ? ref.push : ref.call)[static_cast<std::size_t>(cls)];
        auto& seen = (words[0] == "push" ? havePush : haveCall)[static_cast<std::size_t>(cls)];
        if (seen) fail(std::string(words[1]) + " is given twice");
        seen = true;
        for (std::size_t w = 2; w < words.size(); ++w) {
            const std::string_view item = words[w];
            if (item == "20+") {
                intervals.push_back({0.0, std::numeric_limits<double>::infinity()});
                continue;
            }
            const auto parts = splitOn(item, '-');
            if (parts.size() == 1) {
                const auto v = parseDecimal(parts[0]);
                if (!v) fail("cannot read '" + std::string(item) + "'");
                intervals.push_back({0.0, *v});
            } else if (parts.size() == 2) {
                const auto lo = parseDecimal(parts[0]), hi = parseDecimal(parts[1]);
                if (!lo || !hi || *hi < *lo) fail("cannot read '" + std::string(item) + "'");
                intervals.push_back({*lo, *hi});
            } else {
                fail("cannot read '" + std::string(item) + "'");
            }
        }
    }
    for (int i = 0; i < kHandClasses; ++i) {
        if (!havePush[static_cast<std::size_t>(i)] || !haveCall[static_cast<std::size_t>(i)]) {
            throw std::runtime_error("push/fold reference: " + allHandClasses()[static_cast<std::size_t>(i)] + " is missing");
        }
    }
    return ref;
}

bool inChart(const std::vector<std::pair<double, double>>& intervals, double stack) {
    for (const auto& [lo, hi] : intervals) {
        if (stack >= lo - 1e-9 && stack <= hi + 1e-9) return true;
    }
    return false;
}

}  // namespace poker
