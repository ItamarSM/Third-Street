#include "core/ranges/range_estimate.h"

#include <map>

#include "core/state/replay.h"
#include "core/state/rules.h"
#include "core/strategy/history.h"

namespace poker {

namespace {

enum class Observed { Check, Call, Raise, AllInRaise };

double frequencyOf(const StrategyLookup& r, Observed observed) {
    double f = 0.0;
    for (const ActionFrequency& a : r.actions) {
        const bool match =
            (observed == Observed::Check && a.action == StrategyAction::Check) ||
            (observed == Observed::Call && a.action == StrategyAction::Call) ||
            (observed == Observed::Raise && a.action == StrategyAction::Raise) ||
            (observed == Observed::AllInRaise &&
             (a.action == StrategyAction::Raise || a.action == StrategyAction::AllIn));
        if (match) {
            f += a.frequency;
        }
    }
    return f;
}

struct Estimate {
    Range range = Range::random();
    bool acted = false;
    bool missing = false;  // an action was not found in the table
};

}  // namespace

std::vector<OpponentRange> estimateOpponentRanges(const TableState& table, std::span<const Event> events,
                                                  int heroSeat, const StrategyTable* strategy) {
    const ReplayResult full = replay(table, events);
    std::map<int, Estimate> estimates;

    if (strategy && !(full.conflict && !full.conflict->eventIndex)) {
        HandState s = startHand(table, full.state.overrides);
        const double bigBlind = static_cast<double>(table.config.stakes.bigBlind);
        for (std::size_t i = 0; i < events.size(); ++i) {
            const Event& event = events[i];
            if (std::holds_alternative<Board>(event)) {
                break;
            }
            std::optional<Observed> observed;
            int seat = -1;
            if (const auto* e = std::get_if<Check>(&event)) {
                seat = e->seat;
                observed = Observed::Check;
            } else if (const auto* e = std::get_if<Call>(&event)) {
                seat = e->seat;
                observed = Observed::Call;
            } else if (const auto* e = std::get_if<Bet>(&event)) {
                seat = e->seat;
                observed = Observed::Raise;
            } else if (const auto* e = std::get_if<Raise>(&event)) {
                seat = e->seat;
                observed = Observed::Raise;
            } else if (const auto* e = std::get_if<AllIn>(&event)) {
                seat = e->seat;
                if (seat >= 0 && seat < s.config.seatCount) {
                    const SeatState& me = s.seat(seat);
                    observed = me.streetCommitted + me.stack > s.currentBet ? Observed::AllInRaise : Observed::Call;
                }
            }
            if (observed && seat != heroSeat && seat >= 0 && seat < s.config.seatCount &&
                s.toAct == seat && s.seat(seat).position) {
                Estimate& est = estimates[seat];
                est.acted = true;
                const std::string history = preflopHistory(table, events, i);
                const double stackBB = static_cast<double>(s.startingEffectiveStack(seat)) / bigBlind;
                for (int c = 0; c < kComboCount && !est.missing; ++c) {
                    if (est.range.weight(c) == 0.0) {
                        continue;
                    }
                    const SpotQuery q{s.playersDealt, *s.seat(seat).position, stackBB, history,
                                      {comboHigh(c), comboLow(c)}};
                    const auto r = strategy->lookup(q);
                    if (!r) {
                        est.missing = true;
                    } else {
                        est.range.setWeight(c, est.range.weight(c) * frequencyOf(*r, *observed));
                    }
                }
            }
            if (applyEvent(s, event)) {
                break;  // illegal from here on
            }
        }
    }

    std::vector<OpponentRange> out;
    const HandState& end = full.state;
    for (int seat = 0; seat < end.config.seatCount; ++seat) {
        if (seat == heroSeat || !end.seat(seat).dealtIn || end.seat(seat).folded) {
            continue;
        }
        const auto it = estimates.find(seat);
        const bool usable = it != estimates.end() && it->second.acted && !it->second.missing &&
                            !it->second.range.empty();
        if (usable) {
            out.push_back({seat, it->second.range, true, strategy->info().source});
        } else {
            out.push_back({seat, Range::random(), false, std::nullopt});
        }
    }
    return out;
}

}  // namespace poker
