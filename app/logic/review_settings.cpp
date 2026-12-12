#include "app/logic/review_settings.h"

#include <stdexcept>

#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker::app {

ReviewSettings ReviewSettings::parse(std::string_view text, const std::string& name) {
    ReviewSettings s;
    bool format = false, mix = false, size = false;
    std::size_t pos = 0;
    int lineNo = 0;
    const auto fail = [&](const std::string& m) { throw std::runtime_error(name + ":" + std::to_string(lineNo) + ": " + m); };
    while (pos < text.size()) {
        const std::size_t end = std::min(text.find('\n', pos), text.size());
        const std::string line(text.substr(pos, end - pos));
        pos = end + 1;
        ++lineNo;
        const auto words = splitWords(line);
        if (words.empty() || words[0].front() == '#') continue;
        if (!format) {
            if (words.size() != 3 || words[0] != "format" || words[1] != "review-settings" || words[2] != "1") {
                fail("expected 'format review-settings 1'");
            }
            format = true;
            continue;
        }
        if (words.size() != 2) fail("expected '<setting> <value>'");
        const auto v = parseDecimal(words[1]);
        if (!v || *v < 0.0 || *v > 1.0) fail("'" + std::string(words[1]) + "' must be a share from 0 to 1");
        if (words[0] == "mix_match_min") {
            s.mixMatchMin = *v;
            mix = true;
        } else if (words[0] == "size_tolerance") {
            s.sizeTolerance = *v;
            size = true;
        } else {
            fail("unknown setting '" + std::string(words[0]) + "'");
        }
    }
    lineNo = 0;
    if (!format) fail("the file has no 'format' line");
    if (!mix || !size) fail("both mix_match_min and size_tolerance must be set");
    return s;
}

}  // namespace poker::app
