# Milestones

Work top to bottom (M6b comes right after M6). Do one milestone at a time, tick it when its checks pass, then stop and report. Rules for the whole project are in `CLAUDE.md`.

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

M2 was built in two commits: **A** (events, betting rules, replay) and **B** (side pots, showdown and AwardPot, table events, editing past events, next hand). Known limit: missed blinds are recorded but the player is not yet made to post them.

- [x] `TableConfig`, seats, seat status (Active, SittingOut, WaitingForBB). (A)
- [x] Events: PostBlind, Ante, Straddle, DealHero, Fold, Check, Call, Bet, Raise, AllIn, Board, Showdown, Undo, SitDown, StandUp, SetButton, SetBlinds, MoveSeat, Rebuy, AddOn, AwardPot. (Undo is a log operation, `undoLast`, not a stored event.)
- [x] Replay: state is always recomputed from the event list. Derived state matches `docs/architecture.md`. (A)
- [x] Rules: turn order, min-raise, short all-in does not reopen betting, side pots, heads-up button rules, legal-action list for the seat to act.
- [x] Editing a past event: replay, report the first illegal later event, auto-match call amounts where possible. (`core/state/edit.h`; automatic fixes are listed in `docs/architecture.md`.)
- [x] Player count for strategy lookup follows players dealt into the hand.
- **Checks:** golden-hand tests with state asserted after every event (include a side-pot hand, a heads-up hand, a mid-hand stand-up, a changed button, and an edited past raise); property test that replaying the same events always gives the same state.

## M3: Storage

- [x] SQLite schema for the entities in the data model (events, hands, sessions, players, notes, session results). (`core/storage/`; also `hand_seats` for each hand's starting table.)
- [x] Save and load a hand by replaying its events.
- **Checks:** round trip test; schema version number stored.

## M4: Equity

- [x] Exact enumeration for turn and river, Monte Carlo before that, multiway. (Chosen by the work an exact answer needs, with a settable limit, `EquityOptions::exactLimit`; see `docs/architecture.md`.)
- [x] Hand-versus-range equity using the 1,326-combination range representation, with removed cards. (Range text includes `random` and per-item weights such as `QQ:0.5`.)
- [x] Seeded random number generator passed in.

Tested against a slow reference equity in `tests/equity/` (plain loops over every opponent hand and board, scored with the M1 reference evaluator) on 175 generated random small spots (spots where every deal has two opponents sharing a card are skipped; the test requires at least 150), including multiway spots, dead cards and weighted ranges; Monte Carlo agrees within 4 standard errors. Also: equities sum to 1, identical hands get identical equity, and exact heads-up preflop covers all 1,712,304 boards. AsAh against KdKc is 81.26%. The only outside figure used is the 82% from `CLAUDE.md`. Measured times per query are in `docs/architecture.md` (1 to 30 ms).
- **Checks:** AA versus KK preflop is about 82% to 18% and other known matchups agree within a stated tolerance; same seed gives the same result; time per query measured and reported.

## M5: Strategy tables (placeholder)

- [x] Table file format and loader, keyed by player count, position, stack bucket and action history. (Plain text behind the `StrategyTable` interface; a binary format for solver tables comes later.)
- [x] A small hand-written `preflop_placeholder` chart so the pipeline works end to end. Mark it clearly as not solver data. (`data/strategy/preflop_placeholder.strategy`; every lookup carries `source = placeholder`.)
- [x] Lookup API returning action frequencies.
- **Checks:** lookup tests; loading a file with a wrong version fails with a clear error.

## M6: Advice

- [x] `advise(HandState, OpponentStats) -> Advice` with action, size, mix, equity, required equity, confidence, reason. (`advise(AdviceInput, Rng)`: the input carries the starting table and events, which the history key needs, plus `OpponentStats`.)
- [x] Pot-odds logic, bet-size set, clamping to min-raise and stack. (Heuristic parameters in `AdviceParameters`, labelled heuristic; see `docs/architecture.md`.)
- [x] Multiway postflop lowers confidence.
- **Checks:** unit tests for fold, call and raise cases; the function has no hidden state.

## M6b: Range estimation

M6 only narrows ranges preflop, from the strategy table, and falls back to any two cards everywhere else.

- [x] Narrow each opponent's range after every action, preflop and postflop, using position and player count (and, once M8 exists, that opponent's stats). (`core/ranges/range_estimate.h`; `RangeModel` has the stats slot for M8.)
- [x] Postflop narrowing by how each combo connects with the board and the action taken (bet, raise, call, check), with the rule stated and its parameters in one place, labelled heuristic until sourced. (`data/ranges/postflop_actions_placeholder.txt`, `data/ranges/preflop_widths_placeholder.txt`.)
- [x] Replace the "random" fallback (and its call penalty) wherever a range can be estimated; keep it only where nothing is known.
- **Checks:** golden hands with expected range shapes after each action; equity against estimated ranges matches the reference equity on small spots; no range ever becomes empty silently (an explicit fallback with lower confidence instead).

## M7a: Desktop UI, main screen

- [x] Main table screen as in `docs/ui-mockup/Main.dc.html` and `docs/ui.md`, driven by the engine: top bar, table, advice card, action entry, card picker, hand timeline (view and undo). Session profit and the notes and stats panel show empty states, no sample numbers.
- [x] Rank-then-suit card picker with keyboard entry; only legal actions offered; raise entry with size chips (digits type the amount, Left/Right cycle the chips, Enter confirms). Final key map in `docs/ui.md`.
- [x] Advice computed on a background thread (newest job only, stale results dropped); the previous advice stays visible, marked stale, while new advice computes.
- [x] New table screen; every event saved as entered, in one database in the standard app data location; an unfinished hand is offered for resuming at start-up.
- [x] Inter bundled with its licence (`app/fonts/`), with the system font as fallback.
- **Checks:** a full hand can be entered with the keyboard only (Catch2 on the logic, Qt Quick Test on the real screen); editing an earlier action updates the advice (Catch2, through `AppModel::replaceEvent`; the edit dialog is M7b); the UI thread never waits for advice (a test checks the key press that triggers advice returns in under 16 ms); screenshot in `docs/screenshots/main.png`.

## M7b: Desktop UI, editing and table tools

- [x] Timeline: select a step (click, or Left/Right); Edit selected step dialog showing the old and new event and the effect on the pot, the advice and the stats before applying; insert and delete; the first illegal later event and the automatic fixes shown in the preview, and the illegal event highlighted for fixing after applying; hero's cards editable from the timeline.
- [x] Table tools (set dealer, set blinds, seat player, stand up, rebuy) and the `Ctrl+K` command palette, both with the same preview.
- **Checks:** editing an earlier action from the UI updates the advice (Catch2 on the logic; Qt Quick Test edits a raise by keyboard and checks the screen); every table tool works mid-hand (Catch2: rebuy, stand up, seat player, set blinds, set dealer). Screenshots: `docs/screenshots/edit_dialog.png`, `edit_dialog_conflict.png`, `table_tool.png`.

## M6c: Players yet to act

Found in the M7a screenshot: ace-king on the button, facing a raise and a call with both blinds still to act, was advised to fold, because the blinds, who had only posted, counted as full opponents holding any two cards.

- [x] Players who have not acted yet (still owing chips to call, for example the blinds facing a raise, or players behind hero facing a bet after the flop) are not counted as full opponents holding any two cards (`playersYetToAct`, `core/ranges/range_estimate.h`).
- [x] Their range reflects that they may fold or continue: each hand continues with a chance from the strategy table, the preflop widths or the postflop fold likelihoods, and hero's equity comes from `computeEquityWithPending` (`core/equity/equity.h`). Raise and bet decisions use a second run in which everyone left faces hero's raise; both runs share the sample budget of one.
- [x] The advice reason and confidence say when players still to act were estimated this way, and that chips they may add are not in the pot odds.
- **Checks:** the M7a screenshot spot (ace-king on the button, UTG raises to 6, CO calls, blinds to act) is advised to call, with 35% equity against 29% needed, not to fold (`tests/advice/test_pending.cpp`, `docs/screenshots/main.png`); ace-king against a single raise with the blinds to act is not a fold (heuristic model, without the chart); a player still to act is estimated differently from one who called; the equity limits (every hand stays: plain equity; every hand folds: equity against the rest; everyone folds: hero wins) hold within the Monte Carlo error; existing advice and range tests pass (two reason strings now say "equity if you raise / bet"). Timing: 157 to 195 ms for the slowest 9-player spots.

## M8a: Player records, stats, priors, advice using stats

- [x] A player record per seat (made when a hand starts, or for a new name); the same name, ignoring case, is the same player in every session; unnamed seats ("Seat 4") stay per session. Rename, merge and reset a player (palette commands, and buttons on the panel). No schema change: rename and merge update the player records and seat names; reset moves earlier hands to "<name> (before reset N)", which can be merged back.
- [x] Stat tracking from the stored hands (VPIP, PFR, 3-bet, fold to 3-bet, c-bet, fold to c-bet, aggression, WTSD), counting finished hands only, recounted when a hand is edited; shrinkage toward a stake-level prior (`data/opponent/priors_placeholder.txt`, placeholder).
- [x] Advice uses the stats: a known player's preflop widths and postflop likelihoods move by their shrunk stat over the prior, capped at 1.6x; the advice's tendency line names the stat that moved a range most (if at least 1.15x and based on at least 10 chances, both set in the priors file), and says the average is a placeholder.
- [x] Stats panel: each stat with its share and chances, hands seen, and what the advice uses.
- **Checks:** shrinkage formula tests; counting rules (walks, a checked option, 3-bet, fold to 3-bet, c-bet, fold to c-bet, aggression, WTSD, unfinished hands); identity across sessions and per-session unnamed seats; editing a finished hand recounts it exactly; rename, merge, reset and merging a reset back; a loose raiser's range is wider within the cap; the tendency line; the panel on the real screen (Qt Quick Test). Screenshot: `docs/screenshots/stats_panel.png`. Rebuilding the stats from 1,000 stored hands takes about 9 ms.

## M8b: Automatic and manual notes, session profit

- [x] Schema version 2: a dismissed flag on notes, so notes the user deleted stay deleted when a hand is analysed again. Before migrating, the database file is copied next to it (`<file>.schema-v1-backup`); the migration keeps all existing hands, events and notes.
- [x] Automatic notes from showdowns (river bluff, value overbet, thin value, slow-play) that nudge two note stats slightly (fading weights, a cap), with delete; manual notes (`N`), shown but never used in the math.
- [x] Session profit from per-hand results, buy-ins (first stack, rebuys, add-ons) and cash-out; End session with the mismatch warning.
- **Checks:** deleting a note gives stats identical to a player who never had it, and the note does not come back when the hand is analysed again; a manual note changes no stat; profit equals the sum of hand results (with a rebuy counted as a buy-in); the migration test builds a version 1 file and checks the backup and every session, player, hand, event and note after upgrading; note detection rules with their exact text; End session saves the result, warns about a mismatch and refuses a hand in progress; on the real screen, `N` adds a note and End session shows the mismatch (Qt Quick Test). Screenshots: `docs/screenshots/notes_panel.png`, `docs/screenshots/session_profit.png`.

## M9: Sitting out, coming back, dead posts (missed blinds as a hint)

Approved in a smaller form (December 2026): the user controls missed blinds; the app never posts anything automatically.

- [x] Table events `SitOut{seat}` and `SitIn{seat, waitForBigBlind}`: before the first post they change this hand; after it, from the next hand.
- [x] `PostDead{seat, amount}`: dead money posted by hand, from before the first post until the action starts. It goes in the pot, does not count toward the bet to match, and is not voluntary (no VPIP); it counts in hero's profit like any chips put in.
- [x] The missed-blind flag (`Seat::missedBlind`, column `missed_blind` unchanged) stays a hint: it is kept from hand to hand until the player is dealt in again, and the seat card shows "May owe a blind". Pending changes show as "Sits out next hand" or "Back next hand".
- [x] Palette commands `sitout 4`, `back 4`, `back 4 wait`, `dead 4 1`, and table tools Sit out, Back in, Post dead.
- **Checks:** golden hands for sitting out and back before the blinds, after the blinds, waiting for the big blind, and a dead post; the replay and undo/redo property tests generate the new events; every event type saves and loads, including a legal hand with the new events; the palette commands and seat hints in the app tests.

## M10a: Advice log and Study review logic

The data and logic behind the Study review screen (approved December 2026). The screen itself is M10b.

- [x] Schema version 3: an `advice_log` table (one row per decision of hero's: the advice on screen when hero acted, with its source label, table name and version, app version and time). A backup copy is made before upgrading; a migration test checks that hands, events, notes and players survive.
- [x] The app writes a row when hero acts on advice that is on screen for that spot (no row when no advice was shown). Edits keep the log in step: undoing or erasing hero's action deletes its row; changing hero's own action keeps it; editing an earlier step marks later rows outdated (and moves them when steps are inserted or erased).
- [x] Review logic (`app/logic/review.h`, Qt-free): the hands list (newest first, with the number of decisions that differed when every decision was logged; a filter for hands that differed) and, per hand, each decision with the advice beside what hero did. Decisions without a row (hands saved before v3) are recomputed with the same seed and labelled "Recomputed now, not what was shown"; outdated rows say so and can be recomputed.
- [x] Verdicts: matched when hero's action is in the advised group (fold; check or call; bet or raise) or that group is in the advice's mix at least 10% of the time; a matching bet or raise more than a third off the advised size is flagged. Both numbers are in `data/review/review_settings.txt` (display choices, not poker statistics).
- **Checks:** storage round trip and edit adjustments of the log; the v2 to v3 migration with backup; logging when hero acts and not otherwise; the log following edits in the app; recomputed advice equal to the app's own for that spot and labelled; verdict rules at their thresholds; the hands list order, counts and filter.

## M10b: Study review screen

- [x] Review screen: the saved hands on the left; on the right the open hand's table at the selected decision, Previous / Next, and one card per decision with the advice beside what you did. Differences in amber (and said in words). Read-only; `Esc` returns to the live table. Opened from the Review button in the top bar and the `review` palette command.
- [x] Keyboard: `Up`/`Down` choose a hand, `Enter` opens it, `Left`/`Right` (and `Home`/`End`) move between decisions, `F` filters to hands that differed, `R` recomputes outdated advice.
- [x] Hands list time with 1,000 saved hands (random-hand generator, half of them with logged advice), Release build on Apple M6: 38 ms per build from a database file (27 ms in memory), 38 ms for the first build after opening the file. Under the 200 ms limit, so the list still replays each hand; no cached summary was added. The benchmark is `[.benchmark][review]` in `tests/app/test_app_review.cpp`.
- [x] Screenshots: `docs/screenshots/review_list.png` (the hands list) and `docs/screenshots/review_hand.png` (a hand whose decisions differed from the advice), made with `--demo --demo-open review` and `review-hand`.
- **Checks:** app tests drive the screen with keys (open from the palette, Up/Down/Enter, Left/Right/End within the decisions, F, Esc) and check the live hand is never changed; a QML smoke test opens the review from the top bar, opens a hand with the keyboard and returns with Esc.

## M11: Preflop solver pilot

Real strategy data from our own preflop solver (decision of December 2026; an open-source postflop solver such as TexasSolver stays on the list for after-the-flop tables later). Heads-up only first. Report: `docs/reports/m11_heads_up_pilot.md`.

- [x] Add a third strategy source value, `approximate`, for tables from a simplified game (this solver plays no betting after the flop). The UI and the advice reason label it clearly; a test checks that an approximate table can never be reported as `solver`.
- [x] Table format version 2: bet sizes in the history key (`BTN:open:2.5bb`), a raise mapped to the nearest size on a log scale; version 1 tables still load.
- [x] Heads-up preflop solver (CFR+) over the 169 hand classes with a fixed size set (`data/strategy/hu_preflop_tree.txt`), exact class equities (`data/equity/hu_class_equity.txt`), writing `data/strategy/hu_preflop_approximate.strategy` with `source approximate`. Play after the flop is replaced by equity at the flop.
- [x] Check it against a known result: heads-up push/fold, against the published HoldemResources chart (`data/reference/hu_push_fold_holdemresources.txt`). Result: calls match for 169 of 169 classes; pushes for 156 of 169, below the 95% bar set in the plan; every difference is a near-indifferent hand (at most 0.013 bb).
- [x] Measure and record run time, memory and disk.
- [x] Note how much error the equity-at-the-flop shortcut introduces, and how that was measured (exposure and a sensitivity probe, per stack depth).
- **Checks:** push/fold result matches within a stated tolerance (met for calls; pushes 92.3% of classes against a 95% bar, reported); measured run times recorded in `docs/architecture.md`; the approximate label shows in advice and cannot become `solver`.
- [x] Use the heads-up table for advice only with exactly two players dealt in and an effective stack of 10 bb or less (decision of December 2026, from the report); tests cover the depth boundary and the label. No 6-max or postflop model for now (on the Later list).

## Accuracy track (docs/accuracy_plan.md), one step at a time

### Part 6: accuracy benchmark, version 1

- [x] A spot file format (`data/benchmark/spots_v1.txt`, documented in `app/logic/benchmark.h`): every spot has a category, a cited source and a reference answer (a set of correct action groups, or a mix); spots are written with the palette's command syntax, and generators expand spots from a reference file. Adding a source and spots extends it.
- [x] Version 1 uses only references that exist or can be checked: the HoldemResources heads-up push/fold chart (big blind facing an all-in at 3 to 15 bb, small blind at 3 to 8 bb, classes within 0.5 bb of a published threshold left out), weak dominance (the unique nuts, or a free check: verified by enumeration in the tests) and an equity bound (verified with the exact class equities). 1,799 spots.
- [x] `tools/accuracy_bench` reports agreement by category and by stack; `--write-baseline` writes `data/benchmark/baseline_v1.txt`, and a test fails if the quick subset's agreement drops.
- [x] Today's agreement: 91.2% over 1,762 comparable spots (37 small-blind limps not comparable: the push/fold chart has no limp); big blind facing an all-in 86.7%, small blind push/fold 96.6%, dominance 100%, equity bound 100%. Details and causes: `docs/reports/accuracy_2026-12-12.md`.
- [x] Honesty fix: answers outside the reference's game (`notcomparable`) are reported apart, and the headline is agreement over comparable spots with the excluded count beside it. The push/fold categories measure consistency with the chart our solver was checked against, not independent accuracy.
- [x] A bug it found, fixed with a test: an advised all-in that only calls was counted as a raise (by the benchmark and by the Study review verdict).
- [x] Short-stack depths: the heads-up table is also solved at 3, 4, 5 and 8 bb, each stack using the nearest solved depth at or below it; the 10 bb limit is unchanged. Benchmark 91.2% → 96.3% over comparable spots, nothing worse at any stack.
- [x] 12 to 15 bb: the shoving range there comes from the placeholder widths, which read a shove as any open (80%); no principled depth-dependent width exists without using the reference itself, extending the table, or real-player data (part 5), so no width was changed. The advice now says when an all-in was read as any raise. Agreement unchanged (83.7% and 80.1%).
### Part 1: charts you supply

- [x] The `poker-chart 1` text format (`core/strategy/chart.h`): header (name, your source label, kind imported unless you write solver, players, stack), situations (open, vs-open, vs-3bet, vs-4bet with sizes), actions with hands and frequencies, shorthand (22+, A2s+, KTo-K8o), "rest". The validator reports every error by line (bad keywords, positions, sizes, impossible situations, hands, frequencies above 1, classes left without an action, duplicates) and refuses a chart with any error. `tools/chart_check` checks files. Sample: `data/charts_sample/sample_6max_100.chart`, marked as invented.
- [x] Lookup and labels: charts in `~/Library/Application Support/Poker Advisor/charts/` (`*.chart`) load at start-up with the app's own database (never with `--database`, so tests and demos don't read them); a file with errors is refused and its errors are shown with the data-file errors. A new source, `imported`, carries your label ("Imported chart (your label)"), confidence Medium and the note "imported chart, not checked by the app"; `solver` only with `kind solver`. Your charts answer first (over the heads-up approximate table too), at the nearest charted stack at or below the effective stack; missing spots fall back as before. Placeholder opponent ranges behind the equity shown are still flagged and noted, but no longer lower the confidence of advice that comes from a strategy table.
- [x] Pio/Monker-style range files: an action line can read its hands with `from <file>` (a plain file name in the chart's folder). Range text: hands separated by commas or line breaks, `:frequency`, combos (`AhKh:0.5`) averaged into their class with missing combos counting as 0. Sample: `data/charts_sample/sample_pio_6max_100.chart` with `sample_pio_open_utg.txt`, both marked as invented.
- [x] Guide: `docs/charts.md` (format, example, shorthand, Pio-style range files, checking a file, common mistakes).

## Later

Heads-up postflop strategy tables (an open-source postflop solver plus a converter is the candidate), an optional "hide advice until I act" setting (the advice card stays covered until the user enters their own action, for practising decisions), revisiting the raise thresholds (ace-king facing a raise and a call is often a re-raise; this needs real strategy data), quick tags such as tilting (a bounded adjustment), amounts in cents (so $0.25/$0.50 can be entered), a starting stack for each player at table setup, 6-max push/fold at short stacks (checkable against published charts), a model for betting after the flop, importing preflop charts from a text file the user supplies into our table format, tournament mode, phone builds. See the roadmap in `docs/architecture.md`.
