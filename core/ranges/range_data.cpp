#include "core/ranges/range_data.h"

#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

#include "core/strategy/hand_class.h"
#include "core/util/decimal.h"
#include "core/util/text.h"

namespace poker {

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw RangeDataError(path + ": cannot open the file");
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

std::string baseName(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

[[noreturn]] void fail(const std::string& name, int line, const std::string& message) {
    throw RangeDataError(name + (line > 0 ? ":" + std::to_string(line) : std::string()) + ": " + message);
}

bool startsWithPlaceholder(std::string_view text) { return text.rfind("# PLACEHOLDER", 0) == 0; }

// Checks the "format <kind> 1" line, which must be the first non-comment line.
void checkFormat(const std::string& name, int line, const std::vector<std::string_view>& w, std::string_view kind) {
    if (w.size() != 3 || w[0] != "format" || w[1] != kind) {
        fail(name, line, "the first setting must be 'format " + std::string(kind) + " 1'");
    }
    const auto v = parseInt(w[2]);
    if (!v || *v != 1) {
        fail(name, line, "the file uses format version " + std::string(w[2]) + "; this app reads version 1");
    }
}

double share(const std::string& name, int line, std::string_view text) {
    const auto v = parseDecimal(text);
    if (!v || *v > 1.0) fail(name, line, "'" + std::string(text) + "' must be a number from 0 to 1");
    return *v;
}

}  // namespace

// ---------------------------------------------------------------------------------------------

PreflopOrder PreflopOrder::parse(std::string_view text, const std::string& name) {
    PreflopOrder o;
    bool format = false;
    forEachLine(text, [&](int n, std::string_view raw) {
        const auto w = splitWords(stripComment(raw));
        if (w.empty()) return;
        if (!format) {
            checkFormat(name, n, w, "preflop-order");
            format = true;
            return;
        }
        if (w.size() != 6) fail(name, n, "expected: players place class equity standard_error samples");
        const auto players = parseInt(w[0]);
        const auto place = parseInt(w[1]);
        if (!players || *players < 2 || *players > 9) fail(name, n, "players must be 2 to 9");
        auto& list = o.order_[*players];
        if (!place || *place != static_cast<int>(list.size()) + 1) fail(name, n, "places must count up from 1");
        const std::string cls(w[2]);
        if (!isHandClass(cls)) fail(name, n, "'" + cls + "' is not a hand class");
        list.push_back(cls);
    });
    if (!format) fail(name, 0, "the file has no 'format' line");
    for (const auto& [players, list] : o.order_) {
        if (list.size() != 169 || std::set<std::string>(list.begin(), list.end()).size() != 169) {
            fail(name, 0, "the order for " + std::to_string(players) + " players must list all 169 classes once");
        }
        double above = 0.0;
        for (const std::string& cls : list) {
            const double combos = cls.size() == 2 ? 6.0 : cls[2] == 's' ? 4.0 : 12.0;
            o.slices_[players][cls] = {above / 1326.0, (above + combos) / 1326.0};
            above += combos;
        }
    }
    return o;
}

PreflopOrder PreflopOrder::load(const std::string& path) { return parse(readFile(path), baseName(path)); }

std::pair<double, double> PreflopOrder::slice(int players, const std::string& handClass) const {
    const auto it = slices_.find(players);
    if (it == slices_.end()) throw RangeDataError("the hand order has no list for " + std::to_string(players) + " players");
    return it->second.at(handClass);
}

const std::vector<std::string>& PreflopOrder::order(int players) const {
    const auto it = order_.find(players);
    if (it == order_.end()) throw RangeDataError("the hand order has no list for " + std::to_string(players) + " players");
    return it->second;
}

// ---------------------------------------------------------------------------------------------

PreflopWidths PreflopWidths::parse(std::string_view text, const std::string& name) {
    PreflopWidths p;
    p.placeholder_ = startsWithPlaceholder(text);
    bool format = false;
    bool softness = false;
    forEachLine(text, [&](int n, std::string_view raw) {
        const auto w = splitWords(stripComment(raw));
        if (w.empty()) return;
        if (!format) {
            checkFormat(name, n, w, "preflop-widths");
            format = true;
            return;
        }
        if (w[0] == "softness") {
            if (w.size() != 2) fail(name, n, "softness takes one value");
            p.softness_ = share(name, n, w[1]);
            softness = true;
            return;
        }
        if (w.size() != 5) fail(name, n, "expected: <players|*> <position|*> <raises before> <raise|call> <share>");
        Key key{0, std::nullopt, 0};
        if (w[0] != "*") {
            const auto players = parseInt(w[0]);
            if (!players || *players < 2 || *players > 9) fail(name, n, "players must be 2 to 9 or *");
            key.players = *players;
        }
        if (w[1] != "*") {
            key.position = parsePosition(w[1]);
            if (!key.position) fail(name, n, "unknown position '" + std::string(w[1]) + "'");
        }
        const auto raises = parseInt(w[2]);
        if (!raises || *raises > 3) fail(name, n, "raises before must be 0 to 3 (3 means 3 or more)");
        key.raises = *raises;
        Entry& width = p.widths_[key];
        const double value = share(name, n, w[4]);
        if (w[3] == "raise") width.raise = value;
        else if (w[3] == "call") width.call = value;
        else fail(name, n, "the action must be 'raise' or 'call'");
    });
    if (!format) fail(name, 0, "the file has no 'format' line");
    if (!softness) fail(name, 0, "the file has no 'softness' line");
    for (int r = 0; r <= 3; ++r) {
        const auto it = p.widths_.find(Key{0, std::nullopt, r});
        for (const char* action : {"raise", "call"}) {
            const bool present = it != p.widths_.end() &&
                                 (std::string_view(action) == "raise" ? it->second.raise : it->second.call).has_value();
            if (!present) {
                fail(name, 0, "a '* * " + std::to_string(r) + " " + action + "' line is needed as the default");
            }
        }
    }
    return p;
}

PreflopWidths PreflopWidths::load(const std::string& path) { return parse(readFile(path), baseName(path)); }

PreflopWidth PreflopWidths::lookup(int players, Position position, int raisesBefore) const {
    const int r = std::min(raisesBefore, 3);
    std::optional<double> raise;
    std::optional<double> call;
    for (const Key& key : {Key{players, position, r}, Key{players, std::nullopt, r}, Key{0, position, r},
                           Key{0, std::nullopt, r}}) {
        if (const auto it = widths_.find(key); it != widths_.end()) {
            if (!raise) raise = it->second.raise;
            if (!call) call = it->second.call;
        }
    }
    if (!raise || !call) throw RangeDataError("no preflop width covers this case");
    return {*raise, *call};
}

// ---------------------------------------------------------------------------------------------

std::string_view toString(HandGroup group) noexcept {
    switch (group) {
        case HandGroup::StrongMade: return "strong_made";
        case HandGroup::MediumMade: return "medium_made";
        case HandGroup::StrongDraw: return "strong_draw";
        case HandGroup::WeakMade: return "weak_made";
        case HandGroup::WeakDraw: return "weak_draw";
        case HandGroup::Air: return "air";
    }
    return "?";
}

namespace {

std::optional<HandGroup> parseGroup(std::string_view s) {
    for (int i = 0; i < kHandGroupCount; ++i) {
        if (toString(static_cast<HandGroup>(i)) == s) return static_cast<HandGroup>(i);
    }
    return std::nullopt;
}

}  // namespace

PostflopActionModel PostflopActionModel::parse(std::string_view text, const std::string& name) {
    using S = PostflopSituation;
    using A = PostflopAction;
    PostflopActionModel m;
    m.placeholder_ = startsWithPlaceholder(text);
    bool format = false;
    std::set<std::string> settings;
    forEachLine(text, [&](int n, std::string_view raw) {
        const auto w = splitWords(stripComment(raw));
        if (w.empty()) return;
        if (!format) {
            checkFormat(name, n, w, "postflop-actions");
            format = true;
            return;
        }
        const std::string head(w[0]);
        if (head == "floor" || head == "small_bet") {
            if (w.size() != 2) fail(name, n, head + " takes one value");
            (head == "floor" ? m.floor_ : m.smallBet_) = share(name, n, w[1]);
            settings.insert(head);
            return;
        }
        if (head == "group") {
            if (w.size() != 3) fail(name, n, "expected: group <strong_made|medium_made|weak_made> <percentile>");
            const double v = share(name, n, w[2]);
            if (w[1] == "strong_made") m.strongMade_ = v;
            else if (w[1] == "medium_made") m.mediumMade_ = v;
            else if (w[1] == "weak_made") m.weakMade_ = v;
            else fail(name, n, "unknown group cut-off '" + std::string(w[1]) + "'");
            settings.insert("group " + std::string(w[1]));
            return;
        }
        if (head == "draw") {
            const auto outs = w.size() == 3 ? parseInt(w[2]) : std::nullopt;
            if (!outs) fail(name, n, "expected: draw <strong|weak> <outs>");
            if (w[1] == "strong") m.strongDraw_ = *outs;
            else if (w[1] == "weak") m.weakDraw_ = *outs;
            else fail(name, n, "expected: draw <strong|weak> <outs>");
            settings.insert("draw " + std::string(w[1]));
            return;
        }
        if (w.size() != 4) fail(name, n, "expected: <situation> <action> <group> <probability>");
        std::optional<S> situation;
        if (w[0] == "no_bet") situation = S::NoBet;
        else if (w[0] == "facing_small") situation = S::FacingSmall;
        else if (w[0] == "facing_large") situation = S::FacingLarge;
        else fail(name, n, "unknown setting or situation '" + head + "'");
        std::optional<A> action;
        const std::string_view a = w[1];
        if (*situation == S::NoBet) {
            if (a == "check") action = A::Check;
            else if (a == "bet_small") action = A::BetSmall;
            else if (a == "bet_large") action = A::BetLarge;
        } else {
            if (a == "fold") action = A::Fold;
            else if (a == "call") action = A::Call;
            else if (a == "raise") action = A::Raise;
        }
        if (!action) fail(name, n, "'" + std::string(a) + "' is not an action for " + head);
        const auto group = parseGroup(w[2]);
        if (!group) fail(name, n, "unknown hand group '" + std::string(w[2]) + "'");
        if (!m.table_.emplace(std::tuple{*situation, *action, *group}, share(name, n, w[3])).second) {
            fail(name, n, "this likelihood is given twice");
        }
    });
    if (!format) fail(name, 0, "the file has no 'format' line");
    for (const char* s : {"floor", "small_bet", "group strong_made", "group medium_made", "group weak_made",
                          "draw strong", "draw weak"}) {
        if (!settings.count(s)) fail(name, 0, std::string("the file has no '") + s + "' setting");
    }
    if (!(m.strongMade_ > m.mediumMade_ && m.mediumMade_ > m.weakMade_)) {
        fail(name, 0, "group cut-offs must fall: strong_made > medium_made > weak_made");
    }
    const std::pair<S, std::vector<A>> sets[] = {{S::NoBet, {A::Check, A::BetSmall, A::BetLarge}},
                                                 {S::FacingSmall, {A::Fold, A::Call, A::Raise}},
                                                 {S::FacingLarge, {A::Fold, A::Call, A::Raise}}};
    for (const auto& [situation, actions] : sets) {
        for (int g = 0; g < kHandGroupCount; ++g) {
            double total = 0.0;
            for (const A action : actions) {
                const auto it = m.table_.find({situation, action, static_cast<HandGroup>(g)});
                if (it == m.table_.end()) {
                    fail(name, 0, "missing a likelihood for group " +
                                      std::string(toString(static_cast<HandGroup>(g))));
                }
                total += it->second;
            }
            if (std::abs(total - 1.0) > 1e-6) {
                fail(name, 0, "likelihoods for group " + std::string(toString(static_cast<HandGroup>(g))) +
                                  " in one situation add up to " + std::to_string(total) + ", not 1");
            }
        }
    }
    return m;
}

PostflopActionModel PostflopActionModel::load(const std::string& path) {
    return parse(readFile(path), baseName(path));
}

double PostflopActionModel::likelihood(PostflopSituation situation, PostflopAction action, HandGroup group) const {
    return std::max(floor_, table_.at({situation, action, group}));
}

}  // namespace poker
