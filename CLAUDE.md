# Poker Advisor

A Texas Hold'em advisor. The user enters table setup and every action as it happens, and the app answers fold, check/call or raise, with a size and a one-line reason. Read `docs/architecture.md` (system design) and `docs/ui.md` (screens and interaction) before changing anything.

## Status

Phase 1: desktop MVP (Windows, macOS, Linux). Phones come last. See the roadmap in `docs/architecture.md`. M0 (project skeleton) and M1 (cards and hand evaluator) are done. M2 (game state engine), M3 (storage), M4 (equity), M5 (placeholder strategy tables), M6 (advice), M6b (range estimation), M7a (desktop UI: main screen), M7b (desktop UI: editing and table tools), M6c (players yet to act), M8a (player records, stats, priors, advice using stats) and M8b (automatic and manual notes, session profit) are done. The M11 heads-up pilot (preflop solver; its approximate table drives advice heads-up at 10 bb or less) M9 (sitting out, coming back, dead posts; missed blinds as a hint) M10a (advice log, schema v3, Study review logic) and M10b (the Study review screen) are done. The accuracy track (`docs/accuracy_plan.md`) is under way one approved step at a time: part 6 (benchmark, version 1) and part 1 (charts you supply, `docs/charts.md`) are done; the next step waits for approval. Build commands are in `README.md`; progress is tracked in `docs/tasks.md`.

## How to start

1. Read, in this order: this file, `docs/architecture.md`, `docs/ui.md`, `docs/tasks.md`.
2. `docs/ui-mockup/Main.dc.html` is the visual reference for the main screen. It is HTML for a design tool and will not run on its own; read its markup for layout, colours, sizes and copy, and rebuild it in QML.
3. Do the first unfinished milestone in `docs/tasks.md`, and only that one. Each milestone lists its acceptance checks.
4. When a milestone's checks pass, tick it in `docs/tasks.md`, update any doc whose behavior changed, and give a short summary: what was built, what was tested, what is next. Then stop and wait.
5. If something in the docs is unclear or conflicts, ask instead of guessing. If the sandbox has no Qt installed, build and test the `core/` library first and say so.

## Definition of done (every milestone)

- The project configures and builds from a clean checkout with `cmake -S . -B build && cmake --build build`.
- `ctest --test-dir build` passes, with new tests for the new behavior.
- No placeholder data is presented as real. Placeholder strategy or stats files are named `*_placeholder.*` and say so in their first line.
- Docs are updated in the same change.

## Stack

- C++20 core library, no Qt dependency inside it.
- Qt 6 (C++ and QML) for the UI.
- CMake for builds, SQLite for local storage, Catch2 for tests.
- Ask before adding any other dependency.

## Repository layout (planned; `core/` subfolders are added by later milestones)

```
core/
  cards/       Card, Rank, Suit, CardSet, Deck; text parse/print ("Ah")
  state/       game state engine: events, rules, positions, pots
  equity/      hand evaluator and Monte Carlo / exact equity
  ranges/      opponent range estimation
  strategy/    solver table loader and lookup
  opponent/    stats, shrinkage priors, automatic notes, exploit adjuster
  advice/      combines the above into Advice
  storage/     SQLite access (hands, events, notes, sessions)
  util/        small shared helpers (locale-independent decimal parsing)
app/           Qt 6 UI (QML screens, HandController bridge)
  logic/       Qt-free app logic: hand session, keyboard input, background advice, screen text
tools/         offline tools (strategy table generation, the heads-up preflop solver, importers)
data/          shipped data files (strategy tables; placeholders are named *_placeholder.*)
tests/         unit, golden-hand and property tests
docs/
```

## Architecture rules

- **Event sourcing.** A hand is an ordered list of events. Current state is always recomputed by replaying them. Never mutate derived state directly.
- **Pure, deterministic core.** `advise(HandState, OpponentStats) -> Advice` has no hidden state. Random number generators are passed in and seeded, so any result can be reproduced.
- **No UI code in `core/`.** The UI reads state and sends events only.
- **Strategy by players in the hand,** not seats at the table. When that count changes, switch strategy tables.
- **Table events are allowed at any time:** SitDown, StandUp, SetButton, SetBlinds, MoveSeat, Rebuy, AddOn, SitOut, SitIn. Stack and status changes apply at the next hand once the first blind is posted. Missed blinds are a hint; dead blinds are posted by hand (PostDead).
- **Editing any past action** replays the hand, reports the first illegal later event, reverses and reapplies that hand's opponent stats, and marks old advice outdated.
- **Automatic notes.** Showdowns and revealed hands generate player notes that nudge stats slightly: each note is one weighted data point in the shrinkage formula, weights fade with time, and each stat has a cap. Notes can be deleted, which removes the nudge. Free-text user notes never enter the math; only quick tags do, as bounded adjustments.
- **Card entry is two steps:** rank, then suit. Only suits that still have that card are enabled. Keyboard entry must work (for example `a` then `h`).

## Poker correctness

- Texas Hold'em rules: min-raise rule, short all-in does not reopen betting, side pots, heads-up button posts the small blind and acts first preflop.
- Required equity for a call is `call / (pot + call)`.
- Multiway postflop has no solved baseline. Advice there is approximate and must lower its `confidence` field.
- Small samples shrink toward a stake-level prior: `(n * observed + k * prior) / (n + k)`.

## Testing

- Golden hands: recorded event lists with expected state at every step.
- Equity: check against known values (for example AA versus KK preflop is about 82% to 18%) within a stated tolerance.
- Property tests: replaying events always gives the same state, and undo then redo gives the same state.
- Every bug fix gets a test that fails without it.

## Compliance

The app has one mode, which always shows advice; reviewing saved hands is a separate Study review screen (later). Do not add features that read another program's screen or network traffic.

## Working agreements

- Keep changes small and focused. Update the docs in the same change when behavior changes.
- Ask before changing the event model, the `Advice` object or the storage schema, since other modules depend on them.
- Do not invent poker statistics. Put sourced numbers in a data file with a note on where they came from.
- Open items: source for per-stake population priors; a postflop solver (and licence) for the tables after the flop.
