#include "core/opponent/hand_stats.h"

#include <variant>

#include "core/state/replay.h"
#include "core/state/rules.h"

namespace poker {

namespace {

enum class Act { None, Fold, Check, Call, Raise };

// What a voluntary action does, judged from the state before it.
Act actOf(const HandState& s, const Event& e, int& seat) {
    if (const auto* f = std::get_if<Fold>(&e)) { seat = f->seat; return Act::Fold; }
    if (const auto* c = std::get_if<Check>(&e)) { seat = c->seat; return Act::Check; }
    if (const auto* c = std::get_if<Call>(&e)) { seat = c->seat; return Act::Call; }
    if (const auto* b = std::get_if<Bet>(&e)) { seat = b->seat; return Act::Raise; }
    if (const auto* r = std::get_if<Raise>(&e)) { seat = r->seat; return Act::Raise; }
    if (const auto* a = std::get_if<AllIn>(&e)) {
        seat = a->seat;
        const SeatState& me = s.seat(seat);
        return me.streetCommitted + me.stack > s.currentBet ? Act::Raise : Act::Call;
    }
    return Act::None;
}

void chance(StatCounts& c, Stat stat, bool did) {
    auto& x = c[static_cast<std::size_t>(stat)];
    ++x.chances;
    if (did) ++x.times;
}

}  // namespace

HandCounts countHand(const TableState& table, std::span<const Event> events) {
    HandCounts out;
    const ReplayResult full = replay(table, events);
    HandState s = startHand(table, full.state.overrides);

    std::array<bool, kMaxSeats> preflopDecision{}, vpip{}, pfr{}, threeBetSeen{}, foldTo3Seen{}, sawFlop{};
    std::array<bool, kMaxSeats> cbetSeen{}, foldToCbetSeen{};
    int raises = 0;
    int firstRaiser = -1;
    int lastPreflopRaiser = -1;
    bool flopBetMade = false;   // someone has bet on the flop
    bool cbetMade = false;      // that bet was the preflop raiser's c-bet
    bool raisedAfterCbet = false;

    for (std::size_t i = 0; i < full.applied; ++i) {
        const Event& event = full.events[i];
        int seat = -1;
        const Act act = s.toAct ? actOf(s, event, seat) : Act::None;
        if (act != Act::None && seat >= 0 && s.toAct == seat) {
            StatCounts& c = out.seats[static_cast<std::size_t>(seat)];
            const auto k = static_cast<std::size_t>(seat);
            if (s.street == Street::Preflop) {
                preflopDecision[k] = true;
                if (act == Act::Call || act == Act::Raise) vpip[k] = true;
                if (act == Act::Raise) pfr[k] = true;
                if (raises == 1 && firstRaiser != seat && !threeBetSeen[k]) {
                    threeBetSeen[k] = true;
                    chance(c, Stat::ThreeBet, act == Act::Raise);
                }
                if (raises >= 2 && firstRaiser == seat && !foldTo3Seen[k]) {
                    foldTo3Seen[k] = true;
                    chance(c, Stat::FoldToThreeBet, act == Act::Fold);
                }
                if (act == Act::Raise) {
                    ++raises;
                    if (firstRaiser < 0) firstRaiser = seat;
                    lastPreflopRaiser = seat;
                }
            } else {
                if (act != Act::Check) chance(c, Stat::Aggression, act == Act::Raise);
                if (s.street == Street::Flop) {
                    if (seat == lastPreflopRaiser && !cbetSeen[k] && !flopBetMade) {
                        cbetSeen[k] = true;
                        chance(c, Stat::CBet, act == Act::Raise);
                    }
                    if (cbetMade && !raisedAfterCbet && seat != lastPreflopRaiser && !foldToCbetSeen[k]) {
                        foldToCbetSeen[k] = true;
                        chance(c, Stat::FoldToCBet, act == Act::Fold);
                    }
                    if (act == Act::Raise) {
                        if (!flopBetMade && seat == lastPreflopRaiser) cbetMade = true;
                        else if (cbetMade) raisedAfterCbet = true;
                        flopBetMade = true;
                    }
                }
            }
        }
        const Street before = s.street;
        if (applyEvent(s, event)) break;
        if (before == Street::Preflop && s.street == Street::Flop) {
            for (int p = 0; p < s.config.seatCount; ++p) {
                sawFlop[static_cast<std::size_t>(p)] = s.seat(p).dealtIn && !s.seat(p).folded;
            }
        }
    }

    const bool showdown = s.complete && !s.showdownPots.empty();
    for (int p = 0; p < s.config.seatCount; ++p) {
        const auto k = static_cast<std::size_t>(p);
        out.dealtIn[k] = s.seat(p).dealtIn;
        StatCounts& c = out.seats[k];
        if (preflopDecision[k]) {
            chance(c, Stat::Vpip, vpip[k]);
            chance(c, Stat::Pfr, pfr[k]);
        }
        if (sawFlop[k] && s.complete) chance(c, Stat::Wtsd, showdown && !s.seat(p).folded);
    }
    return out;
}

}  // namespace poker
