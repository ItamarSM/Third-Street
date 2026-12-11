#include "core/state/hand_state.h"

#include <algorithm>

#include "core/state/rules.h"

namespace poker {

std::string_view toString(Street street) noexcept {
    switch (street) {
        case Street::Preflop: return "preflop";
        case Street::Flop: return "flop";
        case Street::Turn: return "turn";
        case Street::River: return "river";
        case Street::Showdown: return "showdown";
    }
    return "?";
}

std::string describe(const LegalActions& l) {
    if (!l.seat) {
        return "none";
    }
    std::string out;
    const auto add = [&](const std::string& token) {
        if (!out.empty()) {
            out += ' ';
        }
        out += token;
    };
    if (l.fold) add("fold");
    if (l.check) add("check");
    if (l.call) add("call " + std::to_string(l.callAmount));
    if (l.bet) add("bet " + std::to_string(l.minTo) + ".." + std::to_string(l.maxTo));
    if (l.raise) add("raise " + std::to_string(l.minTo) + ".." + std::to_string(l.maxTo));
    if (l.allIn) add("allin");
    if (l.straddle) add("straddle");
    return out;
}

Chips HandState::pot() const {
    if (complete) {
        return 0;
    }
    Chips total = 0;
    for (int i = 0; i < config.seatCount; ++i) {
        total += seat(i).handCommitted;
    }
    return total;
}

int HandState::playersRemaining() const {
    int n = 0;
    for (int i = 0; i < config.seatCount; ++i) {
        n += (seat(i).dealtIn && !seat(i).folded) ? 1 : 0;
    }
    return n;
}

int HandState::playersAbleToAct() const {
    int n = 0;
    for (int i = 0; i < config.seatCount; ++i) {
        n += (seat(i).dealtIn && !seat(i).folded && !seat(i).allIn) ? 1 : 0;
    }
    return n;
}

Chips HandState::amountToCall(int index) const {
    const SeatState& me = seat(index);
    return std::clamp(currentBet - me.streetCommitted, Chips{0}, me.stack);
}

LegalActions HandState::legalActions() const {
    LegalActions l;
    if (!toAct || complete) {
        return l;
    }
    const int index = *toAct;
    const SeatState& me = seat(index);
    l.seat = index;
    l.fold = true;
    const Chips toCall = amountToCall(index);
    if (toCall == 0) {
        l.check = true;
    } else {
        l.call = true;
        l.callAmount = toCall;
    }
    const Chips maxTo = me.streetCommitted + me.stack;
    const bool canRaise = maxTo > currentBet && raisingAllowed(*this, index);
    if (canRaise) {
        const Chips minTo = currentBet == 0 ? config.stakes.bigBlind : currentBet + lastRaiseSize;
        l.bet = currentBet == 0;
        l.raise = currentBet > 0;
        l.minTo = std::min(minTo, maxTo);
        l.maxTo = maxTo;
    }
    l.allIn = me.stack > 0 && (maxTo <= currentBet || canRaise);
    l.straddle = config.stakes.straddle > 0 && playersDealt >= 3 && !straddleSeat &&
                 !actionStarted && street == Street::Preflop;
    return l;
}

std::vector<RequiredPost> HandState::requiredPosts() const {
    std::vector<RequiredPost> posts;
    if (street != Street::Preflop || actionStarted || complete) {
        return posts;
    }
    if (config.stakes.ante > 0) {
        for (int i = 0; i < config.seatCount; ++i) {
            const SeatState& s = seat(i);
            if (s.dealtIn && !s.postedAnte) {
                posts.push_back(
                    {i, RequiredPost::Kind::Ante, std::min(config.stakes.ante, s.stack)});
            }
        }
    }
    if (!smallBlindPosted && smallBlindSeat >= 0) {
        posts.push_back({smallBlindSeat, RequiredPost::Kind::SmallBlind,
                         std::min(config.stakes.smallBlind, seat(smallBlindSeat).stack)});
    }
    if (!bigBlindPosted && bigBlindSeat >= 0) {
        posts.push_back({bigBlindSeat, RequiredPost::Kind::BigBlind,
                         std::min(config.stakes.bigBlind, seat(bigBlindSeat).stack)});
    }
    return posts;
}

Chips HandState::effectiveStack(int index) const {
    Chips largestOther = 0;
    for (int i = 0; i < config.seatCount; ++i) {
        if (i != index && seat(i).dealtIn && !seat(i).folded) {
            largestOther = std::max(largestOther, seat(i).stack);
        }
    }
    return std::min(seat(index).stack, largestOther);
}

double HandState::stackToPotRatio(int index) const {
    const Chips p = pot();
    return p == 0 ? 0.0 : static_cast<double>(effectiveStack(index)) / static_cast<double>(p);
}

CardSet HandState::usedCards() const {
    CardSet used(board);
    if (heroCards) {
        used.insert((*heroCards)[0]);
        used.insert((*heroCards)[1]);
    }
    return used;
}

}  // namespace poker
