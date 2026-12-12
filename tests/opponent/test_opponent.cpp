// M8a: stat counting, shrinkage, priors, and stats moving the range models.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "core/advice/advice.h"
#include "core/opponent/hand_stats.h"
#include "core/opponent/notes.h"
#include "core/opponent/priors.h"
#include "core/ranges/range_estimate.h"

using namespace poker;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

Card c(const char* text) { return *parseCard(text); }

TableState table(int players) {
    TableState t;
    t.config.stakes = {1, 2, 0, 0};
    t.config.seatCount = players;
    t.button = 0;
    for (int i = 0; i < players; ++i) t.seats[static_cast<std::size_t>(i)] = {"p" + std::to_string(i), 200, SeatStatus::Active, false};
    return t;
}

const StatCount& stat(const HandCounts& h, int seat, Stat s) {
    return h.seats[static_cast<std::size_t>(seat)][static_cast<std::size_t>(s)];
}

const OpponentPriors& priors() {
    static const OpponentPriors p = OpponentPriors::load(std::string(POKER_DATA_DIR) + "/opponent/priors_placeholder.txt");
    return p;
}

StatCounts counts(std::initializer_list<std::tuple<Stat, int, int>> list) {
    StatCounts out{};
    for (const auto& [s, times, chances] : list) out[static_cast<std::size_t>(s)] = {chances, times};
    return out;
}

}  // namespace

TEST_CASE("shrinkage toward the prior", "[opponent][shrink]") {
    CHECK(shrink({0, 0}, 0.25, 20) == 0.25);                          // nothing seen: the prior
    CHECK_THAT(shrink({10, 6}, 0.2, 10), WithinAbs(0.4, 1e-12));      // (10 * 0.6 + 10 * 0.2) / 20
    CHECK_THAT(shrink({20, 2}, 0.3, 20), WithinAbs(0.2, 1e-12));      // half observed, half prior
    CHECK_THAT(shrink({100000, 50000}, 0.1, 20), WithinAbs(0.5, 1e-3));  // many hands: the observed share
    CHECK(shrink({5, 5}, 0.3, 0) == 1.0);                             // k = 0: no prior
}

TEST_CASE("counting a hand: VPIP, PFR, 3-bet and fold to 3-bet", "[opponent][count]") {
    // 6 players, button seat 0: UTG (3) raises, HJ (4) re-raises, everyone folds, UTG folds.
    const auto h = countHand(table(6), std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 6}, Raise{4, 18},
                                                          Fold{5}, Fold{0}, Fold{1}, Fold{2}, Fold{3}});
    CHECK(stat(h, 3, Stat::Vpip) == StatCount{1, 1});
    CHECK(stat(h, 3, Stat::Pfr) == StatCount{1, 1});
    CHECK(stat(h, 3, Stat::FoldToThreeBet) == StatCount{1, 1});
    CHECK(stat(h, 4, Stat::ThreeBet) == StatCount{1, 1});
    CHECK(stat(h, 4, Stat::Pfr) == StatCount{1, 1});
    CHECK(stat(h, 5, Stat::ThreeBet) == StatCount{0, 0});  // faced two raises: no 3-bet chance
    CHECK(stat(h, 5, Stat::Vpip) == StatCount{1, 0});
    CHECK(stat(h, 2, Stat::Vpip) == StatCount{1, 0});      // the big blind folded: a chance, not VPIP
    CHECK(stat(h, 3, Stat::Wtsd) == StatCount{0, 0});      // nobody saw a flop
}

TEST_CASE("counting a hand: a walk gives the big blind no VPIP chance; a check is not VPIP", "[opponent][count]") {
    const auto walk = countHand(table(6), std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Fold{3}, Fold{4}, Fold{5},
                                                             Fold{0}, Fold{1}});
    CHECK(stat(walk, 2, Stat::Vpip) == StatCount{0, 0});
    CHECK(stat(walk, 1, Stat::Vpip) == StatCount{1, 0});

    const auto limped = countHand(table(3), std::vector<Event>{PostBlind{1, 1}, PostBlind{2, 2}, Call{0}, Call{1}, Check{2}});
    CHECK(stat(limped, 0, Stat::Vpip) == StatCount{1, 1});
    CHECK(stat(limped, 2, Stat::Vpip) == StatCount{1, 0});  // the big blind checked its option
    CHECK(stat(limped, 0, Stat::Pfr) == StatCount{1, 0});
}

TEST_CASE("counting a hand: c-bet, fold to c-bet, aggression and WTSD", "[opponent][count]") {
    // Heads-up: the button (0) raises, the big blind calls; on the flop the big blind checks,
    // the button bets and the big blind folds.
    const std::vector<Event> folded{PostBlind{0, 1}, PostBlind{1, 2}, Raise{0, 6}, Call{1},
                                    Board{{c("Qs"), c("9d"), c("4c")}}, Check{1}, Bet{0, 8}, Fold{1}};
    const auto h = countHand(table(2), folded);
    CHECK(stat(h, 0, Stat::CBet) == StatCount{1, 1});
    CHECK(stat(h, 1, Stat::FoldToCBet) == StatCount{1, 1});
    CHECK(stat(h, 0, Stat::Aggression) == StatCount{1, 1});
    CHECK(stat(h, 1, Stat::Aggression) == StatCount{1, 0});  // the fold counts, the check does not
    CHECK(stat(h, 0, Stat::Wtsd) == StatCount{1, 0});         // won without a showdown
    CHECK(stat(h, 1, Stat::Wtsd) == StatCount{1, 0});

    // Checked down to a showdown: both went to showdown; no c-bet.
    const std::vector<Event> showdown{PostBlind{0, 1}, PostBlind{1, 2}, Raise{0, 6}, Call{1},
                                      Board{{c("Qs"), c("9d"), c("4c")}}, Check{1}, Check{0}, Board{{c("2h")}}, Check{1}, Check{0},
                                      Board{{c("7s")}}, Check{1}, Check{0}, Showdown{0, c("Ah"), c("Ad")}, Showdown{1, c("Kh"), c("Kd")}};
    const auto s = countHand(table(2), showdown);
    CHECK(stat(s, 0, Stat::CBet) == StatCount{1, 0});
    CHECK(stat(s, 0, Stat::Wtsd) == StatCount{1, 1});
    CHECK(stat(s, 1, Stat::Wtsd) == StatCount{1, 1});

    // An unfinished hand gives no WTSD chance yet.
    const std::vector<Event> unfinished(showdown.begin(), showdown.begin() + 7);
    CHECK(stat(countHand(table(2), unfinished), 0, Stat::Wtsd) == StatCount{0, 0});
}

TEST_CASE("the priors file loads and bad files are refused", "[opponent][priors]") {
    CHECK(priors().placeholder());
    CHECK(priors().limits().maxFactor == 1.6);
    CHECK(priors().limits().tendencyMinChances == 10);
    CHECK(OpponentPriors::parse("format opponent-priors 1\nband *\nvpip 0 1\npfr 0 1\nthree_bet 0 1\nfold_to_three_bet 0 1\n"
                                "cbet 0 1\nfold_to_cbet 0 1\naggression 0 1\nwtsd 0 1\n",
                                "p.txt")
              .limits()
              .tendencyMinChances == 10);  // the default
    CHECK(priors().forBigBlind(2)[static_cast<std::size_t>(Stat::Vpip)] == StatPrior{0.26, 20});
    const std::string head = "format opponent-priors 1\nband *\n";
    CHECK_THROWS_WITH(OpponentPriors::parse(head + "vpip 0.2 20\n", "p.txt"), "p.txt: band * has no 'pfr' line");
    CHECK_THROWS_WITH(OpponentPriors::parse("format opponent-priors 1\nband 2\n", "p.txt"), "p.txt: band 2 has no 'vpip' line");
    CHECK_THROWS_WITH(OpponentPriors::parse(head + "vpip 1.5 20\n", "p.txt"), "p.txt:3: '1.5' must be a number from 0 to 1");
    CHECK_THROWS_WITH(OpponentPriors::parse("format opponent-priors 2\n", "p.txt"),
                      "p.txt:1: the file uses format version 2; this app reads version 1");

    const PlayerStats s = makePlayerStats("Mika", 10, counts({{Stat::Pfr, 6, 10}}), priors(), 2);
    CHECK_THAT(s.shrunk[static_cast<std::size_t>(Stat::Pfr)], WithinAbs((6 + 20 * 0.18) / 30.0, 1e-12));
    CHECK(s.shrunk[static_cast<std::size_t>(Stat::Vpip)] == 0.26);  // nothing seen: the prior
}

TEST_CASE("a loose raiser's opening range is wider, within the cap", "[opponent][ranges]") {
    const PreflopOrder order = PreflopOrder::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_order.txt");
    const PreflopWidths widths = PreflopWidths::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_widths_placeholder.txt");
    const TableState t = table(6);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, Raise{3, 6}};

    OpponentStats stats;
    stats.limits = priors().limits();
    // Seat 4 (UTG) raised first in 24 of 40 hands.
    stats.seats[3] = makePlayerStats("Mika", 40, counts({{Stat::Vpip, 26, 40}, {Stat::Pfr, 24, 40}}), priors(), 2);
    const RangeModel plain{nullptr, &order, &widths, nullptr, nullptr};
    RangeModel withStats = plain;
    withStats.stats = &stats;

    const auto rangeOf = [&](const RangeModel& m) {
        for (const auto& r : estimateOpponentRanges(t, events, 0, m)) {
            if (r.seat == 3) return r;
        }
        FAIL("no range");
        return OpponentRange{};
    };
    const OpponentRange before = rangeOf(plain);
    const OpponentRange after = rangeOf(withStats);
    CHECK(after.range.totalWeight() > 1.3 * before.range.totalWeight());
    CHECK(after.range.totalWeight() / 1326.0 < 0.12 * 1.6 + 0.03);  // capped at 1.6x (plus the soft edge)
    REQUIRE_FALSE(after.statEffects.empty());
    CHECK(after.statEffects[0].stat == Stat::Pfr);
    CHECK(after.statEffects[0].factor == 1.6);  // shrunk 0.46 / prior 0.18 is over the cap

    // Empty stats change nothing.
    OpponentStats empty;
    RangeModel withEmpty = plain;
    withEmpty.stats = &empty;
    CHECK(rangeOf(withEmpty).range == before.range);
}

TEST_CASE("advice names the tendency that moved a range most", "[opponent][advice]") {
    const PreflopOrder order = PreflopOrder::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_order.txt");
    const PreflopWidths widths = PreflopWidths::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_widths_placeholder.txt");
    TableState t = table(6);
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Kd")}, Raise{3, 6}, Fold{4}, Call{5}};
    AdviceInput in;
    in.table = t;
    in.events = events;
    in.preflopOrder = &order;
    in.preflopWidths = &widths;
    in.stats.limits = priors().limits();
    in.stats.seats[3] = makePlayerStats("Mika", 40, counts({{Stat::Vpip, 26, 40}, {Stat::Pfr, 24, 40}}), priors(), 2);
    Rng rng(1);
    const auto advice = advise(in, rng);
    REQUIRE(advice);
    REQUIRE(advice->tendency);
    CHECK(*advice->tendency == "Mika raises first more often than average: PFR 60% over 40 chances (used 46%, placeholder average 18%).");
    CHECK(advice->placeholder);
    bool noted = false;
    for (const auto& n : advice->confidenceNotes) noted = noted || n.find("opponent stats shifted the ranges") != std::string::npos;
    CHECK(noted);

    // A player close to the prior is not named.
    in.stats.seats[3] = makePlayerStats("Mika", 40, counts({{Stat::Vpip, 10, 40}, {Stat::Pfr, 7, 40}}), priors(), 2);
    Rng rng2(1);
    CHECK_FALSE(advise(in, rng2)->tendency);
}

TEST_CASE("a stat with fewer chances than the minimum is never named as a tendency", "[opponent][advice]") {
    const PreflopOrder order = PreflopOrder::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_order.txt");
    const PreflopWidths widths = PreflopWidths::load(std::string(POKER_DATA_DIR) + "/ranges/preflop_widths_placeholder.txt");
    const std::vector<Event> events{PostBlind{1, 1}, PostBlind{2, 2}, DealHero{c("Ah"), c("Kd")}, Raise{3, 6}, Fold{4}, Call{5}};
    AdviceInput in;
    in.table = table(6);
    in.events = events;
    in.preflopOrder = &order;
    in.preflopWidths = &widths;
    in.stats.limits = priors().limits();
    REQUIRE(in.stats.limits.tendencyMinChances == 10);
    const auto adviseWith = [&](int times, int chances) {
        // Seat 4 raised first in every chance it had: far above the prior, but on few chances.
        in.stats.seats[3] = makePlayerStats("Mika", chances, counts({{Stat::Vpip, times, chances}, {Stat::Pfr, times, chances}}),
                                            priors(), 2);
        Rng rng(1);
        return *advise(in, rng);
    };

    const Advice two = adviseWith(2, 2);  // 2 chances: the ranges still move (shrunk), but no tendency
    CHECK_FALSE(two.tendency);
    bool noted = false;
    for (const auto& n : two.confidenceNotes) noted = noted || n.find("opponent stats shifted the ranges") != std::string::npos;
    CHECK(noted);
    CHECK_FALSE(adviseWith(9, 9).tendency);  // one short of the minimum
    const Advice ten = adviseWith(10, 10);
    REQUIRE(ten.tendency);
    CHECK_THAT(*ten.tendency, ContainsSubstring("PFR 100% over 10 chances"));
}

namespace {

const PostflopActionModel& postflopModel() {
    static const PostflopActionModel m =
        PostflopActionModel::load(std::string(POKER_DATA_DIR) + "/ranges/postflop_actions_placeholder.txt");
    return m;
}

// Heads-up, hero (seat 0) on the button with A♥ K♦. Checked to the river (Q♠ 9♦ 4♣ 2♥ 7♠),
// where seat 1 bets `bet` into 4 and hero calls; seat 1 shows `shown`.
std::vector<Event> riverBetHand(Chips bet, const char* shown) {
    const auto cards = *parseCards(shown);
    return {PostBlind{0, 1}, PostBlind{1, 2}, DealHero{c("Ah"), c("Kd")}, Call{0}, Check{1},
            Board{{c("Qs"), c("9d"), c("4c")}}, Check{1}, Check{0}, Board{{c("2h")}}, Check{1}, Check{0},
            Board{{c("7s")}}, Bet{1, bet}, Call{0}, Showdown{1, cards[0], cards[1]}};
}

}  // namespace

TEST_CASE("automatic notes: what a shown hand says about the betting", "[opponent][notes]") {
    const TableState t = table(2);
    const auto bluff = analyseShowdown(t, riverBetHand(10, "3h 5c"), postflopModel());
    REQUIRE(bluff.size() == 1);
    CHECK(bluff[0].seat == 1);
    CHECK(bluff[0].kind == NoteKind::RiverBluff);
    CHECK(bluff[0].eventIndex == 12);
    CHECK(bluff[0].text == "Bet $10 into $4 on the river and showed 3♥ 5♣ (high card, no made hand worth betting). Counted as a bluff.");

    const auto overbet = analyseShowdown(t, riverBetHand(10, "7h 7c"), postflopModel());
    REQUIRE(overbet.size() == 1);
    CHECK(overbet[0].kind == NoteKind::ValueOverbet);
    CHECK(overbet[0].text == "Bet $10 into $4 on the river, more than the pot, and showed 7♥ 7♣ (three of a kind). Counted as an overbet for value.");

    const auto smallStrong = analyseShowdown(t, riverBetHand(2, "7h 7c"), postflopModel());
    CHECK(smallStrong.empty());  // a strong hand betting less than the pot is ordinary value: no note

    const auto thin = analyseShowdown(t, riverBetHand(2, "9h 8c"), postflopModel());
    REQUIRE(thin.size() == 1);
    CHECK(thin[0].kind == NoteKind::ThinValue);

    // A set on the flop that only checked: a slow-play.
    const auto slow = analyseShowdown(t, riverBetHand(2, "9h 9c"), postflopModel());
    REQUIRE(slow.size() == 1);  // a strong river bet below the pot adds no river note
    CHECK(slow[0].kind == NoteKind::SlowPlay);
    CHECK(slow[0].eventIndex == 6);
    CHECK(slow[0].text == "Only checked or called the flop (Q♠ 9♦ 4♣) holding 9♥ 9♣ (three of a kind, a strong hand). Counted as a slow-play.");

    // No notes for an unfinished hand, or about hero.
    auto unfinished = riverBetHand(10, "3h 5c");
    unfinished.pop_back();
    CHECK(analyseShowdown(t, unfinished, postflopModel()).empty());
    CHECK(noteStatOf(NoteKind::ThinValue) == NoteStat::RiverBluff);
    CHECK_FALSE(noteCountsAsDid(NoteKind::ThinValue));
    CHECK(parseNoteLabel("slow_play") == NoteKind::SlowPlay);
}

TEST_CASE("note stats: priors, fading weights and the cap", "[opponent][notes]") {
    CHECK(priors().hasNoteStats());
    CHECK(priors().noteWeight(0) == 1.0);
    CHECK_THAT(priors().noteWeight(200), WithinAbs(0.5, 1e-12));  // half-life 200 hands
    CHECK_THAT(priors().noteWeight(400), WithinAbs(0.25, 1e-12));

    NoteCounts one{};
    one[static_cast<std::size_t>(NoteStat::RiverBluff)] = {1.0, 1.0};
    const PlayerStats a = makePlayerStats("Ori", 5, {}, priors(), 2, one);
    CHECK_THAT(a.noteShrunk[0], WithinAbs((1.0 + 10 * 0.30) / 11.0, 1e-12));  // one note: a small nudge
    CHECK(noteFactor(a, NoteStat::RiverBluff, priors().limits()) > 1.0);

    NoteCounts many{};
    many[static_cast<std::size_t>(NoteStat::RiverBluff)] = {20.0, 20.0};
    const PlayerStats b = makePlayerStats("Ori", 5, {}, priors(), 2, many);
    CHECK_THAT(b.noteShrunk[0], WithinAbs(0.30 + 0.15, 1e-12));  // notes alone move it at most 15 points

    const PlayerStats none = makePlayerStats("Ori", 5, {}, priors(), 2);
    CHECK(none.noteShrunk[0] == 0.30);
    CHECK(noteFactor(none, NoteStat::RiverBluff, priors().limits()) == 1.0);

    // The note lines are optional, but all or none.
    const std::string base = "format opponent-priors 1\nband *\nvpip 0 1\npfr 0 1\nthree_bet 0 1\nfold_to_three_bet 0 1\n"
                             "cbet 0 1\nfold_to_cbet 0 1\naggression 0 1\nwtsd 0 1\n";
    CHECK_FALSE(OpponentPriors::parse(base, "p.txt").hasNoteStats());
    CHECK_THROWS_WITH(OpponentPriors::parse(base + "note river_bluff 0.3 10\n", "p.txt"),
                      "p.txt: note stats need all of 'note river_bluff', 'note slow_play', 'note_half_life' and 'note_cap'");
}
