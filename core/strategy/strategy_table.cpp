#include "core/strategy/strategy_table.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>

#include "core/strategy/hand_class.h"
#include "core/util/decimal.h"

namespace poker {

namespace {

constexpr int kTextFormatVersion = 1;
constexpr double kFrequencyTolerance = 1e-6;

std::vector<std::string_view> splitWords(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
        if (i > start) out.push_back(line.substr(start, i - start));
    }
    return out;
}

std::vector<std::string_view> splitOn(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = s.find(sep, start);
        out.push_back(s.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return out;
}

std::optional<int> parseInt(std::string_view s) {
    if (s.empty() || s.size() > 9) return std::nullopt;
    int v = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return std::nullopt;
        v = v * 10 + (c - '0');
    }
    return v;
}

using Entry = std::vector<ActionFrequency>;

struct Spot {
    std::map<std::string, Entry> hands;
    std::optional<Entry> otherwise;  // the "*" line
};

class TextStrategyTable final : public StrategyTable {
public:
    StrategyTableInfo info_;
    std::map<SpotKey, Spot> spots_;

    const StrategyTableInfo& info() const override { return info_; }

    std::vector<SpotKey> spots() const override {
        std::vector<SpotKey> out;
        for (const auto& [key, spot] : spots_) out.push_back(key);
        return out;
    }

    std::optional<StrategyLookup> lookup(const SpotQuery& q) const override {
        const auto bucket = bucketFor(info_, q.effectiveStackBB);
        if (!bucket) return std::nullopt;
        const SpotKey key{q.players, q.position, *bucket, q.history};
        const auto spot = spots_.find(key);
        if (spot == spots_.end()) return std::nullopt;
        const std::string cls = handClass(q.hero[0], q.hero[1]);
        const auto hand = spot->second.hands.find(cls);
        const Entry* entry = hand != spot->second.hands.end() ? &hand->second
                             : spot->second.otherwise   ? &*spot->second.otherwise
                                                        : nullptr;
        if (!entry) return std::nullopt;
        return StrategyLookup{*entry, info_.source, info_.name, info_.version, key, cls};
    }
};

class Parser {
public:
    Parser(std::string_view text, std::string sourceName)
        : text_(text), name_(std::move(sourceName)), table_(std::make_unique<TextStrategyTable>()) {}

    std::unique_ptr<StrategyTable> run() {
        std::size_t pos = 0;
        while (pos <= text_.size()) {
            const std::size_t end = std::min(text_.find('\n', pos), text_.size());
            std::string_view line = text_.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            ++lineNo_;
            if (lineNo_ == 1) firstLine_ = line;
            pos = end + 1;
            handleLine(line);
        }
        if (!format_) fail(0, "the file has no 'format' line");
        requireHeader(0);
        if (table_->spots_.empty()) fail(0, "the table has no spots");
        finishSpot();
        return std::move(table_);
    }

private:
    [[noreturn]] void fail(int line, const std::string& message) const {
        throw StrategyLoadError(name_ + (line > 0 ? ":" + std::to_string(line) : std::string()) +
                                ": " + message);
    }

    void handleLine(std::string_view line) {
        const auto words = splitWords(line);
        if (words.empty() || words[0].front() == '#') return;
        const std::string_view head = words[0];
        if (!format_) {
            if (head != "format") fail(lineNo_, "the first setting must be 'format'");
            if (words.size() != 3 || words[1] != "poker-strategy") {
                fail(lineNo_, "this is not a poker-strategy text table");
            }
            const auto v = parseInt(words[2]);
            if (!v) fail(lineNo_, "the format version must be a whole number");
            if (*v != kTextFormatVersion) {
                fail(lineNo_, "the table uses format version " + std::to_string(*v) +
                                  "; this app reads version " + std::to_string(kTextFormatVersion));
            }
            format_ = *v;
            return;
        }
        if (head == "name") return setOnce(nameSet_, words, [&] { table_->info_.name = std::string(words[1]); });
        if (head == "version") {
            return setOnce(versionSet_, words, [&] {
                const auto v = parseInt(words[1]);
                if (!v) fail(lineNo_, "the table version must be a whole number");
                table_->info_.version = *v;
            });
        }
        if (head == "source") {
            return setOnce(sourceSet_, words, [&] {
                if (words[1] == "placeholder") table_->info_.source = StrategySource::Placeholder;
                else if (words[1] == "solver") table_->info_.source = StrategySource::Solver;
                else fail(lineNo_, "source must be 'placeholder' or 'solver'");
            });
        }
        if (head == "buckets") return parseBuckets(words);
        if (head == "spot") return parseSpot(words);
        parseHand(words);
    }

    template <class F>
    void setOnce(bool& flag, const std::vector<std::string_view>& words, F&& apply) {
        if (inSpots_) fail(lineNo_, "'" + std::string(words[0]) + "' must come before the first spot");
        if (flag) fail(lineNo_, "'" + std::string(words[0]) + "' is set twice");
        if (words.size() != 2) fail(lineNo_, "'" + std::string(words[0]) + "' takes one value");
        apply();
        flag = true;
    }

    void parseBuckets(const std::vector<std::string_view>& words) {
        if (inSpots_) fail(lineNo_, "'buckets' must come before the first spot");
        if (!table_->info_.buckets.empty()) fail(lineNo_, "'buckets' is set twice");
        if (words.size() < 2) fail(lineNo_, "'buckets' needs at least one bucket");
        std::optional<double> previousHigh = 0.0;
        for (std::size_t i = 1; i < words.size(); ++i) {
            const std::string_view label = words[i];
            StackBucket b{std::string(label), 0.0, std::nullopt};
            if (label.back() == '+') {
                const auto low = parseDecimal(label.substr(0, label.size() - 1));
                if (!low) fail(lineNo_, "bucket '" + std::string(label) + "' cannot be read");
                b.low = *low;
            } else {
                const auto parts = splitOn(label, '-');
                const auto low = parts.size() == 2 ? parseDecimal(parts[0]) : std::nullopt;
                const auto high = parts.size() == 2 ? parseDecimal(parts[1]) : std::nullopt;
                if (!low || !high || *high <= *low) {
                    fail(lineNo_, "bucket '" + std::string(label) + "' cannot be read");
                }
                b.low = *low;
                b.high = *high;
            }
            if (!previousHigh || b.low != *previousHigh) {
                fail(lineNo_, "buckets must start at 0 and follow each other without gaps");
            }
            previousHigh = b.high;
            table_->info_.buckets.push_back(b);
        }
    }

    void requireHeader(int line) {
        if (!nameSet_) fail(line, "the header has no 'name'");
        if (!versionSet_) fail(line, "the header has no 'version'");
        if (!sourceSet_) fail(line, "the header has no 'source'");
        if (table_->info_.buckets.empty()) fail(line, "the header has no 'buckets'");
        const auto& info = table_->info_;
        if (info.source == StrategySource::Placeholder && firstLine_.rfind("# PLACEHOLDER", 0) != 0) {
            fail(line, "a placeholder table must start with a '# PLACEHOLDER' line");
        }
        if (info.source != StrategySource::Placeholder &&
            info.name.find("placeholder") != std::string::npos) {
            fail(line, "a table named '" + info.name + "' must have source placeholder");
        }
    }

    void finishSpot() {
        if (current_ && current_->hands.empty() && !current_->otherwise) {
            fail(spotLine_, "the spot has no hands");
        }
    }

    void parseSpot(const std::vector<std::string_view>& words) {
        if (!inSpots_) {
            requireHeader(lineNo_);
            inSpots_ = true;
        }
        finishSpot();
        if (words.size() != 5) fail(lineNo_, "a spot is: spot <players> <position> <bucket> <history>");
        const auto players = parseInt(words[1]);
        if (!players || *players < 2 || *players > 9) fail(lineNo_, "players must be 2 to 9");
        const auto position = parsePosition(words[2]);
        if (!position) fail(lineNo_, "unknown position '" + std::string(words[2]) + "'");
        const auto labels = positionLabels(*players);
        if (std::find(labels.begin(), labels.end(), *position) == labels.end()) {
            fail(lineNo_, std::string(words[2]) + " does not exist with " + std::to_string(*players) + " players");
        }
        const auto& buckets = table_->info_.buckets;
        if (std::none_of(buckets.begin(), buckets.end(), [&](const StackBucket& b) { return b.label == words[3]; })) {
            fail(lineNo_, "unknown bucket '" + std::string(words[3]) + "'");
        }
        const SpotKey key{*players, *position, std::string(words[3]), std::string(words[4])};
        const auto [it, inserted] = table_->spots_.emplace(key, Spot{});
        if (!inserted) fail(lineNo_, "this spot is already in the table");
        current_ = &it->second;
        spotLine_ = lineNo_;
    }

    Entry parseActions(const std::vector<std::string_view>& words) {
        Entry entry;
        double total = 0.0;
        for (std::size_t i = 1; i < words.size(); ++i) {
            const auto parts = splitOn(words[i], ':');
            const std::string item(words[i]);
            ActionFrequency a{StrategyAction::Fold, std::nullopt, 0.0};
            const std::string_view kind = parts[0];
            if (kind == "fold") a.action = StrategyAction::Fold;
            else if (kind == "check") a.action = StrategyAction::Check;
            else if (kind == "call") a.action = StrategyAction::Call;
            else if (kind == "allin") a.action = StrategyAction::AllIn;
            else if (kind == "raise") a.action = StrategyAction::Raise;
            else fail(lineNo_, "unknown action in '" + item + "'");
            const bool raise = a.action == StrategyAction::Raise;
            if (parts.size() != (raise ? 3u : 2u)) {
                fail(lineNo_, raise ? "a raise is raise:<size>bb:<frequency>, not '" + item + "'"
                                    : "'" + item + "' should be " + std::string(kind) + ":<frequency>");
            }
            if (raise) {
                const std::string_view size = parts[1];
                const auto bb = size.size() > 2 && size.substr(size.size() - 2) == "bb"
                                    ? parseDecimal(size.substr(0, size.size() - 2))
                                    : std::nullopt;
                if (!bb || *bb <= 0.0) fail(lineNo_, "raise size in '" + item + "' must be like 2.5bb");
                a.sizeBB = *bb;
            }
            const auto f = parseDecimal(parts.back());
            if (!f || *f > 1.0) fail(lineNo_, "frequency in '" + item + "' must be from 0 to 1");
            a.frequency = *f;
            total += *f;
            entry.push_back(a);
        }
        if (entry.empty()) fail(lineNo_, "no actions given");
        if (std::abs(total - 1.0) > kFrequencyTolerance) {
            std::ostringstream os;
            os << "frequencies add up to " << total << ", not 1";
            fail(lineNo_, os.str());
        }
        return entry;
    }

    void parseHand(const std::vector<std::string_view>& words) {
        const std::string cls(words[0]);
        if (!format_ || !inSpots_ || !current_) {
            fail(lineNo_, "unknown setting '" + cls + "', or a hand line before the first spot");
        }
        if (cls == "*") {
            if (current_->otherwise) fail(lineNo_, "'*' is given twice in this spot");
            current_->otherwise = parseActions(words);
            return;
        }
        if (!isHandClass(cls)) fail(lineNo_, "'" + cls + "' is not a hand class like AKs, TT or 72o");
        if (current_->hands.count(cls)) fail(lineNo_, cls + " is given twice in this spot");
        current_->hands.emplace(cls, parseActions(words));
    }

    std::string_view text_;
    std::string name_;
    std::unique_ptr<TextStrategyTable> table_;
    int lineNo_ = 0;
    std::string_view firstLine_;
    std::optional<int> format_;
    bool nameSet_ = false, versionSet_ = false, sourceSet_ = false, inSpots_ = false;
    Spot* current_ = nullptr;
    int spotLine_ = 0;
};

}  // namespace

std::string_view toString(StrategySource source) noexcept {
    return source == StrategySource::Solver ? "solver" : "placeholder";
}

std::string_view toString(StrategyAction action) noexcept {
    switch (action) {
        case StrategyAction::Fold: return "fold";
        case StrategyAction::Check: return "check";
        case StrategyAction::Call: return "call";
        case StrategyAction::Raise: return "raise";
        case StrategyAction::AllIn: return "allin";
    }
    return "?";
}

std::optional<std::string> bucketFor(const StrategyTableInfo& info, double stackBB) {
    for (const StackBucket& b : info.buckets) {
        if (stackBB >= b.low && (!b.high || stackBB < *b.high)) {
            return b.label;
        }
    }
    return std::nullopt;
}

std::unique_ptr<StrategyTable> parseTextStrategyTable(std::string_view text, const std::string& sourceName) {
    return Parser(text, sourceName).run();
}

std::unique_ptr<StrategyTable> loadStrategyTable(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw StrategyLoadError(path + ": cannot open the file");
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();
    // Only the text format exists so far; a binary reader will be chosen here by its header.
    const std::size_t slash = path.find_last_of("/\\");
    return parseTextStrategyTable(text, slash == std::string::npos ? path : path.substr(slash + 1));
}

}  // namespace poker
