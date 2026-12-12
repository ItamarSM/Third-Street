#include "core/advice/advice.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

#include "core/ranges/range_estimate.h"
#include "core/state/replay.h"
#include "core/strategy/history.h"

namespace poker {

namespace {

std::string percent(double x) {
    std::ostringstream os;
    os << static_cast<long long>(std::llround(x * 100.0)) << "%";
    return os.str();
}

std::string twoDigits(double x) {
    std::ostringstream os;
    os.precision(2);
    os << x;
    return os.str();
}

std::string bigBlinds(Chips chips, Chips bb) {
    std::ostringstream os;
    os.precision(3);
    os << static_cast<double>(chips) / static_cast<double>(bb) << " BB";
    return os.str();
}

// The spot hero is in, shared by both kinds of advice.
struct Spot {
    const HandState& s;
    int hero;
    LegalActions legal;
    Chips bigBlind;
    Chips pot() const { return s.pot(); }
    Chips committed() const { return s.seat(hero).streetCommitted; }
    Chips stack() const { return s.seat(hero).stack; }
};

// Chips hero adds by taking an action at `amount`.
Chips added(const Spot& spot, AdviceAction action, Chips amount) {
    switch (action) {
        case AdviceAction::Call: return amount;
        case AdviceAction::Bet:
        case AdviceAction::Raise:
        case AdviceAction::AllIn: return amount - spot.committed();
        default: return 0;
    }
}

double potFraction(const Spot& spot, AdviceAction action, Chips amount) {
    const Chips pot = spot.pot();
    return pot == 0 ? 0.0 : static_cast<double>(added(spot, action, amount)) / static_cast<double>(pot);
}

// A bet or raise to `to`, made legal: clamped to the minimum and the stack, all-in at the
// stack. Falls back to call or check when raising is not allowed.
std::pair<AdviceAction, Chips> legalRaise(const Spot& spot, Chips to) {
    const LegalActions& l = spot.legal;
    if (l.bet || l.raise) {
        const Chips clamped = std::clamp(to, l.minTo, l.maxTo);
        if (clamped == l.maxTo) {
            return {AdviceAction::AllIn, l.maxTo};
        }
        return {l.bet ? AdviceAction::Bet : AdviceAction::Raise, clamped};
    }
    if (l.allIn && l.maxTo <= spot.s.currentBet) {
        return {AdviceAction::AllIn, l.maxTo};  // calling all-in for less
    }
    if (l.call) return {AdviceAction::Call, l.callAmount};
    return {AdviceAction::Check, 0};
}

std::pair<AdviceAction, Chips> legalOption(const Spot& spot, const ActionFrequency& a) {
    const LegalActions& l = spot.legal;
    switch (a.action) {
        case StrategyAction::Fold:
            // Never fold when checking is free.
            return l.check ? std::pair{AdviceAction::Check, Chips{0}} : std::pair{AdviceAction::Fold, Chips{0}};
        case StrategyAction::Check:
            return l.check ? std::pair{AdviceAction::Check, Chips{0}} : std::pair{AdviceAction::Fold, Chips{0}};
        case StrategyAction::Call:
            return l.call ? std::pair{AdviceAction::Call, l.callAmount} : std::pair{AdviceAction::Check, Chips{0}};
        case StrategyAction::Raise:
            return legalRaise(spot, static_cast<Chips>(std::llround(*a.sizeBB * static_cast<double>(spot.bigBlind))));
        case StrategyAction::AllIn:
            if (l.allIn) return {AdviceAction::AllIn, l.maxTo};
            return l.call ? std::pair{AdviceAction::Call, l.callAmount} : std::pair{AdviceAction::Check, Chips{0}};
    }
    return {AdviceAction::Fold, 0};
}

std::string describeAction(const Spot& spot, AdviceAction action, Chips amount) {
    switch (action) {
        case AdviceAction::Fold: return "fold";
        case AdviceAction::Check: return "check";
        case AdviceAction::Call: return "call " + std::to_string(amount);
        case AdviceAction::Bet: return "bet " + std::to_string(amount);
        case AdviceAction::Raise: return "raise to " + std::to_string(amount) + " (" + bigBlinds(amount, spot.bigBlind) + ")";
        case AdviceAction::AllIn: return "all-in for " + std::to_string(amount);
    }
    return "?";
}

void addEquity(Advice& advice, const EquityResult& eq) {
    advice.equity = eq.equity[0];
    advice.equityExact = eq.exact;
    advice.equityTrials = eq.trials;
    advice.equityStandardError = eq.standardError;
}

Advice fromStrategy(const Spot& spot, const StrategyLookup& r, bool randomPick, Rng& rng) {
    Advice a;
    a.basis = AdviceBasis::StrategyTable;
    a.strategySource = r.source;
    a.strategyTable = r.tableName;
    a.strategyVersion = r.tableVersion;
    a.placeholder = r.source == StrategySource::Placeholder;

    for (const ActionFrequency& f : r.actions) {
        const auto [action, amount] = legalOption(spot, f);
        auto same = std::find_if(a.mix.begin(), a.mix.end(),
                                 [&](const MixOption& m) { return m.action == action && m.amount == amount; });
        if (same != a.mix.end()) {
            same->frequency += f.frequency;
        } else {
            a.mix.push_back({action, amount, f.frequency});
        }
    }
    std::stable_sort(a.mix.begin(), a.mix.end(),
                     [](const MixOption& x, const MixOption& y) { return x.frequency > y.frequency; });

    const MixOption* chosen = &a.mix.front();
    if (randomPick) {
        double x = uniformReal(rng);
        for (const MixOption& m : a.mix) {
            chosen = &m;
            if (x < m.frequency) break;
            x -= m.frequency;
        }
    }
    a.action = chosen->action;
    a.amount = chosen->amount;
    a.potFraction = potFraction(spot, a.action, a.amount);

    const std::string label = r.source == StrategySource::Placeholder   ? "Placeholder chart"
                              : r.source == StrategySource::Approximate ? "Approximate chart (simplified game: no betting after the flop)"
                              : r.source == StrategySource::Imported    ? "Imported chart (" + r.label + ")"
                              : r.label.empty()                         ? "Strategy table"
                                                                        : "Strategy table (" + r.label + ")";
    std::string reason = label + ": " + describeAction(spot, a.action, a.amount) + " with " + r.handClass +
                         " from " + std::string(toString(r.spot.position));
    if (a.mix.size() == 1) {
        reason += " (always)";
    } else {
        reason += " (" + percent(chosen->frequency) + " of the time";
        reason += randomPick ? "; picked at random from the mix)" : "; the most frequent option)";
    }
    a.reason = reason + ".";
    switch (r.source) {
        case StrategySource::Solver: a.confidence = Confidence::High; break;
        case StrategySource::Approximate:
            a.confidence = Confidence::Medium;
            a.confidenceNotes.push_back("approximate strategy table: solved without betting after the flop");
            break;
        case StrategySource::Imported:
            a.confidence = Confidence::Medium;
            a.confidenceNotes.push_back("imported chart, not checked by the app");
            break;
        case StrategySource::Placeholder:
            a.confidence = Confidence::Low;
            a.confidenceNotes.push_back("placeholder strategy table, not solver data");
            break;
    }
    return a;
}

// Hero's equity for one planned action, and how the players still to act were counted.
struct EquityRun {
    EquityResult eq;
    std::vector<std::pair<int, StatEffect>> effects;  // stat effects on the players still to act
    int pending = 0;                // players still to act counted by how often they continue
    std::vector<int> modelledSeats;  // their seats
    bool pendingHeuristic = false;
    bool pendingPlaceholder = false;
};

// The bet or raise hero would make, if hero may bet or raise: a bet of betPotFraction of the pot,
// or a raise to raiseMultiple times the bet; all-in when the stack is short against the pot.
std::optional<std::pair<AdviceAction, Chips>> plannedAggression(const Spot& spot, const AdviceParameters& p,
                                                                Chips effectiveStack) {
    const LegalActions& l = spot.legal;
    if (!(l.bet || l.raise)) return std::nullopt;
    const Chips pot = spot.pot();
    const double spr = pot == 0 ? 0.0 : static_cast<double>(effectiveStack) / static_cast<double>(pot);
    if (spr <= p.jamStackToPot && l.allIn) return std::pair{AdviceAction::AllIn, l.maxTo};
    const Chips to = l.bet ? spot.committed() + static_cast<Chips>(std::llround(p.betPotFraction * static_cast<double>(pot)))
                           : static_cast<Chips>(std::llround(p.raiseMultiple * static_cast<double>(spot.s.currentBet)));
    return legalRaise(spot, to);
}

Event heroEvent(int hero, AdviceAction action, Chips amount) {
    switch (action) {
        case AdviceAction::Bet: return Bet{hero, amount};
        case AdviceAction::Raise: return Raise{hero, amount};
        case AdviceAction::AllIn: return AllIn{hero};
        case AdviceAction::Call: return Call{hero};
        case AdviceAction::Check: return Check{hero};
        case AdviceAction::Fold: return Fold{hero};
    }
    return Fold{hero};
}

// "Mika raises first more often than average: PFR 40% over 10 chances (used 24%, placeholder
// average 18%)."
std::string tendencyText(const PlayerStats& ps, Stat stat, double factor, bool placeholderPriors) {
    const bool more = factor > 1.0;
    std::string what;
    switch (stat) {
        case Stat::Pfr: what = more ? "raises first more often than average" : "raises first less often than average"; break;
        case Stat::Vpip: what = more ? "calls preflop more often than average" : "calls preflop less often than average"; break;
        case Stat::ThreeBet: what = more ? "re-raises more often than average" : "re-raises less often than average"; break;
        case Stat::FoldToThreeBet:
            what = more ? "folds to re-raises less often than average" : "folds to re-raises more often than average";
            break;
        case Stat::Aggression:
            what = more ? "bets and raises after the flop more often than average"
                        : "bets and raises after the flop less often than average";
            break;
        case Stat::FoldToCBet: what = more ? "folds to flop bets more often than average" : "folds to flop bets less often than average"; break;
        default: what = more ? "plays this way more often than average" : "plays this way less often than average"; break;
    }
    const auto i = static_cast<std::size_t>(stat);
    const std::string average = placeholderPriors ? "placeholder average " : "average ";
    std::string detail;
    if (stat == Stat::Vpip) {
        const auto p = static_cast<std::size_t>(Stat::Pfr);
        detail = "VPIP " + percent(ps.counts[i].share()) + ", PFR " + percent(ps.counts[p].share()) + " over " +
                 std::to_string(ps.counts[i].chances) + " hands (calling share used " + percent(ps.shrunk[i] - ps.shrunk[p]) +
                 ", " + average + percent(ps.prior[i] - ps.prior[p]) + ")";
    } else {
        detail = std::string(statLabel(stat)) + " " + percent(ps.counts[i].share()) + " over " +
                 std::to_string(ps.counts[i].chances) + " chances (used " + percent(ps.shrunk[i]) + ", " + average +
                 percent(ps.prior[i]) + ")";
    }
    return ps.name + " " + what + ": " + detail + ".";
}

std::string playersText(int n) { return n == 1 ? "1 player" : std::to_string(n) + " players"; }

// `passive`: hero's equity if hero calls (or checks); `aggressive`: if hero makes the planned bet
// or raise, when hero may. Players still to act in each case count by how often they continue.
Advice fromEquity(const Spot& spot, const EquityRun& passive, const EquityRun* aggressive,
                  const std::optional<std::pair<AdviceAction, Chips>>& planned, int opponents, bool randomRange,
                  bool heuristicRange, bool postflop, const AdviceParameters& p, Chips effectiveStack) {
    Advice a;
    a.basis = AdviceBasis::EquityHeuristic;
    const double e = passive.eq.equity[0];
    const double ea = aggressive ? aggressive->eq.equity[0] : 0.0;
    const int extra = std::max(0, opponents - 1);
    const double betThreshold = p.betEquity + extra * p.perExtraOpponent;
    const double raiseThreshold = p.raiseEquity + extra * p.perExtraOpponent;
    const LegalActions& l = spot.legal;
    const Chips pot = spot.pot();
    const double spr = pot == 0 ? 0.0 : static_cast<double>(effectiveStack) / static_cast<double>(pot);
    const bool canRaise = aggressive && planned;
    bool thresholdDecided = false;
    bool penaltyUsed = false;
    bool usedAggressive = false;
    const std::string facing =
        aggressive && aggressive->pending > 0 ? " (with " + playersText(aggressive->pending) + " facing it counted by how often they continue)" : "";

    std::string why;
    if (l.call) {
        const Chips call = l.callAmount;
        const double required = static_cast<double>(call) / static_cast<double>(pot + call);
        a.requiredEquity = required;
        const bool penalty = postflop && randomRange && p.randomRangeCallPenalty > 0.0;
        const double callThreshold = required + (penalty ? p.randomRangeCallPenalty : 0.0);
        const std::string need = percent(required) + " needed to call " + std::to_string(call) + " into " +
                                 std::to_string(pot);
        const std::string extraNeed =
            penalty ? ", plus " + percent(p.randomRangeCallPenalty) +
                          " because the opponent's range is unknown and equity against any two cards is "
                          "overstated"
                    : "";
        if (canRaise && ea >= raiseThreshold) {
            a.action = planned->first;
            a.amount = planned->second;
            thresholdDecided = true;
            usedAggressive = true;
            why = percent(ea) + " equity if you raise" + facing + " is at least the " + percent(raiseThreshold) +
                  " raise threshold (heuristic)";
        } else if (e >= callThreshold) {
            a.action = AdviceAction::Call;
            a.amount = call;
            penaltyUsed = penalty;
            why = percent(e) + " equity is at least the " + need + extraNeed;
        } else {
            a.action = AdviceAction::Fold;
            penaltyUsed = penalty && e >= required;
            why = percent(e) + " equity is below the " + need + extraNeed;
        }
        if (!usedAggressive && passive.pending > 0) {
            why += "; " + playersText(passive.pending) + " still to act " + (passive.pending == 1 ? "is" : "are") +
                   " counted by how often they continue";
        }
        if (a.action == AdviceAction::Call && call == spot.stack()) {
            a.action = AdviceAction::AllIn;  // the call takes the whole stack
            a.amount = l.maxTo;
        }
    } else {
        thresholdDecided = true;
        if (canRaise && ea >= betThreshold) {
            a.action = planned->first;
            a.amount = planned->second;
            usedAggressive = true;
            why = percent(ea) + " equity if you bet" + facing + " is at least the " + percent(betThreshold) +
                  " bet threshold (heuristic)";
        } else {
            a.action = AdviceAction::Check;
            const double shown = canRaise ? ea : e;
            why = percent(shown) + " equity" + (canRaise ? " if you bet" + facing : std::string()) + " is below the " +
                  percent(betThreshold) + " bet threshold (heuristic)";
        }
    }
    if (a.action == AdviceAction::AllIn && spr <= p.jamStackToPot && thresholdDecided) {
        why += "; stack-to-pot ratio " + twoDigits(spr) + " is at most " + twoDigits(p.jamStackToPot) +
               " (heuristic), so all-in";
    }
    a.potFraction = potFraction(spot, a.action, a.amount);
    const EquityRun& shownRun = usedAggressive || (!l.call && canRaise) ? *aggressive : passive;
    addEquity(a, shownRun.eq);
    std::string head = describeAction(spot, a.action, a.amount);
    head[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(head[0])));
    a.reason = head + ": " + why + ".";

    // Confidence (see docs/architecture.md).
    const bool multiwayPostflop = postflop && opponents > 1;
    const bool precise = shownRun.eq.exact || shownRun.eq.standardError < 0.01;
    const bool pendingUsed = passive.pending > 0 || (aggressive && aggressive->pending > 0);
    if (randomRange) a.confidenceNotes.push_back("an opponent's range is unknown (any two cards)");
    if (heuristicRange) a.confidenceNotes.push_back("heuristic range model");
    if (pendingUsed) a.confidenceNotes.push_back("players still to act were estimated by how often they continue (heuristic)");
    if (l.call && passive.pending > 0) a.confidenceNotes.push_back("chips that players still to act may add are not counted in the pot odds");
    if (multiwayPostflop) a.confidenceNotes.push_back("multiway after the flop has no solved baseline");
    if (thresholdDecided) a.confidenceNotes.push_back("heuristic bet/raise thresholds decided the action");
    if (penaltyUsed) a.confidenceNotes.push_back("heuristic call penalty for an unknown range");
    if (!precise) a.confidenceNotes.push_back("equity estimate is imprecise");
    a.confidence = a.confidenceNotes.empty() && opponents == 1 ? Confidence::Medium : Confidence::Low;
    return a;
}

}  // namespace

std::string_view toString(AdviceAction action) noexcept {
    switch (action) {
        case AdviceAction::Fold: return "fold";
        case AdviceAction::Check: return "check";
        case AdviceAction::Call: return "call";
        case AdviceAction::Bet: return "bet";
        case AdviceAction::Raise: return "raise";
        case AdviceAction::AllIn: return "all-in";
    }
    return "?";
}

std::string_view toString(Confidence confidence) noexcept {
    switch (confidence) {
        case Confidence::Low: return "low";
        case Confidence::Medium: return "medium";
        case Confidence::High: return "high";
    }
    return "?";
}

std::optional<Advice> advise(const AdviceInput& input, Rng& rng) {
    const ReplayResult rep = replay(input.table, input.events);
    if (rep.conflict) {
        return std::nullopt;
    }
    const HandState& s = rep.state;
    const int hero = input.table.config.heroSeat;
    if (!s.toAct || *s.toAct != hero || !s.heroCards || !s.seat(hero).position) {
        return std::nullopt;
    }
    const Spot spot{s, hero, s.legalActions(), input.table.config.stakes.bigBlind};
    const bool postflop = s.street != Street::Preflop;

    // Opponents' ranges, and hero's equity against them.
    const RangeModel rangeModel{input.strategy, input.preflopOrder, input.preflopWidths, input.postflopModel,
                                &input.stats};
    const std::vector<OpponentRange> estimated = estimateOpponentRanges(input.table, input.events, hero, rangeModel);

    // Equity for one planned hero action: opponents who would still have to answer a bet after it
    // count by how often they continue; the others are full opponents.
    const auto runEquity = [&](const Event& heroAction, std::uint64_t samples) {
        std::vector<Event> events(input.events.begin(), input.events.end());
        events.push_back(heroAction);
        const std::vector<PendingPlayer> pending = playersYetToAct(input.table, events, hero, rangeModel);
        EquityRun run;
        std::vector<Range> active;
        std::vector<PendingOpponent> folding;
        for (const OpponentRange& r : estimated) {
            const auto it = std::find_if(pending.begin(), pending.end(), [&](const PendingPlayer& p) { return p.seat == r.seat; });
            if (it == pending.end() || it->basis == RangeBasis::Fallback) {
                active.push_back(r.range);
                continue;
            }
            folding.push_back({r.range, it->stay});
            for (const StatEffect& e : it->statEffects) run.effects.push_back({r.seat, e});
            run.modelledSeats.push_back(r.seat);
            run.pendingHeuristic = run.pendingHeuristic || it->basis == RangeBasis::Heuristic;
            run.pendingPlaceholder = run.pendingPlaceholder || it->placeholder;
        }
        run.pending = static_cast<int>(folding.size());
        EquityOptions options = input.equityOptions;
        options.samples = samples;
        run.eq = folding.empty() ? computeEquity(*s.heroCards, active, s.board, CardSet{}, options, rng)
                                 : computeEquityWithPending(*s.heroCards, active, folding, s.board, CardSet{}, samples, rng);
        return run;
    };
    const auto planned = plannedAggression(spot, input.parameters, s.effectiveStack(hero));

    std::optional<StrategyLookup> lookup;
    if (!postflop && input.strategy) {
        const double stackBB = static_cast<double>(s.startingEffectiveStack(hero)) /
                               static_cast<double>(spot.bigBlind);
        lookup = input.strategy->lookup({s.playersDealt, *s.seat(hero).position, stackBB,
                                         preflopHistory(input.table, input.events), *s.heroCards,
                                         preflopSteps(input.table, input.events)});
    }
    // Two runs (call or check, and the planned bet or raise) share the time budget of one.
    const bool twoRuns = !lookup && planned.has_value();
    const std::uint64_t samples =
        twoRuns ? std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::llround(
                                                 static_cast<double>(input.equityOptions.samples) * input.parameters.twoRunSampleShare)))
                : input.equityOptions.samples;
    const EquityRun passive = runEquity(spot.legal.call ? Event{Call{hero}} : Event{Check{hero}}, samples);
    std::optional<EquityRun> aggressive;
    if (twoRuns) aggressive = runEquity(heroEvent(hero, planned->first, planned->second), samples);
    const EquityResult& eq = passive.eq;

    bool randomRange = false;
    bool heuristicRange = passive.pendingHeuristic || (aggressive && aggressive->pendingHeuristic);
    bool placeholderRange = passive.pendingPlaceholder || (aggressive && aggressive->pendingPlaceholder);
    // An opponent's all-in read with the width for any raise (no size or depth in the widths).
    bool allInBySize = false;
    for (const OpponentRange& r : estimated) {
        for (const RangeStep& step : r.steps) {
            allInBySize = allInBySize || (!step.undone && step.action.ends_with(kAllInBySize));
        }
    }
    for (const OpponentRange& r : estimated) {
        const bool modelled = std::find(passive.modelledSeats.begin(), passive.modelledSeats.end(), r.seat) != passive.modelledSeats.end();
        randomRange = randomRange || (r.basis == RangeBasis::Fallback && !modelled);
        heuristicRange = heuristicRange || r.basis == RangeBasis::Heuristic;
        placeholderRange = placeholderRange || r.placeholder;
    }

    Advice advice;
    if (lookup) {
        advice = fromStrategy(spot, *lookup, input.randomPick, rng);
        addEquity(advice, eq);
        if (spot.legal.call) {
            advice.requiredEquity = static_cast<double>(spot.legal.callAmount) /
                                    static_cast<double>(spot.pot() + spot.legal.callAmount);
        }
    } else {
        advice = fromEquity(spot, passive, aggressive ? &*aggressive : nullptr, planned,
                            static_cast<int>(estimated.size()), randomRange, heuristicRange, postflop, input.parameters,
                            s.effectiveStack(hero));
        if (!postflop && input.strategy) {
            advice.confidenceNotes.push_back("this spot is not in the strategy table");
        }
        if (allInBySize) {
            advice.confidenceNotes.push_back(
                "an opponent's all-in was read as any raise: its size and the stack depth are not modelled (placeholder widths)");
        }
    }
    // The opponent tendency that moved a range the most (M8a), if it moved it enough to name.
    {
        // `strongest` is any effect (for the confidence note); `named` only one with enough chances.
        const StatsLimits& limits = input.stats.limits;
        std::optional<std::pair<int, StatEffect>> strongest;
        std::optional<std::pair<int, StatEffect>> named;
        const auto consider = [&](int seat, const StatEffect& e) {
            const auto stronger = [&](const std::optional<std::pair<int, StatEffect>>& than) {
                return !than || std::abs(std::log(e.factor)) > std::abs(std::log(than->second.factor));
            };
            if (stronger(strongest)) strongest = {seat, e};
            const PlayerStats* ps = input.stats.forSeat(seat);
            const bool enough = ps && ps->counts[static_cast<std::size_t>(e.stat)].chances >= limits.tendencyMinChances;
            if (enough && stronger(named)) named = {seat, e};
        };
        for (const OpponentRange& r : estimated) {
            for (const StatEffect& e : r.statEffects) consider(r.seat, e);
        }
        for (const auto& [seat, e] : passive.effects) consider(seat, e);
        if (aggressive) {
            for (const auto& [seat, e] : aggressive->effects) consider(seat, e);
        }
        if (strongest) {
            advice.confidenceNotes.push_back(std::string("opponent stats shifted the ranges (shrunk toward ") +
                                             (limits.placeholderPriors ? "placeholder priors)" : "priors)"));
            if (limits.placeholderPriors) placeholderRange = true;
        }
        if (named) {
            const PlayerStats* ps = input.stats.forSeat(named->first);
            const double f = named->second.factor;
            if (ps && std::max(f, 1.0 / f) >= limits.tendencyMinFactor) {
                advice.tendency = tendencyText(*ps, named->second.stat, f, limits.placeholderPriors);
            }
        }
    }
    if (placeholderRange) {
        advice.placeholder = true;
        if (advice.basis == AdviceBasis::StrategyTable) {
            // The action comes from the table; only the equity shown used these ranges, so the
            // table's confidence stands (the flag and the note still say placeholder data is shown).
            advice.confidenceNotes.push_back("opponent ranges use placeholder data (the equity shown; not the action)");
        } else {
            advice.confidenceNotes.push_back("opponent ranges use placeholder data");
            advice.confidence = Confidence::Low;
        }
    }
    return advice;
}

}  // namespace poker
