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

    const std::string label = r.source == StrategySource::Placeholder ? "Placeholder chart" : "Strategy table";
    std::string reason = label + ": " + describeAction(spot, a.action, a.amount) + " with " + r.handClass +
                         " from " + std::string(toString(r.spot.position));
    if (a.mix.size() == 1) {
        reason += " (always)";
    } else {
        reason += " (" + percent(chosen->frequency) + " of the time";
        reason += randomPick ? "; picked at random from the mix)" : "; the most frequent option)";
    }
    a.reason = reason + ".";
    if (r.source == StrategySource::Solver) {
        a.confidence = Confidence::High;
    } else {
        a.confidence = Confidence::Low;
        a.confidenceNotes.push_back("placeholder strategy table, not solver data");
    }
    return a;
}

Advice fromEquity(const Spot& spot, const EquityResult& eq, int opponents, bool randomRange, bool heuristicRange, bool postflop,
                  const AdviceParameters& p, Chips effectiveStack) {
    Advice a;
    a.basis = AdviceBasis::EquityHeuristic;
    const double e = eq.equity[0];
    const int extra = std::max(0, opponents - 1);
    const double betThreshold = p.betEquity + extra * p.perExtraOpponent;
    const double raiseThreshold = p.raiseEquity + extra * p.perExtraOpponent;
    const LegalActions& l = spot.legal;
    const Chips pot = spot.pot();
    const double spr = pot == 0 ? 0.0 : static_cast<double>(effectiveStack) / static_cast<double>(pot);
    const bool canRaise = l.bet || l.raise;
    bool thresholdDecided = false;
    bool penaltyUsed = false;

    // A bet or raise, all-in when the stack is short against the pot.
    const auto aggressive = [&](Chips to) {
        if (spr <= p.jamStackToPot && l.allIn) {
            return std::pair{AdviceAction::AllIn, l.maxTo};
        }
        return legalRaise(spot, to);
    };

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
        if (e >= raiseThreshold && canRaise) {
            const auto [action, amount] = aggressive(
                static_cast<Chips>(std::llround(p.raiseMultiple * static_cast<double>(spot.s.currentBet))));
            a.action = action;
            a.amount = amount;
            thresholdDecided = true;
            why = percent(e) + " equity is at least the " + percent(raiseThreshold) + " raise threshold (heuristic)";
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
        if (a.action == AdviceAction::Call && call == spot.stack()) {
            a.action = AdviceAction::AllIn;  // the call takes the whole stack
            a.amount = l.maxTo;
        }
    } else {
        thresholdDecided = true;
        if (e >= betThreshold && canRaise) {
            const Chips to = l.bet ? spot.committed() + static_cast<Chips>(std::llround(p.betPotFraction * static_cast<double>(pot)))
                                   : static_cast<Chips>(std::llround(p.raiseMultiple * static_cast<double>(spot.s.currentBet)));
            const auto [action, amount] = aggressive(to);
            a.action = action;
            a.amount = amount;
            why = percent(e) + " equity is at least the " + percent(betThreshold) + " bet threshold (heuristic)";
        } else {
            a.action = AdviceAction::Check;
            why = percent(e) + " equity is below the " + percent(betThreshold) + " bet threshold (heuristic)";
        }
    }
    if (a.action == AdviceAction::AllIn && spr <= p.jamStackToPot && thresholdDecided) {
        why += "; stack-to-pot ratio " + twoDigits(spr) + " is at most " + twoDigits(p.jamStackToPot) +
               " (heuristic), so all-in";
    }
    a.potFraction = potFraction(spot, a.action, a.amount);
    addEquity(a, eq);
    std::string head = describeAction(spot, a.action, a.amount);
    head[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(head[0])));
    a.reason = head + ": " + why + ".";

    // Confidence (see docs/architecture.md).
    const bool multiwayPostflop = postflop && opponents > 1;
    const bool precise = eq.exact || eq.standardError < 0.01;
    if (randomRange) a.confidenceNotes.push_back("an opponent's range is unknown (any two cards)");
    if (heuristicRange) a.confidenceNotes.push_back("heuristic range model");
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
    std::vector<Range> ranges;
    bool randomRange = false;
    bool heuristicRange = false;
    bool placeholderRange = false;
    for (const OpponentRange& r : estimated) {
        ranges.push_back(r.range);
        randomRange = randomRange || r.basis == RangeBasis::Fallback;
        heuristicRange = heuristicRange || r.basis == RangeBasis::Heuristic;
        placeholderRange = placeholderRange || r.placeholder;
    }
    const EquityResult eq = computeEquity(*s.heroCards, ranges, s.board, CardSet{}, input.equityOptions, rng);

    Advice advice;
    std::optional<StrategyLookup> lookup;
    if (!postflop && input.strategy) {
        const double stackBB = static_cast<double>(s.startingEffectiveStack(hero)) /
                               static_cast<double>(spot.bigBlind);
        lookup = input.strategy->lookup({s.playersDealt, *s.seat(hero).position, stackBB,
                                         preflopHistory(input.table, input.events), *s.heroCards});
    }
    if (lookup) {
        advice = fromStrategy(spot, *lookup, input.randomPick, rng);
        addEquity(advice, eq);
        if (spot.legal.call) {
            advice.requiredEquity = static_cast<double>(spot.legal.callAmount) /
                                    static_cast<double>(spot.pot() + spot.legal.callAmount);
        }
    } else {
        advice = fromEquity(spot, eq, static_cast<int>(estimated.size()), randomRange, heuristicRange, postflop,
                            input.parameters, s.effectiveStack(hero));
        if (!postflop && input.strategy) {
            advice.confidenceNotes.push_back("this spot is not in the strategy table");
        }
    }
    if (placeholderRange) {
        advice.placeholder = true;
        advice.confidenceNotes.push_back("opponent ranges use placeholder data");
        advice.confidence = Confidence::Low;
    }
    return advice;
}

}  // namespace poker
