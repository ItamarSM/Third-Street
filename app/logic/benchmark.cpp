#include "app/logic/benchmark.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

#include "app/logic/event_text.h"
#include "app/logic/format.h"
#include "core/state/replay.h"
#include "core/strategy/hand_class.h"
#include "core/strategy/push_fold_chart.h"
#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker::app {

namespace {

std::string trim(std::string_view s) {
    const auto b = s.find_first_not_of(" \t");
    if (b == std::string_view::npos) return {};
    const auto e = s.find_last_not_of(" \t");
    return std::string(s.substr(b, e - b + 1));
}

std::uint64_t seedOf(const std::string& id) {  // FNV-1a
    std::uint64_t h = 1469598103934665603ull;
    for (const unsigned char c : id) h = (h ^ c) * 1099511628211ull;
    return h;
}

std::optional<ActionGroup> parseGroup(std::string_view s) {
    if (s == "fold") return ActionGroup::Fold;
    if (s == "checkcall") return ActionGroup::CheckCall;
    if (s == "betraise") return ActionGroup::BetRaise;
    return std::nullopt;
}

// One card pair for a class: pairs as spades and hearts, suited as spades, offsuit spades and hearts.
std::string comboText(const std::string& cls) {
    const std::string hi(1, cls[0]), lo(1, cls[1]);
    if (cls.size() == 2) return hi + "s " + lo + "h";
    return cls[2] == 's' ? hi + "s " + lo + "s" : hi + "s " + lo + "h";
}

TableState headsUpTable(Chips stack, int hero) {
    TableState t;
    t.config.stakes = {1, 2, 0, 0};
    t.config.seatCount = 2;
    t.config.heroSeat = hero;
    t.button = 0;
    for (int i = 0; i < 2; ++i) t.seats[static_cast<std::size_t>(i)] = {"P" + std::to_string(i + 1), stack, SeatStatus::Active, false};
    return t;
}

class Parser {
public:
    Parser(std::string_view text, std::string name, const std::function<std::optional<std::string>(const std::string&)>& read)
        : text_(text), name_(std::move(name)), read_(read) {}

    BenchmarkSet run() {
        std::size_t pos = 0;
        while (pos < text_.size()) {
            const std::size_t end = std::min(text_.find('\n', pos), text_.size());
            const std::string line(text_.substr(pos, end - pos));
            pos = end + 1;
            ++lineNo_;
            handle(line);
        }
        if (!format_) fail("the file has no 'format poker-benchmark 1' line");
        if (current_) fail("spot '" + current_->id + "' has no 'end'");
        return std::move(set_);
    }

private:
    [[noreturn]] void fail(const std::string& m) const {
        throw std::runtime_error(name_ + ":" + std::to_string(lineNo_) + ": " + m);
    }

    void handle(const std::string& raw) {
        const std::string line = trim(raw);
        if (line.empty() || line[0] == '#') return;
        const auto space = line.find(' ');
        const std::string key = line.substr(0, space);
        const std::string rest = space == std::string::npos ? "" : trim(line.substr(space + 1));
        if (!format_) {
            if (line != "format poker-benchmark 1") fail("expected 'format poker-benchmark 1'");
            format_ = true;
            return;
        }
        if (!current_) {
            if (key == "source") return addSource(rest);
            if (key == "spot") return startSpot(rest);
            if (key == "generate") return generate(rest);
            fail("unknown setting '" + key + "' outside a spot");
        }
        BenchmarkSpot& s = *current_;
        if (key == "category") s.category = rest;
        else if (key == "source") s.source = rest;
        else if (key == "note") s.note = rest;
        else if (key == "group") s.group = rest;
        else if (key == "notcomparable") {
            for (const auto w : splitWords(rest)) {
                const auto g = parseGroup(w);
                if (!g) fail("'" + std::string(w) + "' is not a group (fold, checkcall, betraise)");
                s.notComparable.insert(*g);
            }
        }
        else if (key == "table") parseTable(rest);
        else if (key == "events") parseEvents(rest);
        else if (key == "answer") parseAnswer(rest);
        else if (key == "end") finishSpot();
        else fail("unknown setting '" + key + "' in a spot");
    }

    void addSource(const std::string& rest) {
        const auto space = rest.find(' ');
        if (space == std::string::npos) fail("a source is: source <id> <description>");
        const std::string id = rest.substr(0, space);
        if (!set_.sources.emplace(id, trim(rest.substr(space + 1))).second) fail("source '" + id + "' is given twice");
    }

    void startSpot(const std::string& id) {
        if (id.empty() || id.find(' ') != std::string::npos) fail("a spot id is one word");
        if (!ids_.insert(id).second) fail("spot '" + id + "' is given twice");
        current_ = BenchmarkSpot{};
        current_->id = id;
        current_->line = lineNo_;
    }

    void parseTable(const std::string& rest) {
        const auto words = splitWords(rest);
        std::vector<long long> n;
        for (const auto w : words) {
            const auto v = parseInt(w);
            if (!v) fail("table values are whole numbers");
            n.push_back(*v);
        }
        if (n.size() < 7 || static_cast<long long>(n.size()) != 5 + n[0]) {
            fail("a table is: table <seats> <small blind> <big blind> <button seat> <hero seat> <one stack per seat>");
        }
        TableState& t = current_->table;
        t.config.seatCount = static_cast<int>(n[0]);
        t.config.stakes = {static_cast<Chips>(n[1]), static_cast<Chips>(n[2]), 0, 0};
        t.button = static_cast<int>(n[3]) - 1;
        t.config.heroSeat = static_cast<int>(n[4]) - 1;
        for (int i = 0; i < t.config.seatCount; ++i) {
            const Chips stack = static_cast<Chips>(n[static_cast<std::size_t>(5 + i)]);
            t.seats[static_cast<std::size_t>(i)] =
                stack > 0 ? Seat{"P" + std::to_string(i + 1), stack, SeatStatus::Active, false} : Seat{};
        }
        if (const auto err = validate(t)) fail("invalid table: " + *err);
    }

    void parseEvents(const std::string& rest) {
        std::size_t pos = 0;
        while (pos <= rest.size()) {
            const std::size_t end = std::min(rest.find(';', pos), rest.size());
            const std::string command = trim(std::string_view(rest).substr(pos, end - pos));
            pos = end + 1;
            if (command.empty()) continue;
            const ParsedEvent e = parseCommand(command);
            if (!e.event) fail("'" + command + "': " + e.error);
            current_->events.push_back(*e.event);
        }
    }

    void parseAnswer(const std::string& rest) {
        auto& answer = current_->answer;
        answer.clear();
        bool withFrequency = false, without = false;
        for (const auto w : splitWords(rest)) {
            const auto colon = w.find(':');
            const auto group = parseGroup(w.substr(0, colon));
            if (!group) fail("answer groups are fold, checkcall and betraise, not '" + std::string(w) + "'");
            double f = 1.0;
            if (colon != std::string_view::npos) {
                const auto v = parseDecimal(w.substr(colon + 1));
                if (!v || *v < 0.0 || *v > 1.0) fail("a frequency is from 0 to 1");
                f = *v;
                withFrequency = true;
            } else {
                without = true;
            }
            answer[*group] = f;
        }
        if (answer.empty()) fail("the answer is empty");
        if (withFrequency && without) fail("give every group a frequency, or none");
        current_->answerIsSet = without;
    }

    void finishSpot() {
        BenchmarkSpot& s = *current_;
        if (s.category.empty()) fail("spot '" + s.id + "' has no category");
        if (!set_.sources.count(s.source)) fail("spot '" + s.id + "' names an unknown source '" + s.source + "'");
        if (s.table.config.seatCount == 0) fail("spot '" + s.id + "' has no table");
        if (s.answer.empty()) fail("spot '" + s.id + "' has no answer");
        check(s);
        set_.spots.push_back(std::move(s));
        current_.reset();
    }

    // The spot must be legal and hero must be to act, with cards.
    void check(const BenchmarkSpot& s) const {
        const ReplayResult r = replay(s.table, s.events);
        if (r.conflict) fail("spot '" + s.id + "': " + r.conflict->reason);
        const HandState& st = r.state;
        if (!st.toAct || *st.toAct != s.table.config.heroSeat) fail("spot '" + s.id + "': hero is not to act");
        if (!st.heroCards) fail("spot '" + s.id + "': hero's cards are not given");
    }

    // generate pushfold-call|pushfold-push <source> <category> margin <bb> stacks <bb> ...
    void generate(const std::string& rest) {
        const auto words = splitWords(rest);
        if (words.size() < 7 || words[3] != "margin" || words[5] != "stacks") {
            fail("generate <pushfold-call|pushfold-push> <source> <category> margin <bb> stacks <bb> ...");
        }
        const std::string kind(words[0]);
        if (kind != "pushfold-call" && kind != "pushfold-push") fail("unknown generator '" + kind + "'");
        const std::string source(words[1]);
        if (!set_.sources.count(source)) fail("unknown source '" + source + "'");
        const auto margin = parseDecimal(words[4]);
        if (!margin || *margin < 0.0) fail("the margin is a number of big blinds");
        const auto text = read_("reference/hu_push_fold_holdemresources.txt");
        if (!text) fail("the push/fold reference file is missing");
        const PushFoldReference ref = parsePushFoldReference(*text);
        const bool caller = kind == "pushfold-call";
        const auto& names = allHandClasses();
        for (std::size_t w = 6; w < words.size(); ++w) {
            const auto stackBB = parseInt(words[w]);
            if (!stackBB || *stackBB < 2 || *stackBB > 20) fail("generated stacks are whole big blinds from 2 to 20");
            const double S = static_cast<double>(*stackBB);
            for (int c = 0; c < kHandClasses; ++c) {
                const auto& chart = caller ? ref.call[static_cast<std::size_t>(c)] : ref.push[static_cast<std::size_t>(c)];
                double nearest = std::numeric_limits<double>::infinity();
                for (const auto& [lo, hi] : chart) {
                    if (lo > 0.0) nearest = std::min(nearest, std::abs(S - lo));
                    if (std::isfinite(hi)) nearest = std::min(nearest, std::abs(S - hi));
                }
                if (nearest < *margin) continue;  // too close to the chart's boundary to count
                const std::string& cls = names[static_cast<std::size_t>(c)];
                BenchmarkSpot s;
                s.id = std::string(caller ? "hucall-" : "hupush-") + std::to_string(*stackBB) + "bb-" + cls;
                s.category = std::string(words[2]);
                s.group = std::to_string(*stackBB) + " bb";
                s.source = source;
                s.line = lineNo_;
                s.table = headsUpTable(static_cast<Chips>(*stackBB * 2), caller ? 1 : 0);
                const bool in = inChart(chart, S);
                std::string events = "post 1 1; post 2 2; ";
                if (caller) events += "allin 1; ";
                events += "hero " + comboText(cls);
                std::size_t p = 0;
                while (p <= events.size()) {
                    const std::size_t e = std::min(events.find(';', p), events.size());
                    s.events.push_back(*parseCommand(trim(std::string_view(events).substr(p, e - p))).event);
                    p = e + 1;
                }
                s.answer[in ? (caller ? ActionGroup::CheckCall : ActionGroup::BetRaise) : ActionGroup::Fold] = 1.0;
                s.answerIsSet = true;
                // The push/fold game has no limp: a limp cannot be judged by this chart. (The big
                // blind facing an all-in has only call or fold, so nothing is excluded there.)
                if (!caller) s.notComparable.insert(ActionGroup::CheckCall);
                s.note = std::string(in ? (caller ? "call" : "push") : "fold") + " in the chart at " + std::to_string(*stackBB) + " bb";
                if (!ids_.insert(s.id).second) fail("generated spot '" + s.id + "' already exists");
                check(s);
                set_.spots.push_back(std::move(s));
            }
        }
    }

    std::string_view text_;
    std::string name_;
    const std::function<std::optional<std::string>(const std::string&)>& read_;
    int lineNo_ = 0;
    bool format_ = false;
    BenchmarkSet set_;
    std::optional<BenchmarkSpot> current_;
    std::set<std::string> ids_;
};

}  // namespace

BenchmarkResult runQuickBenchmark(const BenchmarkSet& set, const AdviceData& data, const ReviewSettings& settings) {
    std::map<std::string, int> sizes;
    for (const BenchmarkSpot& s : set.spots) ++sizes[s.category];
    BenchmarkSet quick;
    quick.sources = set.sources;
    std::map<std::string, std::size_t> seen;
    for (const BenchmarkSpot& s : set.spots) {
        const std::size_t n = seen[s.category]++;
        if (sizes[s.category] <= kSmallCategory || n % kQuickStride == 0) quick.spots.push_back(s);
    }
    return runBenchmark(quick, data, settings);
}

std::string_view groupName(ActionGroup group) noexcept {
    switch (group) {
        case ActionGroup::Fold: return "fold";
        case ActionGroup::CheckCall: return "checkcall";
        case ActionGroup::BetRaise: return "betraise";
    }
    return "?";
}

BenchmarkSet parseBenchmark(std::string_view text, const std::string& name,
                            const std::function<std::optional<std::string>(const std::string&)>& readFile) {
    return Parser(text, name, readFile).run();
}

BenchmarkResult runBenchmark(const BenchmarkSet& set, const AdviceData& data, const ReviewSettings& settings,
                             std::size_t stride) {
    const auto start = std::chrono::steady_clock::now();
    BenchmarkResult out;
    std::map<std::string, std::size_t> categoryIndex, groupIndex;
    std::map<std::string, std::set<std::string>> categorySources;
    for (std::size_t i = 0; i < set.spots.size(); i += std::max<std::size_t>(1, stride)) {
        const BenchmarkSpot& s = set.spots[i];
        SpotResult r;
        r.spot = &s;
        const AdviceResult a = computeAdvice(data, {0, s.table, s.events, seedOf(s.id), {}});
        if (a.advice) {
            const Chips currentBet = replay(s.table, s.events).state.currentBet;
            r.ours = groupOf(a.advice->action, a.advice->amount, currentBet);
            r.ourText = adviceHeadline(*a.advice);
        } else {
            r.ourText = a.error.empty() ? "No advice" : a.error;
        }
        double top = 0.0;
        for (const auto& [g, f] : s.answer) top = std::max(top, f);
        r.comparable = !(r.ours && s.notComparable.count(*r.ours));
        if (!r.comparable) {
            auto [ci, fresh] = categoryIndex.emplace(s.category, out.categories.size());
            if (fresh) out.categories.push_back({s.category, "", 0, 0, 0, 0, false});
            ++out.categories[ci->second].excluded;
            const std::string key = s.category + ":not-comparable";
            auto [ni, newRow] = categoryIndex.emplace(key, out.categories.size());
            if (newRow) out.categories.push_back({key, "", 0, 0, 0, 0, true});
            ++out.categories[ni->second].spots;
            categorySources[s.category].insert(s.source);
            categorySources[key].insert(s.source);
            if (!s.group.empty()) {
                auto [gi, newGroup] = groupIndex.emplace(s.category + " / " + s.group, out.groups.size());
                if (newGroup) out.groups.push_back({s.category + " / " + s.group, s.source, 0, 0, 0, 0, false});
                ++out.groups[gi->second].excluded;
            }
            ++out.excludedTotal;
            out.spots.push_back(std::move(r));
            continue;
        }
        if (r.ours) {
            const auto it = s.answer.find(*r.ours);
            const double f = it == s.answer.end() ? 0.0 : it->second;
            r.agreed = f >= settings.mixMatchMin - 1e-12;
            r.topAgreed = f > 0.0 && f >= top - 1e-12;
        }
        if (!s.group.empty()) {
            const std::string key = s.category + " / " + s.group;
            auto [gi, newGroup] = groupIndex.emplace(key, out.groups.size());
            if (newGroup) out.groups.push_back({key, s.source, 0, 0, 0, 0, false});
            CategoryResult& g = out.groups[gi->second];
            ++g.spots;
            g.agreed += r.agreed ? 1 : 0;
            g.topAgreed += r.topAgreed ? 1 : 0;
        }
        auto [ci, fresh] = categoryIndex.emplace(s.category, out.categories.size());
        if (fresh) out.categories.push_back({s.category, "", 0, 0, 0, 0, false});
        CategoryResult& c = out.categories[ci->second];
        ++c.spots;
        c.agreed += r.agreed ? 1 : 0;
        c.topAgreed += r.topAgreed ? 1 : 0;
        categorySources[s.category].insert(s.source);
        ++out.spotsTotal;
        out.agreedTotal += r.agreed ? 1 : 0;
        out.topAgreedTotal += r.topAgreed ? 1 : 0;
        out.spots.push_back(std::move(r));
    }
    for (CategoryResult& c : out.categories) {
        for (const std::string& src : categorySources[c.category]) c.source += (c.source.empty() ? "" : ", ") + src;
    }
    out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return out;
}

}  // namespace poker::app
