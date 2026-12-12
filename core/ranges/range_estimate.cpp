#include "core/ranges/range_estimate.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "core/ranges/hand_groups.h"
#include "core/state/replay.h"
#include "core/state/rules.h"
#include "core/strategy/hand_class.h"
#include "core/strategy/history.h"

namespace poker {

namespace {

constexpr double kEmptyShare = 1e-6;

// What an opponent did, as the models see it.
enum class Kind { Check, Call, Raise };

struct Observation {
    int seat;
    Kind kind;
    Chips added;      // chips the action put in
    Chips potBefore;  // pot before the action
    Chips toCall;     // what the seat faced
};

std::optional<Observation> observe(const HandState& s, const Event& event) {
    int seat = -1;
    std::optional<Kind> kind;
    Chips to = 0;
    if (const auto* e = std::get_if<Check>(&event)) { seat = e->seat; kind = Kind::Check; }
    else if (const auto* e = std::get_if<Call>(&event)) { seat = e->seat; kind = Kind::Call; }
    else if (const auto* e = std::get_if<Bet>(&event)) { seat = e->seat; kind = Kind::Raise; to = e->to; }
    else if (const auto* e = std::get_if<Raise>(&event)) { seat = e->seat; kind = Kind::Raise; to = e->to; }
    else if (const auto* e = std::get_if<AllIn>(&event)) { seat = e->seat; }
    if (seat < 0 || seat >= s.config.seatCount || s.toAct != seat) return std::nullopt;
    const SeatState& me = s.seat(seat);
    const Chips maxTo = me.streetCommitted + me.stack;
    if (std::holds_alternative<AllIn>(event)) {
        kind = maxTo > s.currentBet ? Kind::Raise : Kind::Call;
        to = maxTo;
    }
    const Chips toCall = s.amountToCall(seat);
    const Chips added = *kind == Kind::Raise ? to - me.streetCommitted : *kind == Kind::Call ? toCall : 0;
    return Observation{seat, *kind, added, s.pot(), toCall};
}

double frequencyOf(const StrategyLookup& r, Kind kind, bool allIn) {
    double f = 0.0;
    for (const ActionFrequency& a : r.actions) {
        const bool match = (kind == Kind::Check && a.action == StrategyAction::Check) ||
                           (kind == Kind::Call && a.action == StrategyAction::Call) ||
                           (kind == Kind::Raise && (a.action == StrategyAction::Raise ||
                                                    (allIn && a.action == StrategyAction::AllIn)));
        if (match) f += a.frequency;
    }
    return f;
}

// How much of the slice [from, to) of the hand order lies inside [lo, hi), with edges blended
// linearly over `soft` on each side; measured at the slice's middle.
double inBand(std::pair<double, double> slice, double lo, double hi, double soft) {
    if (hi <= lo) return 0.0;
    const double x = 0.5 * (slice.first + slice.second);
    const auto ramp = [&](double edge) {  // 1 below the edge, 0 above, linear in between
        if (soft <= 0.0) return x < edge ? 1.0 : 0.0;
        return std::clamp((edge + soft - x) / (2.0 * soft), 0.0, 1.0);
    };
    const double below = ramp(hi);
    const double aboveLo = lo <= 0.0 ? 1.0 : 1.0 - ramp(lo);
    return std::clamp(below * aboveLo, 0.0, 1.0);
}

void noteEffect(std::vector<StatEffect>& effects, Stat stat, double factor) {
    if (factor == 1.0) return;
    for (StatEffect& e : effects) {
        if (e.stat == stat) {
            if (std::abs(std::log(factor)) > std::abs(std::log(e.factor))) e.factor = factor;
            return;
        }
    }
    effects.push_back({stat, factor});
}

// Preflop widths for a player with stats (see RangeModel::stats).
PreflopWidth adjustWidth(PreflopWidth w, const PlayerStats* ps, const StatsLimits& limits, int raises, bool firstRaiser,
                         std::vector<StatEffect>& effects) {
    if (!ps) return w;
    const double call = callFactor(*ps, limits);
    if (raises >= 2 && firstRaiser) {
        const auto f = static_cast<std::size_t>(Stat::FoldToThreeBet);
        const double prior = 1.0 - ps->prior[f];
        double cont = prior > 0.0 ? (1.0 - ps->shrunk[f]) / prior : 1.0;
        const double m = std::max(1.0, limits.maxFactor);
        cont = std::clamp(cont, 1.0 / m, m);
        w.raise *= cont;
        w.call *= cont;
        noteEffect(effects, Stat::FoldToThreeBet, cont);
    } else {
        const Stat stat = raises == 0 ? Stat::Pfr : Stat::ThreeBet;
        const double raise = statFactor(*ps, stat, limits);
        w.raise *= raise;
        w.call *= call;
        noteEffect(effects, stat, raise);
        noteEffect(effects, Stat::Vpip, call);
    }
    w.raise = std::clamp(w.raise, 0.0, 1.0);
    w.call = std::clamp(w.call, 0.0, 1.0 - w.raise);
    return w;
}

// A postflop likelihood for a player with stats (see RangeModel::stats).
double adjustedLikelihood(const PostflopActionModel& pm, PostflopSituation situation, PostflopAction action, HandGroup group,
                          Street street, const PlayerStats* ps, const StatsLimits& limits, std::vector<StatEffect>* effects) {
    if (!ps) return pm.likelihood(situation, action, group);
    const bool facing = situation != PostflopSituation::NoBet;
    const std::array<PostflopAction, 3> actions =
        facing ? std::array{PostflopAction::Fold, PostflopAction::Call, PostflopAction::Raise}
               : std::array{PostflopAction::Check, PostflopAction::BetSmall, PostflopAction::BetLarge};
    const bool weak = group != HandGroup::StrongMade && group != HandGroup::StrongDraw;
    const double aggression = statFactor(*ps, Stat::Aggression, limits);
    const double fold = facing && street == Street::Flop ? statFactor(*ps, Stat::FoldToCBet, limits) : 1.0;
    // Note stats: river bets with air (bluffs), and strong flop hands checked or called (slow-plays).
    const double bluff = street == Street::River && group == HandGroup::Air ? noteFactor(*ps, NoteStat::RiverBluff, limits) : 1.0;
    const double slow = street == Street::Flop && group == HandGroup::StrongMade ? noteFactor(*ps, NoteStat::SlowPlay, limits) : 1.0;
    std::array<double, 3> w{};
    double sum = 0.0;
    for (std::size_t i = 0; i < 3; ++i) {
        const PostflopAction a = actions[i];
        w[i] = pm.likelihood(situation, a, group);
        const bool aggressive = a == PostflopAction::BetSmall || a == PostflopAction::BetLarge || a == PostflopAction::Raise;
        if (aggressive && weak) w[i] *= aggression;
        if (aggressive) w[i] *= bluff;
        if (a == PostflopAction::Check || a == PostflopAction::Call) w[i] *= slow;
        if (a == PostflopAction::Fold) w[i] *= fold;
        sum += w[i];
    }
    if (effects) {
        if (weak) noteEffect(*effects, Stat::Aggression, aggression);
        noteEffect(*effects, Stat::FoldToCBet, fold);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (actions[i] == action) return std::max(pm.floor(), w[i] / sum);
    }
    return pm.likelihood(situation, action, group);
}

struct Estimate {
    Range range = Range::random();
    std::vector<RangeStep> steps;
    bool heuristic = false;
    bool table = false;
    std::optional<StrategySource> source;
    bool placeholder = false;
    std::vector<StatEffect> effects;
};

// Multiplies every weight by `likelihood(combo)`; undoes the step if almost nothing is left.
template <class F>
void narrow(Estimate& est, std::size_t index, std::string model, std::string action, F&& likelihood) {
    const double before = est.range.totalWeight();
    Range next = est.range;
    for (int c = 0; c < kComboCount; ++c) {
        if (next.weight(c) > 0.0) next.setWeight(c, next.weight(c) * likelihood(c));
    }
    const double after = next.totalWeight();
    const bool undo = before <= 0.0 || after < kEmptyShare * before;
    if (!undo) est.range = next;
    est.steps.push_back({index, std::move(model), std::move(action), undo ? 1.0 : after / before, undo});
}

std::string raiseName(int raisesBefore) {
    switch (raisesBefore) {
        case 0: return "open";
        case 1: return "3bet";
        case 2: return "4bet";
        default: return "5bet";
    }
}

}  // namespace

std::string_view toString(RangeBasis basis) noexcept {
    switch (basis) {
        case RangeBasis::Table: return "table";
        case RangeBasis::Heuristic: return "heuristic";
        case RangeBasis::Fallback: return "fallback";
    }
    return "?";
}

std::vector<OpponentRange> estimateOpponentRanges(const TableState& table, std::span<const Event> events,
                                                  int heroSeat, const RangeModel& model) {
    const ReplayResult full = replay(table, events);
    std::map<int, Estimate> estimates;
    if (!(full.conflict && !full.conflict->eventIndex)) {
        HandState s = startHand(table, full.state.overrides);
        const double bigBlind = static_cast<double>(table.config.stakes.bigBlind);
        int raises = 0;  // preflop raises so far
        int firstRaiser = -1;
        const StatsLimits limits = model.stats ? model.stats->limits : StatsLimits{};
        std::optional<std::array<std::optional<HandGroup>, kComboCount>> groups;
        std::size_t groupsBoard = 0;

        for (std::size_t i = 0; i < events.size(); ++i) {
            const Event& event = events[i];
            const auto seen = observe(s, event);
            if (seen && seen->seat != heroSeat && s.seat(seen->seat).position) {
                Estimate& est = estimates[seen->seat];
                const bool allIn = std::holds_alternative<AllIn>(event);
                if (s.street == Street::Preflop) {
                    const Position position = *s.seat(seen->seat).position;
                    const double stackBB = static_cast<double>(s.startingEffectiveStack(seen->seat)) / bigBlind;
                    const std::string history = preflopHistory(table, events, i);
                    const std::vector<HistoryStep> steps = preflopSteps(table, events, i);
                    bool usedTable = false;
                    if (model.strategy) {
                        // The spot must cover every hand still in the range, or the table is not used.
                        std::array<double, kComboCount> f{};
                        std::optional<StrategySource> answeredBy;  // the table that answered (a combined table has two)
                        bool covered = true;
                        for (int c = 0; c < kComboCount && covered; ++c) {
                            if (est.range.weight(c) == 0.0) continue;
                            const auto r = model.strategy->lookup(
                                {s.playersDealt, position, stackBB, history, {comboHigh(c), comboLow(c)}, steps});
                            if (!r) covered = false;
                            else {
                                f[static_cast<std::size_t>(c)] = frequencyOf(*r, seen->kind, allIn);
                                answeredBy = r->source;
                            }
                        }
                        if (covered) {
                            usedTable = true;
                            narrow(est, i, "strategy table",
                                   seen->kind == Kind::Raise ? raiseName(raises) : seen->kind == Kind::Call ? "call" : "check",
                                   [&](int c) { return f[static_cast<std::size_t>(c)]; });
                            est.table = true;
                            est.source = answeredBy.value_or(model.strategy->info().source);
                            est.placeholder = est.placeholder || *est.source == StrategySource::Placeholder;
                        }
                    }
                    if (!usedTable && model.order && model.widths) {
                        const PlayerStats* ps = model.stats ? model.stats->forSeat(seen->seat) : nullptr;
                        const PreflopWidth w = adjustWidth(model.widths->lookup(s.playersDealt, position, raises), ps, limits,
                                                           raises, firstRaiser == seen->seat, est.effects);
                        const double soft = model.widths->softness();
                        const int players = s.playersDealt;
                        const auto bandFor = [&](int c, Kind kind) {
                            const auto slice = model.order->slice(players, handClass(comboHigh(c), comboLow(c)));
                            if (kind == Kind::Raise) return inBand(slice, 0.0, w.raise, soft);
                            if (kind == Kind::Call) return inBand(slice, w.raise, w.raise + w.call, soft);
                            return 1.0 - inBand(slice, 0.0, w.raise, soft);  // check: did not raise
                        };
                        // An all-in that raises is read with the width for any raise at that point:
                        // its size and the stack depth are not modelled. The step says so.
                        const std::string name = seen->kind == Kind::Raise ? raiseName(raises) + (allIn ? std::string(kAllInBySize) : "")
                                                 : seen->kind == Kind::Call ? (raises == 0 ? "limp" : "call")
                                                                            : "check";
                        narrow(est, i, "preflop widths", name, [&](int c) { return bandFor(c, seen->kind); });
                        est.heuristic = true;
                        est.placeholder = est.placeholder || model.widths->placeholder();
                    }
                } else if (model.postflop) {
                    if (!groups || groupsBoard != s.board.size()) {
                        groups = groupCombos(s.board, *model.postflop);
                        groupsBoard = s.board.size();
                    }
                    const PostflopActionModel& pm = *model.postflop;
                    const double pot = static_cast<double>(seen->potBefore);
                    PostflopSituation situation = PostflopSituation::NoBet;
                    if (seen->toCall > 0) {
                        const double facedShare = static_cast<double>(seen->toCall) / std::max(1.0, pot - static_cast<double>(seen->toCall));
                        situation = facedShare <= pm.smallBet() ? PostflopSituation::FacingSmall
                                                                : PostflopSituation::FacingLarge;
                    }
                    PostflopAction action = PostflopAction::Check;
                    std::string name = "check";
                    if (seen->kind == Kind::Call) {
                        action = PostflopAction::Call;
                        name = "call";
                    } else if (seen->kind == Kind::Raise) {
                        if (situation == PostflopSituation::NoBet) {
                            const bool small = static_cast<double>(seen->added) <= pm.smallBet() * pot;
                            action = small ? PostflopAction::BetSmall : PostflopAction::BetLarge;
                            name = small ? "bet_small" : "bet_large";
                        } else {
                            action = PostflopAction::Raise;
                            name = "raise";
                        }
                    }
                    const auto& g = *groups;
                    const PlayerStats* ps = model.stats ? model.stats->forSeat(seen->seat) : nullptr;
                    std::array<double, 6> byGroup{};
                    for (int gi = 0; gi < 6; ++gi) {
                        byGroup[static_cast<std::size_t>(gi)] =
                            adjustedLikelihood(pm, situation, action, static_cast<HandGroup>(gi), s.street, ps, limits, &est.effects);
                    }
                    narrow(est, i, "postflop likelihoods", name, [&](int c) {
                        const auto group = g[static_cast<std::size_t>(c)];
                        return group ? byGroup[static_cast<std::size_t>(*group)] : 0.0;
                    });
                    est.heuristic = true;
                    est.placeholder = est.placeholder || pm.placeholder();
                }
            }
            if (s.street == Street::Preflop && seen && seen->kind == Kind::Raise) {
                if (firstRaiser < 0) firstRaiser = seen->seat;
                ++raises;
            }
            if (applyEvent(s, event)) {
                break;  // illegal from here on
            }
        }
    }

    std::vector<OpponentRange> out;
    const HandState& end = full.state;
    for (int seat = 0; seat < end.config.seatCount; ++seat) {
        if (seat == heroSeat || !end.seat(seat).dealtIn || end.seat(seat).folded) continue;
        const auto it = estimates.find(seat);
        if (it == estimates.end() || it->second.steps.empty()) {
            out.push_back({seat, Range::random(), RangeBasis::Fallback, std::nullopt, false, {}, {}});
            continue;
        }
        const Estimate& e = it->second;
        const bool undone = std::any_of(e.steps.begin(), e.steps.end(), [](const RangeStep& s) { return s.undone; });
        const RangeBasis basis = (e.heuristic || undone) ? RangeBasis::Heuristic : RangeBasis::Table;
        out.push_back({seat, e.range, basis, e.source, e.placeholder, e.steps, e.effects});
    }
    return out;
}

std::vector<PendingPlayer> playersYetToAct(const TableState& table, std::span<const Event> events, int heroSeat,
                                           const RangeModel& model) {
    const ReplayResult full = replay(table, events);
    if (full.conflict) return {};
    const HandState& end = full.state;
    if (end.complete || end.street == Street::Showdown) return {};

    // Preflop raises so far (hero's included), as the widths model counts them.
    int raises = 0;
    int firstRaiser = -1;
    {
        HandState s = startHand(table, full.state.overrides);
        for (const Event& event : full.events) {
            const auto seen = observe(s, event);
            if (s.street == Street::Preflop && seen && seen->kind == Kind::Raise) {
                if (firstRaiser < 0) firstRaiser = seen->seat;
                ++raises;
            }
            if (applyEvent(s, event)) break;
        }
    }
    const StatsLimits limits = model.stats ? model.stats->limits : StatsLimits{};

    std::optional<std::array<std::optional<HandGroup>, kComboCount>> groups;
    std::vector<PendingPlayer> out;
    for (int seat = 0; seat < end.config.seatCount; ++seat) {
        const SeatState& st = end.seat(seat);
        if (seat == heroSeat || !st.dealtIn || st.folded || st.allIn || end.amountToCall(seat) <= 0) continue;
        PendingPlayer p{seat, {}, RangeBasis::Fallback, false, {}};
        p.stay.fill(1.0);
        const PlayerStats* ps = model.stats ? model.stats->forSeat(seat) : nullptr;
        if (end.street == Street::Preflop && st.position) {
            bool usedTable = false;
            if (model.strategy) {
                const double stackBB = static_cast<double>(end.startingEffectiveStack(seat)) /
                                       static_cast<double>(table.config.stakes.bigBlind);
                const std::string history = preflopHistory(table, events);
                const std::vector<HistoryStep> steps = preflopSteps(table, events);
                std::array<double, kComboCount> stay{};
                std::optional<StrategySource> answeredBy;
                bool covered = true;
                for (int c = 0; c < kComboCount && covered; ++c) {
                    const auto r = model.strategy->lookup({end.playersDealt, *st.position, stackBB, history, {comboHigh(c), comboLow(c)}, steps});
                    if (!r) {
                        covered = false;
                        break;
                    }
                    answeredBy = r->source;
                    double fold = 0.0;
                    for (const ActionFrequency& a : r->actions) fold += a.action == StrategyAction::Fold ? a.frequency : 0.0;
                    stay[static_cast<std::size_t>(c)] = std::clamp(1.0 - fold, 0.0, 1.0);
                }
                if (covered) {
                    p.stay = stay;
                    p.basis = RangeBasis::Table;
                    p.placeholder = answeredBy.value_or(model.strategy->info().source) == StrategySource::Placeholder;
                    usedTable = true;
                }
            }
            if (!usedTable && model.order && model.widths) {
                const PreflopWidth w = adjustWidth(model.widths->lookup(end.playersDealt, *st.position, raises), ps, limits, raises,
                                                   firstRaiser == seat, p.statEffects);
                const double soft = model.widths->softness();
                for (int c = 0; c < kComboCount; ++c) {
                    const auto slice = model.order->slice(end.playersDealt, handClass(comboHigh(c), comboLow(c)));
                    p.stay[static_cast<std::size_t>(c)] = inBand(slice, 0.0, w.raise + w.call, soft);
                }
                p.basis = RangeBasis::Heuristic;
                p.placeholder = model.widths->placeholder();
            }
        } else if (end.street != Street::Preflop && model.postflop) {
            const PostflopActionModel& pm = *model.postflop;
            if (!groups) groups = groupCombos(end.board, pm);
            const double toCall = static_cast<double>(end.amountToCall(seat));
            const double potBefore = std::max(1.0, static_cast<double>(end.pot()) - toCall);
            const PostflopSituation situation =
                toCall / potBefore <= pm.smallBet() ? PostflopSituation::FacingSmall : PostflopSituation::FacingLarge;
            std::array<double, 6> foldByGroup{};
            for (int gi = 0; gi < 6; ++gi) {
                foldByGroup[static_cast<std::size_t>(gi)] = adjustedLikelihood(pm, situation, PostflopAction::Fold,
                                                                               static_cast<HandGroup>(gi), end.street, ps, limits, &p.statEffects);
            }
            for (int c = 0; c < kComboCount; ++c) {
                const auto group = (*groups)[static_cast<std::size_t>(c)];
                p.stay[static_cast<std::size_t>(c)] = group ? 1.0 - foldByGroup[static_cast<std::size_t>(*group)] : 0.0;
            }
            p.basis = RangeBasis::Heuristic;
            p.placeholder = pm.placeholder();
        }
        out.push_back(p);
    }
    return out;
}

}  // namespace poker
