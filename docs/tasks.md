# Milestones

Work top to bottom. Do one milestone at a time, tick it when its checks pass, then stop and report. Rules for the whole project are in `CLAUDE.md`.

## M0: Project skeleton

- [x] CMake project with a `core` static library, a `tests` executable (Catch2) and an empty Qt 6 `app` window. (App compiled and run against Homebrew Qt 6.)
- [x] If Qt is not installed, `app` is skipped by CMake with a clear message and the rest still builds.
- [x] `.gitignore`, `README.md` with build and test commands, `clang-format` config.
- **Checks:** clean build; `ctest` runs one trivial test.

## M1: Cards and hand evaluator

- [x] `Card`, `Rank`, `Suit`, `Deck`; parse and print cards like `Ah`, `Td`. (In `core/cards/`, plus a `CardSet` bitmask.)
- [x] Fast 7-card hand evaluator returning a comparable hand rank. (`core/equity/hand_evaluator.h`, about 10 ns per hand in a Release build.)
- [x] Tests: every hand category, kickers, ties, wheel straight (A-2-3-4-5), and a comparison against a slow reference evaluator on random hands. (Also checks all 2,598,960 five-card hands.)
- **Checks:** evaluator agrees with the reference on at least 1,000,000 random 7-card hands.

## M2: Game state engine

M2 is built in two commits: **A** (events, betting rules, replay) and **B** (side pots, showdown and AwardPot, table events, editing past events).

- [x] `TableConfig`, seats, seat status (Active, SittingOut, WaitingForBB). (A)
- [ ] Events: PostBlind, Ante, Straddle, DealHero, Fold, Check, Call, Bet, Raise, AllIn, Board, Showdown, Undo, SitDown, StandUp, SetButton, SetBlinds, MoveSeat, Rebuy, AddOn, AwardPot. (A: posting, betting and Board events done. B: Showdown, AwardPot, table events; Undo is a log operation, not a stored event.)
- [x] Replay: state is always recomputed from the event list. Derived state matches `docs/architecture.md`. (A)
- [ ] Rules: turn order, min-raise, short all-in does not reopen betting, side pots, heads-up button rules, legal-action list for the seat to act. (A: all except side pots, which are B.)
- [ ] Editing a past event: replay, report the first illegal later event, auto-match call amounts where possible. (B; A already reports the first illegal event on replay.)
- [x] Player count for strategy lookup follows players dealt into the hand. (A; WaitingForBB players posting to join come with the table events in B.)
- **Checks:** golden-hand tests with state asserted after every event (include a side-pot hand, a heads-up hand, a mid-hand stand-up, a changed button, and an edited past raise); property test that replaying the same events always gives the same state.

## M3: Storage

- [ ] SQLite schema for the entities in the data model (events, hands, sessions, players, notes, session results).
- [ ] Save and load a hand by replaying its events.
- **Checks:** round trip test; schema version number stored.

## M4: Equity

- [ ] Exact enumeration for turn and river, Monte Carlo before that, multiway.
- [ ] Hand-versus-range equity using the 1,326-combination range representation, with removed cards.
- [ ] Seeded random number generator passed in.
- **Checks:** AA versus KK preflop is about 82% to 18% and other known matchups agree within a stated tolerance; same seed gives the same result; time per query measured and reported.

## M5: Strategy tables (placeholder)

- [ ] Table file format and loader, keyed by player count, position, stack bucket and action history.
- [ ] A small hand-written `preflop_placeholder` chart so the pipeline works end to end. Mark it clearly as not solver data.
- [ ] Lookup API returning action frequencies.
- **Checks:** lookup tests; loading a file with a wrong version fails with a clear error.

## M6: Advice

- [ ] `advise(HandState, OpponentStats) -> Advice` with action, size, mix, equity, required equity, confidence, reason.
- [ ] Pot-odds logic, bet-size set, clamping to min-raise and stack.
- [ ] Multiway postflop lowers confidence.
- **Checks:** unit tests for fold, call and raise cases; the function has no hidden state.

## M7: Desktop UI

- [ ] Main table screen as in `docs/ui-mockup/Main.dc.html` and `docs/ui.md`, driven by the engine.
- [ ] Rank-then-suit card picker with keyboard entry; only legal actions offered; hand timeline with edit and undo; table tools (set dealer, set blinds, seat player, stand up, rebuy).
- **Checks:** a full hand can be entered with the keyboard only; editing an earlier action updates the advice.

## M8: Opponent model, automatic notes, session profit

- [ ] Stat tracking with shrinkage toward a prior (placeholder prior file).
- [ ] Automatic notes from showdowns that nudge stats slightly, with delete.
- [ ] Session profit from per-hand stack changes, buy-ins and cash-out.
- **Checks:** shrinkage formula tests; deleting a note removes its nudge exactly; profit equals the sum of hand results.

## Later

Heads-up postflop strategy tables, study mode review, tournament mode, phone builds. See the roadmap in `docs/architecture.md`.
