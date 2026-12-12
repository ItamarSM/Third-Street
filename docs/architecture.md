# Poker advisor: architecture

## Overview and scope

The app is a real-time Texas Hold'em advisor: the user enters each action as it happens, and the app answers fold, check/call or raise, with a bet size and a one-line reason.

- **Table setup:** stakes (blinds, ante, straddle), number of players (2 to 9), each player's stack, hero seat, dealer button.
- **Per hand:** hero's hole cards, then every action (fold, check, call, bet, raise, all-in) and every board card.
- **Output:** action, size (chips and % of pot), equity and pot odds, and the main reason (range advantage, blockers, opponent tendency).
- **Player count matters.** It changes preflop ranges, hand equity and how aggressive the optimal strategy is.
- **Stakes matter less for the math, more for the people.** Blinds set bet-size units and rake; stakes mainly select which population tendencies to assume.

**One mode.** The app always shows advice, while a hand is played and when a hand is entered afterwards; there is no mode switch. Reviewing saved hands is a separate screen (Study review, on the roadmap). The app never reads another program's screen or network traffic: every action is entered by the user.

## System architecture

```mermaid
flowchart TB
    UI["App UI (desktop first, phones later)<br/>table setup, action entry, advice screen, study review of saved hands"]
    STATE["Game state engine<br/>legal-action validation, dealer/blinds/positions,<br/>pot/stacks/side pots, street and betting round"]
    DEC["Decision engine<br/>range estimator, equity (Monte Carlo),<br/>solver strategy lookup, exploit adjuster, bet sizer"]
    OPP["Opponent model<br/>per-player stats, stake and table priors,<br/>Bayesian updating, showdown range updates"]
    HIST[("Hand history store<br/>SQLite")]
    TABLES[("Strategy tables<br/>bundled, CDN updates")]
    STATS[("Player stats store<br/>per seat, per session")]
    UI -- actions in --> STATE
    DEC -- advice out --> UI
    STATE --> DEC
    OPP --> DEC
    STATE --> HIST
    TABLES --> DEC
    OPP --> STATS
```

The app runs on the user's own device and needs no network at the table. The state engine turns taps into a validated hand state; the decision engine combines that state with opponent stats and returns one recommendation.

- **On-device first:** the cloud is only for strategy-table updates and optional backup.
- **Pure decision function:** `advise(HandState, OpponentStats) -> Advice`, so it can be tested against known solver outputs.

## Game state engine

A deterministic, event-sourced rules machine: a hand is an ordered list of events, and the current state is always recomputed by replaying them.

| Event | Fields | Checked against |
| --- | --- | --- |
| PostBlind / Ante / Straddle | seat, amount | Stakes config, button position |
| DealHero | two cards | No duplicate cards |
| Fold / Check | seat | Seat is next to act; check only if nothing to call |
| Call | seat | Amount capped at the seat's stack (call all-in) |
| Bet / Raise | seat, total amount | Min-raise rule, stack size |
| AllIn | seat | Short all-in does not reopen betting |
| Board | flop, turn or river cards | Street is complete; no duplicate cards |
| Showdown | seat, two cards | Betting is over; no duplicate cards; hero's must match DealHero. Decides pots when every contender's cards are known; feeds the opponent model |
| AwardPot | pot index, winner seats | Showdown, pot not yet decided, winners can win that pot, and no shown hand contradicts them. Used when a hand is mucked unseen |

**Undo** is not a stored event: it removes the last event from the log and replays (`undoLast` in `core/state/edit.h`), matching the data model where undo removes the last row.

**Table-management events** (allowed at any point, including mid-hand):

- **Before or after the hand starts:** the hand starts with the first blind or ante posted. Table events before that change the current hand (a rebuy counts now, a player who stands up is gone). After that, chip and seat changes wait for the next hand.
- **SitOut / SitIn (M9):** a player sits out (not dealt in) or comes back, either dealt in again (Active) or waiting for the big blind like a new player (`SitIn{seat, waitForBigBlind}`). Before the first post the change applies to this hand; after it, it is pending (`SeatState::pendingStatus`) and `startNextHand` applies it. Missed blinds are a hint only: `Seat::missedBlind` is set when the blinds pass a sitting-out seat and kept until the player is dealt in again; nothing is posted automatically. A returning player's blind is posted by hand: `PostDead{seat, amount}` puts dead money in the pot (not a bet, not voluntary), allowed for a seat dealt in from before the first post until the action starts; or a big blind posted to join while waiting, as a new player does.
- **SitDown / StandUp:** a new player takes an empty seat with a name and stack, or leaves. A new player is WaitingForBB and is not dealt in. Standing up mid-hand folds that seat's cards at once, even out of turn, but chips already committed stay in the pot; if one player is left they win, and if it was the leaver's turn the action moves on. The seat is empty from the next hand.
- **SetButton / SetBlinds:** the user can set the dealer, small blind and big blind seats directly at any time, to fix a mistake or match a dead button or dead small blind (`SetBlinds` with small blind -1). This is a correction of the hand's setup: `replay` applies the latest SetButton and the latest SetBlinds from the start of the hand, wherever they sit in the log, recomputes positions and action order, revalidates every event and reports the first conflict. If the corrected setup itself is impossible (for example the big blind seat is empty), the conflict is reported at the SetBlinds or SetButton event.
- **MoveSeat, Rebuy, AddOn:** change a seat or stack. After the hand starts they are held on the seat (`pendingMoveTo`, `pendingChips`) and applied by `startNextHand`.
- **Seat status:** each seat is Active, SittingOut or WaitingForBB. A WaitingForBB player is dealt in when SetBlinds makes them the big blind, or when they post a big blind to join (a live post, before any voluntary action). Missed blinds are recorded (`Seat::missedBlind`, set for sitting-out seats the blinds passed) as a hint for the user, who posts a dead blind by hand if the game needs it (M9).
- **Next hand (`core/state/next_hand.h`):** `startNextHand` turns a complete hand into the next `TableState`: final stacks plus pending chips, leavers removed, pending moves done, joiners Active, missed blinds marked, and the button moved to the next seat clockwise with an Active player with chips. SetButton and SetBlinds corrections do not carry over.
- **Player count follows the hand, not the room:** strategy tables and ranges are chosen by the number of players dealt into the current hand, and the engine switches tables when that number changes.

**Editing past actions.** Any earlier event can be changed, inserted or deleted from a clickable hand timeline. The engine then replays the whole hand:

- Advice for the current spot recomputes from the corrected state.
- If a change makes a later event illegal, the engine marks the first conflict and asks the user to fix it. Call events store no amount, so calls always match the corrected bet. The edit functions in `core/state/edit.h` (append, undo, replace, insert, erase) also apply these automatic fixes and list each one as an adjustment: a Call with nothing to call becomes a Check; a Bet facing a bet becomes a Raise to the same total, and a Raise with no bet becomes a Bet; a bet or raise above the seat's stack becomes AllIn. A Check that now faces a bet is never turned into a call; it is reported.
- Opponent stats from that hand are reversed and reapplied, and earlier AdviceLog rows are marked outdated.

**Derived state** (the only thing other modules read): street, board, pot and side pots, per-seat stack, committed chips and status, seat to act, amount to call, min-raise, effective stack, stack-to-pot ratio, and position labels.

- **Dealer and positions:** the button seat is set once per hand and moves left each hand; labels are computed from the number of players dealt in (BTN, SB, BB, then UTG for the first seat after the big blind, and CO, HJ, LJ, UTG+1, UTG+2 filling back from the button; the full table is in `docs/ui.md`). Heads-up, the button posts the small blind and acts first preflop, and the big blind acts first after the flop.
- **Betting rules (`core/state/rules.h`):** a bet or raise must reach the current bet plus the last full raise (the big blind before any raise); an all-in below that is allowed but is not a full raise.
- **Minimum raise after a straddle** (rooms differ, so it lives in one function, `minRaiseIncrementAfterStraddle`): a full straddle counts as a full raise whose size is the whole straddle, so the next raise must be to at least twice the straddle (straddle 4 at 1/2: minimum raise to 8). A straddle posted all-in for less raises the bet to what was posted but is not a full raise, so the minimum increment stays the big blind. Only the first seat after the big blind may straddle, before any action, and not heads-up; the straddler acts last preflop. Reopening follows TDA rule 47 in one function, `bettingReopenedFor`: a seat that already acted may raise again only if the bet has risen by at least one full raise since it acted, counting several short all-ins together. When a betting round closes, any amount nobody matched goes back to the seat that bet it. A short big blind still makes the others call a full big blind.
- **Replay (`core/state/replay.h`):** `replay(TableState, events)` starts the hand from the table and applies events in order with `applyEvent`. It stops at the first illegal event and reports its index and reason; the state is the one after the last legal event. Chips are whole numbers in the table's smallest unit.
- **Side pots and showdown:** pots are layered by what each seat has put in, cut at each live all-in amount; folded seats' chips stay in the pots they reached but they cannot win. Layers with the same contenders merge. When the river betting closes (or the board runs out with everyone all-in), the pots are frozen and each pot is decided as soon as every contender's cards are known (Showdown events, or hero's cards), or by AwardPot. A split gives odd chips one at a time to the winners closest to the button's left. When all pots are decided, the hand is complete and `payouts` lists what each seat won.
- **Players dealt in:** the seats that are Active with chips when the hand starts (after any table events before the first post), plus a WaitingForBB player who joins. This count (`playersDealt`) picks the strategy tables and does not change when players fold.
- **Fewer taps:** the UI offers only legal actions for the next seat, and raise sizes come from a keypad or one-tap chips (1/3, 1/2, 2/3, pot).
- **Table setup:** stakes, seat count and starting stacks are a `TableConfig` saved per session.

## Decision engine

Starts from a game-theory-optimal (GTO) baseline, then shifts it toward whatever the current opponents do wrong. Five steps on every hand state:

1. **Range estimation.** For each opponent still in the hand, keep a probability for each of the 1,326 hole-card combinations. Start from a position-based prior (by seat and player count), narrow it after every action, and remove cards hero and the board hold.
   - **How it works (M6b, `core/ranges/range_estimate.h`):** every opponent starts at any two cards (how cards are dealt), and each action they take multiplies every combo's weight by how likely that combo is to take that action. The estimator is pure and returns, per opponent, the range, a `basis` (table, heuristic or fallback), a placeholder flag and a step log (event, model, action, weight kept).
   - **Preflop:** the strategy table's frequency when the spot covers every hand still in the range; otherwise the preflop widths model. Widths come from `data/ranges/preflop_widths_placeholder.txt` (hand-written guesses, one comment per line, editable): by player count, position and raises before, "raise" takes the top share of hands and "call" (or a limp) the next share below it (each width comes from its own most specific line, so a line that sets only "raise" keeps the default "call"), with edges blended over a `softness` share; a check keeps the hands outside the raising share. Hands are ranked by `data/ranges/preflop_order.txt`, which is computed, not hand-written: `tools/hand_order` estimates each class's all-in equity against N-1 random hands for 2 to 9 players by Monte Carlo, adding samples until every pair of neighbours is at least 5 standard errors apart or the cap of 1,024 million samples per class is reached. Neighbours still closer than that at the cap are treated as tied: they are put in a fixed order (pairs, then suited, then offsuit, higher ranks first) and every tied pair is listed in the file header (78 pairs across the 8 player counts in the shipped file, all with equities less than 0.00011 apart). A second run on another seed checks that every pair that is not tied comes out in the same order. Seed, sample counts, standard error, ties and run time are in the file header.
   - **After the flop:** each combo is put in a board group (`core/ranges/hand_groups.h`): strong made, medium made, strong draw, weak made, weak draw or air, from the share of other possible hands its current hand beats and its outs to a straight or flush. The likelihood of each action per group comes from `data/ranges/postflop_actions_placeholder.txt` (hand-written guesses): check / small bet / large bet when nobody has bet, fold / call / raise when facing a small or large bet (small means at most half the pot). No likelihood is used below a 5% floor, so bluffs and slow-plays never vanish.
   - **No data or a contradiction:** whatever model is missing is skipped. An opponent nothing has narrowed keeps the "random" fallback, and only then does advice add its call penalty. A step that would leave less than a millionth of the weight (the player did something the model says never happens) is undone and logged, so a range never silently becomes empty.
   - **Players yet to act (`playersYetToAct`):** an opponent who still has to answer a bet (dealt in, not folded, not all-in, with chips to call, for example the blinds facing a raise, or a player behind hero facing a bet) is not counted as a full opponent. Each of their hands gets a chance to continue rather than fold: preflop, 1 minus the strategy table's fold frequency when the spot covers every hand, otherwise the preflop widths' raise + call share for their position and the raises so far; after the flop, 1 minus the postflop fold likelihood for the hand's board group, facing a small or large bet by the chips to call against the pot before it. A big blind who may check, or anyone after the flop when nobody has bet, is not "yet to act": nothing makes them fold. With no model for the spot they stay full opponents.
   - **Later:** M8 opponent stats will replace the default widths for a known player (VPIP and PFR, shrunk toward the prior) and shift the postflop likelihoods slightly (aggression, c-bet rates); `RangeModel` already has the slot.
2. **Equity.** Hero's winning share against those ranges, with all remaining opponents dealt together for multiway pots. Use a fast 7-card evaluator so a result returns well under a second (design target). The evaluator (`core/equity/hand_evaluator.h`) uses per-suit rank bitmasks and returns a `HandRank` whose integer value compares directly, so equal values mean a split pot.
   - **Ranges (`core/equity/range.h`):** a weight from 0 to 1 for each of the 1,326 two-card combos. Range text: `random`, exact combos (`AhKh`), classes (`QQ`, `AKs`, `AKo`, `AK`), `+` (`QQ+`, `ATs+`), spans (`22-55`, `A2s-A5s`) and per-item weights (`QQ:0.5`); later items override earlier ones.
   - **Exact or Monte Carlo (`core/equity/equity.h`):** `computeEquity` estimates the work of an exact answer (players × opponent combos × remaining boards). If it is within `EquityOptions::exactLimit` (default 20 million evaluations, about a fifth of a second) it enumerates every case; otherwise it samples (`samples`, default 100,000). This makes nearly every heads-up turn and river spot exact, plus small earlier spots such as hand against hand preflop (all 1,712,304 boards), and samples big multiway spots. The method can also be forced.
   - **Card removal and weights:** known cards (hero's, the board, dead cards) are removed from the deck and the ranges. Opponents' hands are drawn in proportion to their weights; deals where two opponents would share a card are left out, in both methods. Ties split the pot evenly. The result gives every player's equity (summing to 1), hero's win and tie shares, the trial count and, for Monte Carlo, the standard error.
   - **Randomness (`core/random.h`):** the caller passes a seeded `Rng` (`std::mt19937_64`). Uniform draws use the project's own helpers rather than `std::uniform_*_distribution`, so a seed gives the same result on every platform.
   - **Measured speed** (Release build, Apple Silicon Mac, December 2026): exact heads-up preflop hand against hand 29 ms; heads-up preflop against a random hand, 100,000 samples 11 ms; 3-way flop range against two ranges, 100,000 samples 14 ms; exact heads-up flop against a random hand 19 ms; exact heads-up turn against a random hand 1 ms.
3. **GTO baseline.** Look up precomputed solver strategies keyed by player count, positions, effective stack bucket and action history. Preflop is covered fully. Postflop is covered for heads-up pots (single-raised and 3-bet) using flop-texture and hand-strength buckets. Multiway postflop has no solved baseline, so the engine falls back to equity against pot odds with a bluff penalty that grows with each extra opponent.
   - **Tables (`core/strategy/strategy_table.h`):** a loaded table is a `StrategyTable` interface (`info`, `spots`, `lookup`). Today the only implementation reads a plain-text format (`format poker-strategy` versions 1 and 2, described in the header file); real solver tables will need a compact binary format, added as another implementation behind the same interface. The loader rejects a wrong format version, frequencies that do not add up to 1, duplicate spots or hands, unknown positions, buckets or hand classes, naming the file and line.
   - **Keys:** players dealt in (2 to 9), hero's position, an effective-stack bucket in big blinds (defined in the file header, `[low, high)`), and the preflop history key from `core/strategy/history.h`: `-` when nobody has entered, otherwise `<position>:<action>` per voluntary action in order (`limp`, `open`, `3bet`, `4bet`, `5bet`, `call`), folds and checks left out, all-ins counted by what they do. Within a spot, entries are per hand class (169 classes: `AA`, `AKs`, `AKo`); a `*` line covers every class not listed.
   - **Bet sizes (format 2, M11).** Format 1 keys have no sizes (`UTG:open` means any open size). Format 2 keys carry them: `BTN:open:2.5bb BB:3bet:7.5bb`, `BTN:allin`, `BTN:limp`, `BB:call`. A lookup takes the query's `preflopSteps()` (the same actions with raise-to sizes) and matches item by item: limps and calls exactly, a raise or all-in to the table's raise or all-in from the same position whose size is nearest on a log scale (a table all-in counts as a raise to the effective stack). The matched key is returned, so the advice shows which spot it used.
   - **Source label:** every table declares `source placeholder`, `source solver`, `source approximate` or `source imported` (with a `label` naming your source) in its header, and every lookup result carries that source, the table's name and its version, so the advice and the UI can label placeholder strategy and AdviceLog can record the version. The loader enforces the labelling: a placeholder table must start with a `# PLACEHOLDER` line, a table whose name contains `placeholder` cannot claim `source solver`, and a name contains `approximate` exactly when the source is `approximate`, so an approximate table can never be reported as solver. Advice from an approximate table says "Approximate chart (simplified game: no betting after the flop)", has Medium confidence with a note, and the app shows "Approximate chart: solved without betting after the flop, not full solver output."
   - **Heads-up preflop solver pilot (M11, `tools/preflop/`, tool `hu_preflop`).** CFR+ over the 169 hand classes on a fixed-size tree (`data/strategy/hu_preflop_tree.txt`), exact values at every terminal from combo-pair counts and an exact class equity matrix (`data/equity/hu_class_equity.txt`), exact best-response exploitability. Calls that are not all-in end the hand with the pot split by equity (the shortcut). Output: `data/strategy/hu_preflop_approximate.strategy` (format 2, `source approximate`), solved at 3, 4, 5, 6, 8, 10, 15, 20, 30, 50, 100 and 200 bb; each stack uses the nearest solved depth at or below it (stacks under 3 bb use 3 bb). The app uses it only when exactly two players are dealt in and the effective stack is 10 big blinds or less (`kHeadsUpApproximateMaxBB` in `app/logic/advice_runner.h`, combined with the placeholder chart by `combineHeadsUp()`); every other spot is answered as before. Each lookup carries the source of the table that answered it, and the range estimator uses that, not the combined table's header. Measured (Release, Apple M6, 12 threads): equity matrix 179 s once (47,008 matchups, 47 MB, 281 KB file); push/fold grid of 190 stacks 2.2 s (to 0.05 mbb) or 6.9 s (to 0.005 mbb); all 8 stack depths to under 0.5 mbb per hand, base and sensitivity runs, 6.0 s, 8 MB; table 429 KB. Accuracy and the shortcut's exposure per depth are in `docs/reports/m11_heads_up_pilot.md`.
   - **Placeholder chart:** `data/strategy/preflop_placeholder.strategy` is hand-written from one crude rule stated in the file (raise 77+, ATs+, KQs, AQo+ unopened; one button-versus-UTG-open spot with a 3-bet/call/fold split and one 50/50 mixed hand), 60-150 big blinds only. It is not solver data and makes no claim to be good poker.
4. **Exploit adjustment.** Move the baseline frequencies using the opponent model, scaled by how much data exists on that player.
5. **Bet sizing.** Choose from a discrete size set (33%, 50%, 75%, 100% of pot, overbet, all-in), using the solver's mix, or for exploits the size with the highest expected value given the opponent's estimated fold rate. Clamp to the min-raise and the stack, and jam when the stack-to-pot ratio is low.

Required equity for a call:

```
required equity = amount to call / (pot + amount to call)
```

A call is profitable when hero's equity (adjusted for position and future betting) exceeds that number. Raises are chosen by comparing expected value across fold, call and each raise size.

**Advice object (`core/advice/advice.h`).** `action` (fold, check, call, bet, raise, all-in), `amount` in chips (the call, or hero's street total after a bet or raise) and `potFraction`, `mix` (for example raise 60% / call 40% when the table mixes, each made legal), `equity`, `requiredEquity` and the equity method, trials and standard error, `confidence` (Low, Medium, High) with `confidenceNotes` saying why it is not higher, a one-line `reason`, the `basis` (strategy table or equity heuristic), the strategy table's `source`, name and version, a `placeholder` flag set whenever placeholder data fed the advice (the action or the opponents' ranges) so the UI can label it, and `tendency` (filled by the opponent model in M8). When the baseline is a mix, the app shows the dominant action plus the frequency, and offers an optional random pick so hero's play stays balanced.

**`advise(AdviceInput, Rng) -> optional<Advice>`.** The input holds the starting `TableState` and the hand's events (the history key needs them), `OpponentStats` (each seated opponent's shrunk stats, from finished hands; see "Opponent modeling"), the strategy table, equity options and `AdviceParameters`. It returns nothing unless it is hero's turn, hero's cards are known and the hand has no conflict. It is pure: the only randomness is the passed-in `Rng` (Monte Carlo equity and the random pick).

- **Preflop, spot in the table:** follow the table. The most frequent action is advised (ties keep the table's order), or one is drawn from the mix when `randomPick` is on. Table sizes in big blinds become chips and are made legal: clamped to the minimum raise and the stack, all-in at the stack, and a call or check when raising is not allowed. A fold is never advised when checking is free.
- **Otherwise (after the flop, no table, or a missing spot):** hero's equity against the estimated ranges, compared with pot odds and the heuristic thresholds below, in up to two runs. The passive run puts hero's call (or check) after the events; the aggressive run puts hero's planned bet or raise there. In each run the opponents who would then still have to answer a bet count by how often they continue (`computeEquityWithPending`, Monte Carlo: each is dealt a hand from their range and stays in with that hand's chance, otherwise folds and is out of the pot; if all fold, hero wins it). After a raise that is everyone left, each continuing with the share that answers one more raise. Facing a bet: raise if the aggressive run's equity reaches the raise threshold, call if the passive run's reaches `call / (pot + call)`, else fold. No bet: bet if the aggressive run's equity reaches the bet threshold, else check. The equity shown is the run behind the advised action. Chips that players still to act may add are not counted in the pot odds (the confidence notes say so).
- **Time budget:** when two runs are needed each uses half the Monte Carlo samples (`AdviceParameters::twoRunSampleShare`, 50,000 of the default 100,000), so the total stays near one run's. Measured on an Apple M6 with the shipped data, the slowest spots (9 players: limped preflop, a flop bet with 7 callers, a flop checked to hero) took 157 to 195 ms, against 169 to 190 ms for one full run before; two full runs would take 310 to 400 ms.
- **Heuristic parameters (`AdviceParameters`, design choices, not measured statistics):** bet threshold 60% equity, raise threshold 65%, both plus 5 points per opponent beyond the first; bet 50% of the pot; raise to 3 times the current bet; all-in instead when the stack-to-pot ratio is at most 1; and after the flop, when an opponent's range is the random fallback, 10 points more equity needed to call, because equity against any two cards is overstated. Advice that uses them says "heuristic" in its reason.
- **Confidence:** High for a solver-table action. Medium for heads-up equity advice that only pot odds decided, with known ranges and an exact or precise (standard error under 1%) equity. Low for any placeholder table or placeholder-derived range, a heuristic range, players still to act estimated by how often they continue, a random range, multiway after the flop, a heuristic threshold or the call penalty deciding the action, or an imprecise estimate.
- **Not modelled yet:** implied odds (what can be won on later streets) and stack depth beyond the all-in rule. Equity is compared with the current pot odds only, so draws are under-called deep-stacked and over-called short-stacked. Position is not used outside the strategy tables.

## Opponent modeling and psychology

Tracks each seat's measured tendencies and turns them into small, bounded shifts away from the GTO baseline. Every update comes from the state engine's event stream.

| Stat | What it measures | Typical exploit |
| --- | --- | --- |
| VPIP | Share of hands the player enters | High: value bet thinner, bluff less |
| PFR | Share of hands raised preflop | Gap to VPIP shows a passive caller |
| 3-bet % / fold to 3-bet | Re-raise rate and how often they give up | High fold: 3-bet light. Low fold: 3-bet for value |
| C-bet % / fold to c-bet | Continuation bets and giving up to them | High fold: bluff flops more |
| Aggression factor | Bets and raises versus calls | Low: fold to their raises. High: call down wider |
| WTSD / W$SD | Showdown frequency and win rate there | High WTSD: fewer bluffs on the river |

**Built (M8a).** Counting is in `core/opponent/hand_stats.h`: each finished hand gives every seat its chances and actions per stat (VPIP and PFR with a preflop decision, so a walk gives none; 3-bet on the first decision facing exactly one raise; fold to 3-bet for the first raiser facing a re-raise; c-bet for the last preflop raiser when nobody bet the flop first; fold to c-bet on the first decision facing it; aggression as bets and raises among bets, raises, calls and folds after the flop; WTSD after seeing the flop, finished hands only). Stats are always recounted from the stored hands (`app/logic/player_book.h`, about 9 ms per 1,000 hands at start-up), so editing a hand reverses and reapplies its stats. Only finished hands count, so a hand's own actions never shift the ranges used to advise in it.

- **Identity:** a player record per seat, made when a hand starts. The same name, ignoring case (ASCII letters), is the same player in every session; the names the app gives unnamed seats ("Seat 4") stay per session. Rename and merge (giving one player another's name) update the player records and the seat names; reset moves a player's earlier hands to "<name> (before reset N)", which can be merged back. None of this changes the schema.
- **Priors:** `data/opponent/priors_placeholder.txt`, a placeholder with one band for every stake until real population data exists, also holds the limits: stats move a width or likelihood by at most `max_factor` (1.6) either way, and a tendency is named only if it moved a model at least `tendency_min_factor` (1.15) and the player had at least `tendency_min_chances` (10) chances for that stat, so a stat seen twice is never described as a tendency (it still moves the ranges, shrunk toward the prior).
- **Effect on the ranges (`RangeModel::stats`):** preflop, a known player's raise width is multiplied by their shrunk PFR over the prior when raising first, by 3-bet facing one raise, and the first raiser's raise and call widths by their chance to continue facing a re-raise (1 minus fold to 3-bet, over the prior's); the call width by the calling share (VPIP minus PFR) over the prior's. After the flop, aggression scales how often the weaker groups (medium made and below) bet and raise, and on the flop fold to c-bet scales folding to any bet (a simplification: the bettor may not be the preflop raiser); each likelihood row is renormalised and floored. The same applies to players still to act.
- **Tendency line:** the advice names the stat that moved an opponent's range most, with the observed share, the chances, the shrunk value used and the (placeholder) average, for example "Mika raises first more often than average: PFR 60% over 40 chances (used 46%, placeholder average 18%)". It is the cheap version: it does not check whether the action itself would differ without stats.

**Small samples are shrunk toward a prior.** A player seen for 15 hands is mostly assumed to play like the average player at that stake:

```
s_hat = (n * s_observed + k * s_prior) / (n + k)
```

n is the number of opportunities seen for that stat; k is a confidence constant per stat. The prior comes from the stakes selected at table setup.

**Psychological layer.** Behavioral signals are weak evidence, so each is capped at a small shift and never overrides the math.

- **Player type:** a classifier maps VPIP and PFR to labels (tight-passive, tight-aggressive, loose-passive, loose-aggressive) and picks the matching adjustment profile.
- **Tilt flag:** one tap by the user after a bad beat or big loss, or an automatic flag after a large lost pot. Widens that player's estimated range and raises estimated aggression.
- **Timing tag:** optional tap for a snap action or a long think, used only as a light range weight.
- **Table image:** how hero has played recently, since opponents react to it.
- **Data source:** prior values need a hand-history dataset or published population stats by stake (open item).

**Automatic player notes.** The app writes notes about each player whenever a revealed hand shows how they actually played, and each note nudges that player's stats a little. Example: a player raises big on the river, then goes all-in and shows a hand with no value. The app logs "bluffed river after raising big", raises that player's estimated river bluff frequency slightly, and treats their next big river bet as a bit more bluff-prone.

- **Built (M8b, `core/opponent/notes.h`):** when a hand finishes, each opponent whose cards were shown is checked: the last river bet or raise made with air is a `river_bluff`; one adding more than the pot with a strong made hand a `value_overbet`; one with a medium or weak made hand a `thin_value`; a strong made hand on the flop that only checked or called the flop a `slow_play`. Each note says what the app saw ("Bet $10 into $6 on the river and showed 3♥ 5♠ (high card, no made hand worth betting). Counted as a bluff."). Notes feed two note stats, each note one data point: river bluffs (river_bluff counts as a bluff, thin_value and value_overbet as river bets that were not) and slow-plays. They are shrunk toward placeholder priors like the other stats, a note's weight halves every 200 hands the player plays after it, and notes alone move a note stat at most 15 points from its prior (`data/opponent/priors_placeholder.txt`). On the river a higher bluff share makes the player's bets and raises more likely to be air; on the flop a higher slow-play share makes their checks and calls more likely to be strong. Hero's showdowns are not noted, and the "hero-call right or wrong" label is not built.
- **Deleting a note** dismisses it: the row stays with `dismissed` set (schema version 2), so editing the hand and analysing it again does not bring it back, and its data point is gone, so the stats are exactly those of a player who never had it. A manual note is deleted outright.
- **Triggers:** showdowns and any revealed or mucked-and-shown cards. The app compares the shown hand with the betting line to label it: bluff, thin value bet, slow-play, value overbet, or a hero-call that was right or wrong.
- **Size of the nudge:** each note counts as one weighted data point in the shrinkage formula. Weights fade with time, and each stat has a cap on how far notes alone can move it.
- **Visible and correctable:** notes appear on the seat panel. The user can delete one (its nudge is removed) or confirm it. Editing a past action regenerates the notes for that hand.
- **Manual notes (optional):** a hotkey (`N` on desktop) adds free text and quick tags such as tilting. Tags give a small bounded adjustment; free text is only shown back to the user and never used in the math.

## Data model

Hands are stored as event logs; everything else (state, stats, advice history) is derived from them.

| Entity | Key fields | Notes |
| --- | --- | --- |
| TableConfig | stakes (SB, BB, ante, straddle), seatCount, heroSeat | Saved per session (columns of the session row), reused every hand |
| Session | tableConfig, startedAt, mode, players | Groups hands. Times are Unix seconds supplied by the caller. `mode` (study or live) is kept from schema version 1 so the schema does not change; the app has one mode and always writes study |
| Hand | sessionId, handNumber, buttonSeat; cached: heroCards, board, complete, heroNet | One row per hand; hand numbers are unique per session. The cached columns are recomputed by replay on every save; the starting table and events are the source of truth |
| HandSeat | handId, seat, playerId (optional), name, stack, status, missedBlind | The table at the start of the hand, one row per occupied seat. With the session's TableConfig and the hand's button it rebuilds the `TableState` the hand is replayed from |
| Event | handId, index, type, seat, seat2, amount, cards, text | Append-only; undo removes the last row. `seat2` holds a second seat (MoveSeat target, SetBlinds small blind, NULL for a dead small blind); `text` holds a SitDown name, AwardPot winners as `"0,2"`, or `"wait"` for a SitIn that waits for the big blind; `cards` is a card string like `"QhJd3c"`. Column use per type is listed in `core/storage/event_codec.h` |
| Player | sessionId, seat, nickname, tags (tilt, type) | Persists across sessions if the user links the nickname |
| OpponentStats | per player: stat, times, chances | Not stored: recounted from the stored hands at start-up and after each finished or edited hand (M8a), so it can never disagree with the events |
| StrategyTable | version, playerCount, position, stackBucket, actionKey, frequencies | Read-only, shipped with the app, updated via CDN |
| AdviceLog | handId, eventIndex, the advice fields (action, amount, mix, equity, required equity, confidence and notes, reason, basis, strategy source, table name and version, placeholder, tendency), appVersion, createdAt, outdated | The advice on screen when hero acted (schema v3). `eventIndex` is hero's action; the action itself is read from the hand's events. Written by the app when hero acts on advice shown for that spot; undoing or erasing that action deletes the row, changing hero's own action keeps it, and editing an earlier step marks later rows outdated (and moves them by the number of steps inserted or erased). Read by the Study review (`app/logic/review.h`) |
| PlayerNote | playerId, handId, eventIndex, source (auto or user), label, nudge, text, createdAt | Created automatically at showdown, or by the user; each carries a small stat nudge |
| SessionResult | sessionId, buyIns, cashOut, handsPlayed, duration | Profit is derived from hero's per-hand stack changes |

- **Storage:** local SQLite (`core/storage/database.h`); no personal data leaves the device unless backup is turned on. The schema version is stored in SQLite's `user_version` (currently 3: version 2 added `player_notes.dismissed`, version 3 the `advice_log` table). Before upgrading a file made by an older version, the app copies it next to itself as `<file>.schema-v1-backup` (`-2`, `-3`, ... if taken), after letting SQLite finish or roll back any unfinished transaction, and the upgrade runs in one transaction; opening a database from a newer version of the app, or a SQLite file the app did not make, fails with a clear error. Foreign keys are on, so deleting a session deletes its players, hands, seats, events, notes and result. Every multi-row write runs in one transaction. Opponent stats are not stored (they are recounted from the hands). Player identity across sessions uses the existing `players` and `hand_seats` tables (`Database::allPlayers`, `renamePlayer`, `renamePlayerHistory`, `setHandSeatPlayer`).
- **SQLite source:** the system SQLite when CMake finds one; otherwise the official amalgamation at a fixed version (3.55.0), checked against the SHA3-256 published by sqlite.org (`cmake/PokerSQLite.cmake`; `POKER_USE_BUNDLED_SQLITE=ON` forces it).
- **Versioning:** strategy tables carry a version, and each AdviceLog row records the version used, so old advice can be reproduced.

**Session profit tracking.** Hero's stack before and after every hand is already in the event log, so the profit curve builds itself. The user records the buy-in and rebuys (linked to Rebuy events) and the cash-out at the end. The session screen shows net profit in money and in big blinds, big blinds won per 100 hands, hands played, profit per hour, and a profit-over-time chart. A mismatch between the tracked stack and the cash-out is flagged.

## Tech stack

C++ fits this app: the heavy work is Monte Carlo equity and hand evaluation, and one C++20 core can be reused on desktop first and phones later. The UI uses Qt 6, which is also C++ and ships on Windows, macOS, Linux, iOS and Android.

| Layer | Choice | Why |
| --- | --- | --- |
| Core engines | C++20 library (state, equity, decision, opponent model) | Fast Monte Carlo, one codebase for desktop, iOS and Android |
| App UI | Qt 6 (C++ and QML) | Desktop first with keyboard entry; same code later on phones |
| Local data | SQLite | Offline, event-log friendly |
| Strategy tables | Generated offline with a poker solver, compressed, shipped in the app | No solving at the table; updates via CDN |
| Backend (optional) | Small API plus object storage | Table updates and encrypted backup only |

## Study review logic (M10a)

`app/logic/review.h` (Qt-free) builds what the Study review screen shows. The hands list comes from the database, newest first, with each hand's number of decisions (hero's voluntary actions while hero was to act) and, when every decision has an AdviceLog row, how many differed from the advice. For one hand, each decision gets the advice beside what hero did: the logged advice ("Outdated: an earlier step was edited after this advice" when marked), or, with no row (hands saved before schema v3), advice recomputed with the same seed as the live app, today's data and today's opponent stats, labelled "Recomputed now, not what was shown". The verdict: matched when hero's action is in the advised group (fold; check or call; bet or raise, an all-in that raises included) or that group is in the advice's mix at least `mix_match_min` of the time; a matching bet or raise more than `size_tolerance` off the advised size is flagged. Both are display choices in `data/review/review_settings.txt`.

The screen (M10b) keeps its state in `AppModel` (`openReview`, `pressReview`, `fillReview`) and shows the open hand's table by replaying its events up to the selected decision, with the same seat cards as the live table. Building the list replays every saved hand: measured at 38 ms for 1,000 hands from a database file (Release, Apple M6), so no cached summary is kept. Opening a hand without logged advice recomputes each decision on the UI thread (about 20 to 200 ms each, as live advice).

## Charts you supply

`core/strategy/chart.h` reads the `poker-chart 1` format (guide: `docs/charts.md`) and validates it, reporting every error by line; a chart with any error is refused. Each chart becomes a format 2 table with source `imported` (or `solver` only when the file says `kind solver`) and your label. `ChartSet` answers from the charts for the table size whose stack is the nearest at or below the effective stack. The app loads `*.chart` from its charts folder only with its own database, and puts your charts first: `combineFirst(charts, combineHeadsUp(placeholder, headsUp, 10 bb))`. Advice from a strategy table keeps the table's confidence when only the equity shown used placeholder ranges (flagged and noted, but not deciding the action).

## Accuracy benchmark

`app/logic/benchmark.h` reads a spot file (`data/benchmark/spots_v1.txt`): each spot is a table, the events before hero's decision (in the palette's command syntax), hero's cards, a reference answer (a set of correct action groups or a mix) and the cited source of that answer; generators expand spots from a reference file such as the heads-up push/fold chart. `runBenchmark` sends every spot through `computeAdvice` with a seed fixed per spot id, so results are reproducible, and counts agreement (the advised group is one the reference accepts, with the review's 10% rule for mixes) by category and by group. `tools/accuracy_bench` prints the report and writes the baseline that `tests/app/test_benchmark.cpp` holds the advice to. The push/fold chart parser lives in `core/strategy/push_fold_chart.h`, shared with the M11 solver tool.

## Screen flow

1. **Pick the table:** stakes, number of players, starting stacks.
2. **Seat the hand:** tap the dealer button seat and hero's seat, then enter hero's two cards, rank first and suit second.
3. **Enter actions:** tap the seat, then fold, check, call, bet or raise, with an amount for bets. Advice refreshes after every tap.
4. **Enter board cards** as each street is dealt.
5. **Finish the hand:** record showdown cards if shown. Stats update and the next hand starts with the button moved.

**Card entry.** Every card is two taps: pick the rank (A, K, Q, J, T, 9 to 2), then the suit. After the rank is chosen, only suits that still have that card left are enabled, so duplicates cannot be entered. On desktop the same entry works from the keyboard (for example `a`, `h` for the ace of hearts).

## Desktop app

The app (`app/`) is a thin Qt layer over a Qt-free logic library (`app/logic/`), so the whole entry flow is tested without a window.

- **`app/logic/` (no Qt).** `HandSession` owns the table, the event list and the database: every change goes through `edit.h` (replay with automatic fixes) and is written to SQLite at once, and an illegal new event is refused instead of stored. `InputController` knows what the hand needs next (blinds, hero's cards, an action, board cards, showdown cards, a pot award, the next hand) and is the keyboard state machine; mouse clicks call the same functions. `AppModel` ties these to background advice and builds `ScreenView`, plain structs of the text and flags the screen shows.
- **`HandController` (Qt).** The only bridge to QML: QML reads one `screen` map and calls invokable methods (`handleKey`, `fold`, `pickSuit`, `undo`, ...). QML never changes hand state itself.
- **Background advice.** `AdviceRunner` computes `advise()` on one worker thread. Submitting a job only stores it and returns, so no key press waits for equity. The worker always takes the newest job (older waiting jobs are skipped), and every change to the hand raises a generation number; a result for an older generation is dropped. Results reach the UI thread through a queued call. While new advice computes, the previous one stays visible, marked stale. The seed comes from the hand id and the event count, so shown advice can be reproduced. `advise()` is not interrupted mid-way: the slowest spot measured (9 players, heuristic ranges, Apple M6) took about 0.2 s, under the 0.3 s at which a cancel flag in `computeEquity` would be worth adding.
- **Editing.** Selecting a step and opening the edit dialog (or a table tool, or the `Ctrl+K` palette) creates a draft; every change to it is replayed at once with the `edit.h` functions on a copy of the event list, and the dialog shows the result: the pot before and after, the engine's automatic fixes (`ReplayResult::adjustments` from the changed step on), and the first later step that becomes illegal. The advice after the change is computed by a second worker thread in the same way as live advice, so the dialog never waits. Nothing is stored until the user applies the change, and it is replayed once more against the current events before it is stored. A change that is illegal at its own position is refused, except Set dealer and Set blinds, which correct the hand's setup and may leave posted blinds to fix. After an edit that breaks a later step, that step is selected and the hand waits for it to be fixed. Events are written as short commands for the palette (`app/logic/event_text.h`, for example `raise 4 20`); the edit dialog uses the same kinds and fields.
- **Data files** (`data/strategy`, `data/ranges`) and the Inter font are compiled into the app as Qt resources and parsed at start-up; a file that fails to load is named on screen and advice works without it. If the font fails to load, the system font is used.
- **Storage location:** one database, `poker_advisor.sqlite`, in the platform's app data folder (`QStandardPaths::AppDataLocation`). `--database <path>` overrides it (`:memory:` for tests). At start-up, if the newest hand of the newest session is not complete, the app offers to resume it.
- **Session profit and End session:** profit is the sum of hero's results in the session's finished hands; buy-ins are hero's first stack plus hero's rebuys and add-ons; the tracked stack is buy-ins plus profit. The top bar shows profit in money and big blinds, session time and hands. End session (`end <cash-out>` in the palette, or the top bar button, which fills in the tracked stack) needs the current hand finished or not yet played; it shows a mismatch warning when the cash-out differs from the tracked stack, saves the session result with the amount entered, and returns to the new table screen. An ended session is never offered for resuming.
- **Checking the UI without clicking:** Catch2 tests drive `AppModel` with key strings (`tests/app/`); Qt Quick Test loads the real QML screen offscreen and sends key presses (`tests/qml/`, run by `ctest`); and `PokerAdvisor --database :memory: --demo --screenshot out.png` enters the mockup's hand by keyboard and saves the window (offscreen, software renderer) for comparison with `docs/ui-mockup/Main.dc.html`; `--demo-open edit`, `conflict` or `tool` also opens the edit dialog, a delete that breaks a later step, or the Rebuy tool. The current images are in `docs/screenshots/`.

## Code layout

Each part of this document maps to a folder (see `CLAUDE.md` for the full tree):

| Section | Folder |
| --- | --- |
| Cards (shared by all modules) | `core/cards/` |
| Game state engine | `core/state/` |
| Decision engine: equity and ranges | `core/equity/`, `core/ranges/` |
| Decision engine: strategy lookup | `core/strategy/` |
| Opponent model and automatic notes | `core/opponent/` |
| Advice object | `core/advice/` |
| Data model | `core/storage/` |
| UI | `app/` (QML screens, `HandController`; screens in `docs/ui.md`) |
| UI logic without Qt (entry flow, keyboard, background advice, screen text) | `app/logic/` |

## Roadmap

The roadmap below is the product view. The step-by-step build order, with acceptance checks, is in `docs/tasks.md` (milestones M0 to M9 cover roadmap items 1 and 3 and part of 4).

1. **MVP:** state engine, preflop charts, equity and pot-odds advice, hand history store. Includes editing past actions. Desktop only (Windows, macOS, Linux).
2. **Postflop baseline:** heads-up solver tables and bet sizing.
3. **Opponent model:** stat tracking, shrinkage priors by stake, automatic showdown notes, exploit adjuster.
4. **Study review:** a separate screen for reviewing saved hands (the advice against what the user did), optional manual notes, and session profit tracking.
5. **Multiway and psychology:** better multiway heuristics, tilt and table-image signals, tuned against real hand data.

**Phones come last:** iOS and Android builds reuse the same C++ core and Qt screens, with a touch-friendly layout and larger tap targets.

## Risks and open items

- **Multiway accuracy:** no solved GTO strategy exists for multiway postflop, so advice there is approximate and the app should say so through its confidence field.
- **Entry speed:** typing every action at a live table is slow and error-prone. Undo, large tap targets and a legal-actions-only keypad are essential.
- **Prior data:** per-stake population stats need a licensed or self-collected hand-history dataset.
- **Weak signals:** timing and tilt tells are noisy, so their influence stays capped.
- **Performance:** Monte Carlo must stay inside a battery and latency budget; test on low-end devices.

## Further additions to consider

- **Cash and tournament modes:** tournaments need blind levels, antes and ICM (chip value versus prize value), which change advice near the bubble.
- **Hand history export and replay:** export to a common hand-history format for review in other tools.
- **Rake and straddle settings:** rake changes marginal calls, and straddles change preflop ranges.
- **Settings:** advice detail level, always showing frequencies, and a quiet mode that shows only the action.
- **Voice or hotkey entry:** hotkeys on desktop now, optional voice later.
- **Accuracy tracking:** compare predicted equity with real showdown results to find where the estimator is off.
