#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace poker {

// Parses a non-negative decimal such as "1", "0.5", ".25" or "2.5". Written by hand so the
// result never depends on the C locale's decimal point (Qt sets the locale from the
// environment). The digits are read as one whole number and divided once ("0.75" is 75 / 100),
// so the result is correctly rounded. At most 15 digits; no sign, exponent or spaces.
inline std::optional<double> parseDecimal(std::string_view s) {
    std::uint64_t digits = 0;
    std::uint64_t scale = 1;
    int count = 0;
    bool point = false;
    for (const char c : s) {
        if (c == '.' && !point) {
            point = true;
        } else if (c >= '0' && c <= '9') {
            if (++count > 15) {
                return std::nullopt;
            }
            digits = digits * 10 + static_cast<std::uint64_t>(c - '0');
            if (point) {
                scale *= 10;
            }
        } else {
            return std::nullopt;
        }
    }
    if (count == 0) {
        return std::nullopt;
    }
    return static_cast<double>(digits) / static_cast<double>(scale);
}

}  // namespace poker
