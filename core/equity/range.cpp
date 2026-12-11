#include "core/equity/range.h"

#include <cstdint>
#include <vector>

namespace poker {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const char x = (a[i] >= 'A' && a[i] <= 'Z') ? static_cast<char>(a[i] - 'A' + 'a') : a[i];
        if (x != b[i]) {
            return false;
        }
    }
    return true;
}

// A weight written as digits with an optional decimal part, e.g. "1", "0.5", ".25". Parsed by
// hand so the result never depends on the C locale's decimal point. The digits are read as
// one whole number and divided once (".75" is 75 / 100), so the result is correctly rounded.
std::optional<double> parseWeight(std::string_view s) {
    std::uint64_t digitsValue = 0;
    std::uint64_t scale = 1;
    int count = 0;
    bool point = false;
    for (const char c : s) {
        if (c == '.' && !point) {
            point = true;
        } else if (c >= '0' && c <= '9') {
            if (++count > 15) {
                return std::nullopt;  // more precision than a weight needs
            }
            digitsValue = digitsValue * 10 + static_cast<std::uint64_t>(c - '0');
            if (point) {
                scale *= 10;
            }
        } else {
            return std::nullopt;
        }
    }
    if (count == 0 || digitsValue > scale) {
        return std::nullopt;  // no digits, or above 1
    }
    return static_cast<double>(digitsValue) / static_cast<double>(scale);
}

enum class Suitedness { Any, Suited, Offsuit };

// One hand class such as "AKs", "QQ", "T9".
struct HandClass {
    int high;  // rank values 0..12
    int low;
    Suitedness suited = Suitedness::Any;
};

std::optional<HandClass> parseClass(std::string_view s) {
    if (s.size() < 2 || s.size() > 3) {
        return std::nullopt;
    }
    const auto a = parseRank(s[0]);
    const auto b = parseRank(s[1]);
    if (!a || !b) {
        return std::nullopt;
    }
    HandClass c{static_cast<int>(*a), static_cast<int>(*b)};
    if (c.high < c.low) {
        std::swap(c.high, c.low);
    }
    if (s.size() == 3) {
        const char x = s[2];
        if (x == 's' || x == 'S') {
            c.suited = Suitedness::Suited;
        } else if (x == 'o' || x == 'O') {
            c.suited = Suitedness::Offsuit;
        } else {
            return std::nullopt;
        }
        if (c.high == c.low) {
            return std::nullopt;  // a pair is neither suited nor offsuit
        }
    }
    return c;
}

std::vector<int> combosOf(const HandClass& c) {
    std::vector<int> out;
    for (int s1 = 0; s1 < kSuitCount; ++s1) {
        for (int s2 = 0; s2 < kSuitCount; ++s2) {
            if (c.high == c.low && s2 <= s1) {
                continue;  // each pair combo once
            }
            const bool suited = s1 == s2;
            if ((c.suited == Suitedness::Suited && !suited) ||
                (c.suited == Suitedness::Offsuit && suited)) {
                continue;
            }
            if (c.high != c.low || s1 != s2) {
                const Card a(static_cast<Rank>(c.high), static_cast<Suit>(s1));
                const Card b(static_cast<Rank>(c.low), static_cast<Suit>(s2));
                out.push_back(comboIndex(a, b));
            }
        }
    }
    return out;
}

// The combos an item stands for, or an error message.
std::optional<std::vector<int>> combosOfItem(std::string_view item, std::string& error) {
    if (equalsIgnoreCase(item, "random")) {
        std::vector<int> all(kComboCount);
        for (int i = 0; i < kComboCount; ++i) {
            all[static_cast<std::size_t>(i)] = i;
        }
        return all;
    }
    // One exact combo: rank suit rank suit.
    if (item.size() == 4 && item.back() != '+') {
        const auto a = parseCard(item.substr(0, 2));
        const auto b = parseCard(item.substr(2, 2));
        if (a && b) {
            if (*a == *b) {
                error = "'" + std::string(item) + "' uses the same card twice";
                return std::nullopt;
            }
            return std::vector<int>{comboIndex(*a, *b)};
        }
    }
    const auto dash = item.find('-');
    if (dash != std::string_view::npos) {
        const auto from = parseClass(item.substr(0, dash));
        const auto to = parseClass(item.substr(dash + 1));
        if (!from || !to) {
            error = "'" + std::string(item) + "' is not a valid span";
            return std::nullopt;
        }
        std::vector<int> out;
        const bool pairs = from->high == from->low && to->high == to->low;
        if (pairs) {
            const int lo = std::min(from->high, to->high);
            const int hi = std::max(from->high, to->high);
            for (int r = lo; r <= hi; ++r) {
                const auto c = combosOf({r, r});
                out.insert(out.end(), c.begin(), c.end());
            }
            return out;
        }
        if (from->high != to->high || from->suited != to->suited || from->high == from->low ||
            to->high == to->low) {
            error = "'" + std::string(item) +
                    "': a span needs two pairs, or the same top card and suitedness";
            return std::nullopt;
        }
        const int lo = std::min(from->low, to->low);
        const int hi = std::max(from->low, to->low);
        for (int k = lo; k <= hi; ++k) {
            const auto c = combosOf({from->high, k, from->suited});
            out.insert(out.end(), c.begin(), c.end());
        }
        return out;
    }
    const bool plus = !item.empty() && item.back() == '+';
    const auto c = parseClass(plus ? item.substr(0, item.size() - 1) : item);
    if (!c) {
        error = "'" + std::string(item) + "' is not a hand, a combo or 'random'";
        return std::nullopt;
    }
    if (!plus) {
        return combosOf(*c);
    }
    std::vector<int> out;
    if (c->high == c->low) {
        for (int r = c->high; r < kRankCount; ++r) {
            const auto more = combosOf({r, r});
            out.insert(out.end(), more.begin(), more.end());
        }
    } else {
        for (int k = c->low; k < c->high; ++k) {
            const auto more = combosOf({c->high, k, c->suited});
            out.insert(out.end(), more.begin(), more.end());
        }
    }
    return out;
}

}  // namespace

Range Range::random() {
    Range r;
    r.weights_.fill(1.0);
    return r;
}

Range Range::single(Card a, Card b) {
    Range r;
    if (a != b) {
        r.setWeight(comboIndex(a, b), 1.0);
    }
    return r;
}

RangeParseResult Range::parse(std::string_view text) {
    if (trim(text).empty()) {
        return {std::nullopt, "the range text is empty"};
    }
    Range range;
    bool any = false;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find(',', start), text.size());
        const std::string_view token = trim(text.substr(start, end - start));
        start = end + 1;
        if (token.empty()) {
            if (end == text.size() && any) {
                break;  // allow a trailing comma
            }
            return {std::nullopt, "empty item in range"};
        }
        std::string_view item = token;
        double weight = 1.0;
        const auto colon = token.find(':');
        if (colon != std::string_view::npos) {
            item = trim(token.substr(0, colon));
            const auto w = parseWeight(trim(token.substr(colon + 1)));
            if (!w) {
                return {std::nullopt, "'" + std::string(token) + "': the weight must be a number from 0 to 1"};
            }
            weight = *w;
        }
        std::string error;
        const auto combos = combosOfItem(item, error);
        if (!combos) {
            return {std::nullopt, error};
        }
        for (const int c : *combos) {
            range.setWeight(c, weight);
        }
        any = true;
    }
    return {range, {}};
}

void Range::removeCards(CardSet cards) {
    for (int i = 0; i < kComboCount; ++i) {
        if (!(comboCards(i) & cards).empty()) {
            weights_[static_cast<std::size_t>(i)] = 0.0;
        }
    }
}

Range Range::without(CardSet cards) const {
    Range r = *this;
    r.removeCards(cards);
    return r;
}

int Range::comboCount() const {
    int n = 0;
    for (const double w : weights_) {
        n += w > 0.0 ? 1 : 0;
    }
    return n;
}

double Range::totalWeight() const {
    double total = 0.0;
    for (const double w : weights_) {
        total += w;
    }
    return total;
}

}  // namespace poker
