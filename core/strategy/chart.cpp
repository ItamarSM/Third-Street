#include "core/strategy/chart.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

#include "core/cards/card.h"
#include "core/strategy/hand_class.h"
#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker {

namespace {

constexpr double kTolerance = 1e-6;
const std::string kRanks = "23456789TJQKA";

int rankOf(char c) {
    const auto p = kRanks.find(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    return p == std::string::npos ? -1 : static_cast<int>(p);
}

std::string pairName(int r) { return std::string(2, kRanks[static_cast<std::size_t>(r)]); }
std::string twoName(int hi, int lo, char suffix) {
    return std::string{kRanks[static_cast<std::size_t>(hi)], kRanks[static_cast<std::size_t>(lo)], suffix};
}

std::string trim(std::string_view s) {
    const auto b = s.find_first_not_of(" \t\r");
    if (b == std::string_view::npos) return {};
    const auto e = s.find_last_not_of(" \t\r");
    return std::string(s.substr(b, e - b + 1));
}

// One hand: "AA", "AKs", "AKo", "AK" (both), as {high, low, kind}, kind 'p', 's', 'o' or 'b'.
struct Hand {
    int hi = -1, lo = -1;
    char kind = 0;
};

std::optional<Hand> parseHand(std::string_view t) {
    if (t.size() < 2 || t.size() > 3) return std::nullopt;
    const int a = rankOf(t[0]), b = rankOf(t[1]);
    if (a < 0 || b < 0) return std::nullopt;
    if (a == b) {
        if (t.size() != 2) return std::nullopt;
        return Hand{a, b, 'p'};
    }
    if (a < b) return std::nullopt;  // the higher rank comes first
    if (t.size() == 2) return Hand{a, b, 'b'};
    const char s = static_cast<char>(std::tolower(static_cast<unsigned char>(t[2])));
    if (s != 's' && s != 'o') return std::nullopt;
    return Hand{a, b, s};
}

void addClasses(std::vector<std::string>& out, int hi, int lo, char kind) {
    if (kind == 'p') {
        out.push_back(pairName(hi));
        return;
    }
    if (kind == 's' || kind == 'b') out.push_back(twoName(hi, lo, 's'));
    if (kind == 'o' || kind == 'b') out.push_back(twoName(hi, lo, 'o'));
}

// A hand expression without frequency: a class, "22+", "A2s+", "KTo-K8o", "QQ-99".
std::optional<std::vector<std::string>> expand(std::string_view t, std::string& error) {
    std::vector<std::string> out;
    if (!t.empty() && t.back() == '+') {
        const auto h = parseHand(t.substr(0, t.size() - 1));
        if (!h) return std::nullopt;
        if (h->kind == 'p') {
            for (int r = h->hi; r < 13; ++r) addClasses(out, r, r, 'p');
        } else {
            for (int lo = h->lo; lo < h->hi; ++lo) addClasses(out, h->hi, lo, h->kind);
        }
        return out;
    }
    const auto dash = t.find('-');
    if (dash != std::string_view::npos) {
        const auto a = parseHand(t.substr(0, dash)), b = parseHand(t.substr(dash + 1));
        if (!a || !b) return std::nullopt;
        if (a->kind != b->kind) {
            error = "both ends of '" + std::string(t) + "' must be the same kind of hand";
            return std::nullopt;
        }
        if (a->kind == 'p') {
            for (int r = std::min(a->hi, b->hi); r <= std::max(a->hi, b->hi); ++r) addClasses(out, r, r, 'p');
            return out;
        }
        if (a->hi != b->hi) {
            error = "both ends of '" + std::string(t) + "' must share the first card, like KTo-K8o";
            return std::nullopt;
        }
        for (int lo = std::min(a->lo, b->lo); lo <= std::max(a->lo, b->lo); ++lo) addClasses(out, a->hi, lo, a->kind);
        return out;
    }
    const auto h = parseHand(t);
    if (!h) return std::nullopt;
    addClasses(out, h->hi, h->lo, h->kind);
    return out;
}

// Preflop order of action: UTG first, BB last (heads-up: the button, then the big blind).
int actionOrder(Position p) {
    switch (p) {
        case Position::UTG: return 0;
        case Position::UTG1: return 1;
        case Position::UTG2: return 2;
        case Position::LJ: return 3;
        case Position::HJ: return 4;
        case Position::CO: return 5;
        case Position::BTN: return 6;
        case Position::SB: return 7;
        case Position::BB: return 8;
    }
    return 9;
}

// One history item in the strategy table's form: "UTG:open:2.5bb", or "UTG:allin" for an all-in.
std::string item(const std::string& position, const std::string& label, const std::string& size) {
    return size == "allin" ? position + ":allin" : position + ":" + label + ":" + size + "bb";
}

class ChartParser {
public:
    ChartParser(std::string_view text, const ReadRangeFile& read) : text_(text), read_(read) {}

    ChartLoad run() {
        std::size_t pos = 0;
        while (pos < text_.size()) {
            const std::size_t end = std::min(text_.find('\n', pos), text_.size());
            const std::string line = trim(text_.substr(pos, end - pos));
            pos = end + 1;
            ++lineNo_;
            if (line.empty() || line[0] == '#') continue;
            handle(line);
        }
        finishSituation();
        if (!format_) error(0, "the file has no 'format poker-chart 1' line");
        if (format_) {
            if (chart_.name.empty()) error(0, "the header has no 'name'");
            if (chart_.source.empty()) error(0, "the header has no 'source' (your label for this chart)");
            if (chart_.players == 0) error(0, "the header has no 'players'");
            if (chart_.stackBB <= 0.0) error(0, "the header has no 'stack'");
            if (chart_.situations.empty() && !sawSituation_) error(0, "the chart has no situations");
            if (chart_.name.find("placeholder") != std::string::npos || chart_.name.find("approximate") != std::string::npos) {
                error(0, "the name '" + chart_.name + "' is reserved: names with 'placeholder' or 'approximate' are the app's own tables");
            }
            const bool samples = chart_.name.find("sample") != std::string::npos || chart_.name.find("placeholder") != std::string::npos;
            if (chart_.solver && samples) error(0, "a chart named '" + chart_.name + "' cannot be kind solver");
        }
        ChartLoad out;
        out.errors = std::move(errors_);
        std::stable_sort(out.errors.begin(), out.errors.end(), [](const ChartError& a, const ChartError& b) { return a.line < b.line; });
        if (out.errors.empty()) out.chart = std::move(chart_);
        return out;
    }

private:
    void error(int line, std::string message) { errors_.push_back({line, std::move(message)}); }

    void handle(const std::string& line) {
        const auto space = line.find(' ');
        const std::string key = line.substr(0, space);
        const std::string rest = space == std::string::npos ? "" : trim(std::string_view(line).substr(space + 1));
        if (!format_) {
            if (line != "format poker-chart 1") {
                error(lineNo_, "the first line must be 'format poker-chart 1'");
                format_ = true;  // keep checking the rest
                return;
            }
            format_ = true;
            return;
        }
        if (key == "name" || key == "source" || key == "kind" || key == "players" || key == "stack") return header(key, rest);
        if (key == "situation") return startSituation(rest);
        if (key == "fold" || key == "call" || key == "allin" || key == "raise") return action(key, rest);
        if (key == "check") return error(lineNo_, "check is not possible in these situations (open, vs-open, vs-3bet, vs-4bet)");
        error(lineNo_, "unknown keyword '" + key + "'");
    }

    void header(const std::string& key, const std::string& rest) {
        if (sawSituation_) return error(lineNo_, "'" + key + "' must come before the first situation");
        if (!seen_.insert(key).second) return error(lineNo_, "'" + key + "' is given twice");
        if (rest.empty()) return error(lineNo_, "'" + key + "' needs a value");
        if (key == "name") {
            if (rest.find(' ') != std::string::npos) return error(lineNo_, "the name is one word");
            chart_.name = rest;
        } else if (key == "source") {
            chart_.source = rest;
        } else if (key == "kind") {
            if (rest == "imported") chart_.solver = false;
            else if (rest == "solver") chart_.solver = true;
            else error(lineNo_, "kind is 'imported' or 'solver'");
        } else if (key == "players") {
            const auto v = parseInt(rest);
            if (!v || *v < 2 || *v > 9) return error(lineNo_, "players must be 2 to 9");
            chart_.players = static_cast<int>(*v);
        } else if (key == "stack") {
            const auto v = parseDecimal(rest);
            if (!v || *v <= 0.0) return error(lineNo_, "the stack is a number of big blinds above 0");
            chart_.stackBB = *v;
        }
    }

    bool validPosition(Position p) const {
        const auto labels = positionLabels(chart_.players);
        return std::find(labels.begin(), labels.end(), p) != labels.end();
    }

    void startSituation(const std::string& rest) {
        finishSituation();
        sawSituation_ = true;
        if (chart_.players == 0) return error(lineNo_, "'players' must come before the first situation");
        const auto w = splitWords(rest);
        ChartSituation s;
        s.line = lineNo_;
        const auto fail = [&](const std::string& m) { error(lineNo_, m); };
        if (w.size() < 2) return fail("a situation is: situation <position> open | vs-open <opener> <size> | vs-3bet <3-bettor> <open> <3-bet> | vs-4bet <4-bettor> <open> <3-bet> <4-bet>");
        const auto hero = parsePosition(w[0]);
        if (!hero) return fail("unknown position '" + std::string(w[0]) + "'");
        if (!validPosition(*hero)) return fail(std::string(w[0]) + " does not exist with " + std::to_string(chart_.players) + " players");
        s.hero = *hero;
        s.kind = std::string(w[1]);
        const std::size_t sizes = s.kind == "open" ? 0 : s.kind == "vs-open" ? 1 : s.kind == "vs-3bet" ? 2 : s.kind == "vs-4bet" ? 3 : 99;
        if (sizes == 99) return fail("unknown situation '" + s.kind + "' (open, vs-open, vs-3bet, vs-4bet)");
        if (w.size() != 2 + (sizes > 0 ? 1 + sizes : 0)) {
            return fail("'" + s.kind + "' takes " + (sizes == 0 ? std::string("nothing more") : "a position and " + std::to_string(sizes) + (sizes == 1 ? " size" : " sizes")));
        }
        if (sizes > 0) {
            const auto villain = parsePosition(w[2]);
            if (!villain) return fail("unknown position '" + std::string(w[2]) + "'");
            if (!validPosition(*villain)) return fail(std::string(w[2]) + " does not exist with " + std::to_string(chart_.players) + " players");
            if (*villain == s.hero) return fail("hero and the other player are the same position");
            s.villain = villain;
            double previous = 1.0;  // the big blind
            for (std::size_t k = 0; k < sizes; ++k) {
                const std::string size(w[3 + k]);
                if (size != "allin") {
                    const auto v = parseDecimal(size);
                    if (!v || *v <= previous) return fail("size '" + size + "' must be a number of big blinds above " + formatNumber(previous));
                    if (chart_.stackBB > 0.0 && *v >= chart_.stackBB) return fail("size '" + size + "' is the whole stack or more: write allin");
                    previous = *v;
                } else if (k + 1 < sizes) {
                    return fail("only the last size can be 'allin'");
                }
                s.sizes.push_back(size);
            }
        }
        const std::string H(toString(s.hero));
        if (s.kind == "open") {
            if (s.hero == Position::BB) return fail("the big blind cannot open: everyone has folded to it");
            s.historyKey = "-";
        } else {
            const std::string V(toString(*s.villain));
            const bool villainFirst = actionOrder(*s.villain) < actionOrder(s.hero);
            if (s.kind == "vs-open") {
                if (!villainFirst) return fail(V + " acts after " + H + ": it cannot have opened before " + H + " acted");
                s.historyKey = item(V, "open", s.sizes[0]);
            } else if (s.kind == "vs-3bet") {
                if (villainFirst) return fail(V + " acts before " + H + ": it cannot 3-bet " + H + "'s open");
                s.historyKey = item(H, "open", s.sizes[0]) + " " + item(V, "3bet", s.sizes[1]);
            } else {
                if (!villainFirst) return fail(V + " acts after " + H + ": it cannot have opened before " + H + " 3-bet");
                s.historyKey = item(V, "open", s.sizes[0]) + " " + item(H, "3bet", s.sizes[1]) + " " + item(V, "4bet", s.sizes[2]);
            }
        }
        for (const ChartSituation& other : chart_.situations) {
            if (other.hero == s.hero && other.historyKey == s.historyKey) {
                return fail("this situation is already given at line " + std::to_string(other.line));
            }
        }
        current_ = std::move(s);
    }

    static std::string formatNumber(double v) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%g", v);
        return buf;
    }

    // The bet hero faces in a situation, in big blinds (an all-in: unknown, so any raise is all-in).
    std::optional<double> facing() const {
        if (current_->kind == "open") return 1.0;
        const std::string& last = current_->sizes.back();
        if (last == "allin") return std::nullopt;
        return parseDecimal(last);
    }

    void action(const std::string& kind, const std::string& rest) {
        if (!current_) return error(lineNo_, "an action line must follow a 'situation' line");
        ChartSituation& s = *current_;
        ChartAction a{kind, 0.0};
        std::string hands = rest;
        if (kind == "raise") {
            const auto space = rest.find(' ');
            const auto size = parseDecimal(std::string_view(rest).substr(0, space));
            if (!size) return error(lineNo_, "a raise is: raise <size in big blinds> <hands>");
            const auto bet = facing();
            if (!bet) return error(lineNo_, "facing an all-in there is no raise; use call or fold");
            if (*size <= *bet) return error(lineNo_, "a raise to " + formatNumber(*size) + " bb must be above the " + formatNumber(*bet) + " bb faced");
            if (*size >= chart_.stackBB) return error(lineNo_, "a raise to " + formatNumber(*size) + " bb is the whole stack or more: write allin");
            a.sizeBB = *size;
            hands = space == std::string::npos ? "" : trim(std::string_view(rest).substr(space + 1));
        }
        if (kind == "allin" && s.kind != "open" && s.sizes.back() == "allin") {
            return error(lineNo_, "facing an all-in, going all-in is a call; write call");
        }
        if (hands.empty()) return error(lineNo_, "no hands given");
        std::size_t index = s.actions.size();
        for (std::size_t i = 0; i < s.actions.size(); ++i) {
            if (s.actions[i] == a) index = i;
        }
        if (index == s.actions.size()) s.actions.push_back(a);

        std::map<std::string, double> add;
        if (hands.rfind("from ", 0) == 0) {
            const std::string file = trim(std::string_view(hands).substr(5));
            if (file.empty() || file.find('/') != std::string::npos || file.find('\\') != std::string::npos || file.find("..") != std::string::npos) {
                return error(lineNo_, "'from' takes a file name in the chart's folder, like utg_open.txt");
            }
            if (!read_) return error(lineNo_, "range files cannot be read here");
            const auto text = read_(file);
            if (!text) return error(lineNo_, "cannot read the range file '" + file + "'");
            const RangeParse r = parseRangeText(*text);
            if (!r.error.empty()) return error(lineNo_, file + ": " + r.error);
            add = r.classes;
        } else if (hands == "rest") {
            for (const std::string& cls : allHandClasses()) {
                double sum = 0.0;
                if (const auto it = s.hands.find(cls); it != s.hands.end()) {
                    for (const auto& [_, f] : it->second) sum += f;
                }
                if (sum < 1.0 - kTolerance) add[cls] = 1.0 - sum;
            }
        } else {
            const RangeParse r = parseRangeText(hands);
            if (!r.error.empty()) return error(lineNo_, r.error);
            add = r.classes;
        }
        for (const auto& [cls, f] : add) {
            auto& perAction = s.hands[cls];
            if (perAction.count(index) && hands != "rest") {
                error(lineNo_, cls + " is given twice for this action");
                continue;
            }
            perAction[index] += f;
            double sum = 0.0;
            for (const auto& [_, x] : perAction) sum += x;
            if (sum > 1.0 + kTolerance) error(lineNo_, cls + " now adds up to " + formatNumber(sum) + ", more than 1");
        }
    }

    void finishSituation() {
        if (!current_) return;
        ChartSituation& s = *current_;
        std::vector<std::string> missing, partial;
        for (const std::string& cls : allHandClasses()) {
            double sum = 0.0;
            if (const auto it = s.hands.find(cls); it != s.hands.end()) {
                for (const auto& [_, f] : it->second) sum += f;
            }
            if (sum < kTolerance) missing.push_back(cls);
            else if (std::abs(sum - 1.0) > kTolerance && sum < 1.0) partial.push_back(cls + " (" + formatNumber(sum) + ")");
        }
        const auto list = [](const std::vector<std::string>& v) {
            std::string out;
            for (std::size_t i = 0; i < v.size() && i < 12; ++i) out += (i ? ", " : "") + v[i];
            if (v.size() > 12) out += " and " + std::to_string(v.size() - 12) + " more";
            return out;
        };
        if (!missing.empty()) {
            error(s.line, "this situation leaves " + std::to_string(missing.size()) + " hand classes without an action: " + list(missing) +
                              " (add them, or end with 'fold rest')");
        }
        if (!partial.empty()) error(s.line, "these classes add up to less than 1: " + list(partial));
        if (s.actions.empty()) error(s.line, "this situation has no actions");
        chart_.situations.push_back(std::move(s));
        current_.reset();
    }

    std::string_view text_;
    const ReadRangeFile& read_;
    int lineNo_ = 0;
    bool format_ = false;
    bool sawSituation_ = false;
    std::set<std::string> seen_;
    Chart chart_;
    std::optional<ChartSituation> current_;
    std::vector<ChartError> errors_;
};

}  // namespace

namespace {

// A combo like "AhKh": its class, or nullopt.
std::optional<std::string> comboClass(std::string_view t) {
    if (t.size() != 4) return std::nullopt;
    const auto a = parseCard(t.substr(0, 2)), b = parseCard(t.substr(2, 2));
    if (!a || !b || *a == *b) return std::nullopt;
    return handClass(*a, *b);
}

int combosIn(const std::string& cls) { return cls.size() == 2 ? 6 : cls[2] == 's' ? 4 : 12; }

}  // namespace

RangeParse parseRangeText(std::string_view input) {
    RangeParse out;
    // Line breaks separate hands like commas; lines starting with '#' are skipped.
    std::string text;
    {
        std::size_t p = 0;
        while (p < input.size()) {
            const std::size_t e = std::min(input.find('\n', p), input.size());
            const std::string line = trim(input.substr(p, e - p));
            p = e + 1;
            if (line.empty() || line[0] == '#') continue;
            if (!text.empty() && text.back() != ',' && line.front() != ',') text += ',';
            text += line;
        }
    }
    std::map<std::string, double> comboSum;  // class -> sum of its combos' frequencies
    std::set<std::string> seenCombos;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t end = std::min(text.find(',', pos), text.size());
        const std::string item = trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (item.empty()) {
            if (end < text.size()) {
                out.error = "an empty item between commas";
                return out;
            }
            continue;
        }
        const auto colon = item.find(':');
        const std::string hand = item.substr(0, colon);
        double f = 1.0;
        if (colon != std::string::npos) {
            const auto v = parseDecimal(std::string_view(item).substr(colon + 1));
            if (!v || *v < 0.0 || *v > 1.0) {
                out.error = "the frequency in '" + item + "' must be from 0 to 1";
                return out;
            }
            f = *v;
        }
        if (const auto cls = comboClass(hand)) {
            const auto a = parseCard(std::string_view(hand).substr(0, 2)), b = parseCard(std::string_view(hand).substr(2, 2));
            const std::string key = a->index() < b->index() ? toString(*a) + toString(*b) : toString(*b) + toString(*a);
            if (!seenCombos.insert(key).second) {
                out.error = hand + " is listed twice";
                return out;
            }
            comboSum[*cls] += f;
            continue;
        }
        std::string why;
        const auto classes = expand(hand, why);
        if (!classes) {
            out.error = why.empty() ? "'" + hand + "' is not a hand like AKs, AKo, AK, 77, 22+, A2s+ or KTo-K8o" : why;
            return out;
        }
        for (const std::string& cls : *classes) {
            if (out.classes.count(cls)) {
                out.error = cls + " is listed twice";
                return out;
            }
            if (f > 0.0) out.classes[cls] = f;
        }
    }
    for (const auto& [cls, sum] : comboSum) {
        if (out.classes.count(cls)) {
            out.error = cls + " is given both as a class and as single combos";
            return out;
        }
        if (sum > 0.0) out.classes[cls] = sum / combosIn(cls);
    }
    return out;
}

ChartLoad parseChart(std::string_view text, const ReadRangeFile& readFile) { return ChartParser(text, readFile).run(); }

namespace {

// Frequencies for the strategy table: plain decimals with 9 places (its reader takes no exponents,
// and its 1e-6 tolerance on sums absorbs the rounding).
std::string number(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.9f", v);
    std::string s = buf;
    while (s.size() > 1 && s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}

std::string shortNumber(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

}  // namespace

std::unique_ptr<StrategyTable> chartTable(const Chart& chart) {
    std::string text = "format poker-strategy 2\nname " + chart.name + "\nversion 1\nsource " +
                       (chart.solver ? "solver" : "imported") + "\nlabel " + chart.source + "\n";
    const std::string bucket = shortNumber(chart.stackBB) + "+";
    text += "buckets 0-" + shortNumber(chart.stackBB) + " " + bucket + "\n";
    for (const ChartSituation& s : chart.situations) {
        text += "spot " + std::to_string(chart.players) + " " + std::string(toString(s.hero)) + " " + bucket + " " + s.historyKey + "\n";
        for (const auto& [cls, perAction] : s.hands) {
            text += cls;
            for (const auto& [index, f] : perAction) {
                if (f <= 0.0) continue;
                const ChartAction& a = s.actions[index];
                text += " " + (a.kind == "raise" ? "raise:" + shortNumber(a.sizeBB) + "bb" : a.kind) + ":" + number(f);
            }
            text += "\n";
        }
    }
    return parseTextStrategyTable(text, chart.name);
}

ChartSet::ChartSet() {
    info_.name = "imported_charts";
    info_.version = 1;
    info_.source = StrategySource::Imported;
    info_.label = "your charts";
}

std::optional<std::string> ChartSet::add(const Chart& chart) {
    for (const Entry& e : charts_) {
        if (e.chart.name == chart.name) return "a chart named '" + chart.name + "' is already loaded";
        if (e.chart.players != chart.players || e.chart.stackBB != chart.stackBB) continue;
        for (const ChartSituation& a : chart.situations) {
            for (const ChartSituation& b : e.chart.situations) {
                if (a.hero == b.hero && a.historyKey == b.historyKey) {
                    return "line " + std::to_string(a.line) + ": this situation is already given by chart '" + e.chart.name +
                           "' (same players and stack)";
                }
            }
        }
    }
    charts_.push_back({chart, chartTable(chart)});
    return std::nullopt;
}

std::vector<SpotKey> ChartSet::spots() const {
    std::vector<SpotKey> out;
    for (const Entry& e : charts_) {
        for (const SpotKey& k : e.table->spots()) out.push_back(k);
    }
    return out;
}

std::optional<StrategyLookup> ChartSet::lookup(const SpotQuery& q) const {
    double best = -1.0;
    for (const Entry& e : charts_) {
        if (e.chart.players == q.players && e.chart.stackBB <= q.effectiveStackBB + 1e-9) best = std::max(best, e.chart.stackBB);
    }
    if (best < 0.0) return std::nullopt;
    for (const Entry& e : charts_) {
        if (e.chart.players != q.players || e.chart.stackBB != best) continue;
        if (auto r = e.table->lookup(q)) return r;
    }
    return std::nullopt;
}

std::string formatChartErrors(const std::string& fileName, const std::vector<ChartError>& errors) {
    std::string out;
    for (const ChartError& e : errors) {
        out += fileName + (e.line > 0 ? ":" + std::to_string(e.line) : std::string()) + ": " + e.message + "\n";
    }
    return out;
}

}  // namespace poker
