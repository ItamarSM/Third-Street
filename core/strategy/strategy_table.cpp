#include "core/strategy/strategy_table.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>

#include "core/strategy/hand_class.h"
#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker {

namespace {

constexpr int kOldestFormat = 1;
constexpr int kNewestFormat = 2;
constexpr double kFrequencyTolerance = 1e-6;

using Entry = std::vector<ActionFrequency>;

// One item of a format 2 history key.
struct Token {
    std::string position;
    HistoryStep::Kind kind;
    double toBB = 0.0;  // Raise only
};

struct Spot {
    std::map<std::string, Entry> hands;
    std::optional<Entry> otherwise;  // the "*" line
    std::vector<Token> tokens;       // format 2 only
};

bool aggressive(HistoryStep::Kind k) { return k == HistoryStep::Kind::Raise || k == HistoryStep::Kind::AllIn; }

// How far a table item is from a query step: 0 for an exact passive match, the log-size
// distance for raises, and infinity when they cannot match.
double distance(const Token& t, const HistoryStep& q, double effectiveStackBB) {
    constexpr double kNever = std::numeric_limits<double>::infinity();
    if (t.position != q.position) return kNever;
    if (!aggressive(t.kind) || !aggressive(q.kind)) return t.kind == q.kind ? 0.0 : kNever;
    const double tableSize = t.kind == HistoryStep::Kind::AllIn ? effectiveStackBB : t.toBB;
    if (tableSize <= 0.0 || q.toBB <= 0.0) return t.kind == q.kind ? 0.0 : kNever;
    return std::abs(std::log(q.toBB / tableSize));
}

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
        auto spot = spots_.end();
        if (info_.format == 1) {
            spot = spots_.find(SpotKey{q.players, q.position, *bucket, q.history});
        } else {
            spot = nearestSpot(q, *bucket);
        }
        if (spot == spots_.end()) return std::nullopt;
        const SpotKey& key = spot->first;
        const std::string cls = handClass(q.hero[0], q.hero[1]);
        const auto hand = spot->second.hands.find(cls);
        const Entry* entry = hand != spot->second.hands.end() ? &hand->second
                             : spot->second.otherwise   ? &*spot->second.otherwise
                                                        : nullptr;
        if (!entry) return std::nullopt;
        return StrategyLookup{*entry, info_.source, info_.label, info_.name, info_.version, key, cls};
    }

private:
    // Format 2: the spot whose history matches the query's steps, item by item, with each raise
    // mapped to the nearest size the table has after the items before it.
    std::map<SpotKey, Spot>::const_iterator nearestSpot(const SpotQuery& q, const std::string& bucket) const {
        std::vector<std::map<SpotKey, Spot>::const_iterator> candidates;
        for (auto it = spots_.lower_bound(SpotKey{q.players, q.position, bucket, ""});
             it != spots_.end() && it->first.players == q.players && it->first.position == q.position &&
             it->first.bucket == bucket;
             ++it) {
            if (it->second.tokens.size() == q.steps.size()) candidates.push_back(it);
        }
        for (std::size_t k = 0; k < q.steps.size() && !candidates.empty(); ++k) {
            double best = std::numeric_limits<double>::infinity();
            for (const auto& c : candidates) best = std::min(best, distance(c->second.tokens[k], q.steps[k], q.effectiveStackBB));
            if (!std::isfinite(best)) return spots_.end();
            std::erase_if(candidates, [&](const auto& c) {
                return distance(c->second.tokens[k], q.steps[k], q.effectiveStackBB) > best + 1e-12;
            });
        }
        return candidates.empty() ? spots_.end() : candidates.front();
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
            if (*v < kOldestFormat || *v > kNewestFormat) {
                fail(lineNo_, "the table uses format version " + std::to_string(*v) + "; this app reads versions " +
                                  std::to_string(kOldestFormat) + " to " + std::to_string(kNewestFormat));
            }
            format_ = *v;
            table_->info_.format = *v;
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
                else if (words[1] == "approximate") table_->info_.source = StrategySource::Approximate;
                else if (words[1] == "imported") table_->info_.source = StrategySource::Imported;
                else fail(lineNo_, "source must be 'placeholder', 'solver', 'approximate' or 'imported'");
            });
        }
        if (head == "buckets") return parseBuckets(words);
        if (head == "label") {
            if (inSpots_) fail(lineNo_, "'label' must come before the first spot");
            if (words.size() < 2) fail(lineNo_, "'label' needs a value");
            std::string label(words[1]);
            for (std::size_t i = 2; i < words.size(); ++i) label += " " + std::string(words[i]);
            table_->info_.label = label;
            return;
        }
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
        if (info.source == StrategySource::Imported && info.label.empty()) {
            fail(line, "an imported table needs a 'label' naming its source");
        }
        const bool approximateName = info.name.find("approximate") != std::string::npos;
        if (approximateName != (info.source == StrategySource::Approximate)) {
            fail(line, approximateName ? "a table named '" + info.name + "' must have source approximate"
                                       : "a table with source approximate must have 'approximate' in its name");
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
        if (words.size() < 5) fail(lineNo_, "a spot is: spot <players> <position> <bucket> <history>");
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
        std::string history(words[4]);
        for (std::size_t i = 5; i < words.size(); ++i) history += " " + std::string(words[i]);
        Spot spot;
        if (*format_ >= 2) spot.tokens = parseTokens(words);
        const SpotKey key{*players, *position, std::string(words[3]), history};
        const auto [it, inserted] = table_->spots_.emplace(key, std::move(spot));
        if (!inserted) fail(lineNo_, "this spot is already in the table");
        current_ = &it->second;
        spotLine_ = lineNo_;
    }

    // A format 2 history key: "-", or items like "BTN:open:2.5bb", "BB:call", "BTN:allin".
    std::vector<Token> parseTokens(const std::vector<std::string_view>& words) {
        std::vector<Token> tokens;
        if (words.size() == 5 && words[4] == "-") return tokens;
        for (std::size_t i = 4; i < words.size(); ++i) {
            const std::string item(words[i]);
            const auto parts = splitOn(words[i], ':');
            if (parts.size() < 2 || !parsePosition(parts[0])) fail(lineNo_, "history item '" + item + "' must start with a position");
            Token t{std::string(parts[0]), HistoryStep::Kind::Limp, 0.0};
            const std::string_view action = parts[1];
            if (action == "limp" || action == "call" || action == "allin") {
                if (parts.size() != 2) fail(lineNo_, "history item '" + item + "' takes no size");
                t.kind = action == "limp" ? HistoryStep::Kind::Limp : action == "call" ? HistoryStep::Kind::Call : HistoryStep::Kind::AllIn;
            } else if (action == "open" || action == "3bet" || action == "4bet" || action == "5bet") {
                const std::string_view size = parts.size() == 3 ? parts[2] : std::string_view{};
                const auto bb = size.size() > 2 && size.substr(size.size() - 2) == "bb" ? parseDecimal(size.substr(0, size.size() - 2))
                                                                                         : std::nullopt;
                if (!bb || *bb <= 0.0) fail(lineNo_, "history item '" + item + "' needs a size like " + std::string(action) + ":2.5bb");
                t.kind = HistoryStep::Kind::Raise;
                t.toBB = *bb;
            } else {
                fail(lineNo_, "unknown action in history item '" + item + "'");
            }
            tokens.push_back(t);
        }
        return tokens;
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
    switch (source) {
        case StrategySource::Placeholder: return "placeholder";
        case StrategySource::Solver: return "solver";
        case StrategySource::Approximate: return "approximate";
        case StrategySource::Imported: return "imported";
    }
    return "?";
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

namespace {

class HeadsUpCombined final : public StrategyTable {
public:
    HeadsUpCombined(std::unique_ptr<StrategyTable> main, std::unique_ptr<StrategyTable> headsUp, double maxStackBB)
        : main_(std::move(main)), headsUp_(std::move(headsUp)), maxStackBB_(maxStackBB) {}

    const StrategyTableInfo& info() const override { return main_ ? main_->info() : headsUp_->info(); }

    std::vector<SpotKey> spots() const override {
        std::vector<SpotKey> out = main_ ? main_->spots() : std::vector<SpotKey>{};
        if (headsUp_) {
            for (const SpotKey& k : headsUp_->spots()) out.push_back(k);
        }
        return out;
    }

    std::optional<StrategyLookup> lookup(const SpotQuery& q) const override {
        if (headsUp_ && q.players == 2 && q.effectiveStackBB <= maxStackBB_ + 1e-9) {
            if (auto r = headsUp_->lookup(q)) return r;
        }
        return main_ ? main_->lookup(q) : std::nullopt;
    }

private:
    std::unique_ptr<StrategyTable> main_, headsUp_;
    double maxStackBB_;
};

}  // namespace

namespace {

class FirstCombined final : public StrategyTable {
public:
    FirstCombined(std::unique_ptr<StrategyTable> first, std::unique_ptr<StrategyTable> then)
        : first_(std::move(first)), then_(std::move(then)) {}
    const StrategyTableInfo& info() const override { return then_ ? then_->info() : first_->info(); }
    std::vector<SpotKey> spots() const override {
        std::vector<SpotKey> out = first_->spots();
        if (then_) {
            for (const SpotKey& k : then_->spots()) out.push_back(k);
        }
        return out;
    }
    std::optional<StrategyLookup> lookup(const SpotQuery& q) const override {
        if (auto r = first_->lookup(q)) return r;
        return then_ ? then_->lookup(q) : std::nullopt;
    }

private:
    std::unique_ptr<StrategyTable> first_, then_;
};

}  // namespace

std::unique_ptr<StrategyTable> combineFirst(std::unique_ptr<StrategyTable> first, std::unique_ptr<StrategyTable> then) {
    if (!first) return then;
    return std::make_unique<FirstCombined>(std::move(first), std::move(then));
}

std::unique_ptr<StrategyTable> combineHeadsUp(std::unique_ptr<StrategyTable> main, std::unique_ptr<StrategyTable> headsUp,
                                              double maxStackBB) {
    if (!headsUp) return main;
    return std::make_unique<HeadsUpCombined>(std::move(main), std::move(headsUp), maxStackBB);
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
