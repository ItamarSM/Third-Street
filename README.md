# Poker Advisor

A Texas Hold'em advisor for desktop (Windows, macOS, Linux). You enter the table setup and every action as it happens; the app answers fold, check/call or raise, with a size and a one-line reason. It always shows advice; there is one mode.

Design docs: `docs/architecture.md` (system design), `docs/ui.md` (screens), `docs/tasks.md` (milestones). Project rules for contributors: `CLAUDE.md`.

## Requirements

- CMake 3.21 or newer
- A C++20 compiler (Clang 15+, GCC 12+, MSVC 2022)
- Catch2 v3 for tests: used if installed, otherwise CMake downloads v3.7.1 at configure time (needs network once)
- SQLite 3: the system one if CMake finds it (macOS has it; on Linux install `libsqlite3-dev` or your distribution's equivalent), otherwise CMake downloads the official SQLite 3.55.0 source and checks its SHA3-256
- Qt 6.5 or newer (Quick and QuickControls2 modules; QuickTest for the QML tests) for the desktop app, optional: without it the app and its QML tests are skipped, and the core library, the app's Qt-free logic and their tests still build

## Build and test

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

Qt installed with Homebrew (`brew install qt`) is found automatically. To build the app with Qt installed outside the default search path:

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/<platform>/lib/cmake
```

Options:

| Option | Default | Effect |
| --- | --- | --- |
| `POKER_BUILD_TESTS` | `ON` | Build the Catch2 test suite |
| `POKER_BUILD_APP` | `ON` | Build the Qt app (skipped with a warning if Qt 6 is not found) |
| `POKER_BUILD_TOOLS` | `ON` | Build the offline tools in `tools/` |
| `POKER_USE_BUNDLED_SQLITE` | `OFF` | Always build SQLite from the pinned official source instead of the system one |

## Run the app

```sh
open build/app/PokerAdvisor.app                 # macOS
./build/app/PokerAdvisor                        # Linux and Windows
```

It stores hands in `poker_advisor.sqlite` in the platform's app data folder (on macOS `~/Library/Application Support/Poker Advisor/`). Options: `--database <path>` uses another file (`:memory:` keeps nothing). To render the main screen with the mockup's sample hand into a PNG, without a display:

```sh
QT_QPA_PLATFORM=offscreen ./build/app/PokerAdvisor.app/Contents/MacOS/PokerAdvisor \
    --database :memory: --demo --screenshot docs/screenshots/main.png
```

Add `--demo-open edit`, `--demo-open conflict`, `--demo-open tool`, `--demo-open stats` `--demo-open notes`, `--demo-open review` or `--demo-open review-hand` to render the edit dialog, a deletion that breaks a later step, the Rebuy table tool, the stats panel after six sample hands, a player with an automatic note, or the Study review (its hands list, or a hand whose decisions differed from the advice); `--crop-top 84` keeps only the top bar (the images in `docs/screenshots/`).

When the app upgrades a database made by an older version, it first copies it next to itself as `poker_advisor.sqlite.schema-v1-backup`.

The QML smoke tests (`tests/qml/`) run offscreen as part of `ctest`. The keyboard map is in `docs/ui.md`.

The app bundles the Inter font (SIL Open Font License 1.1; `app/fonts/OFL.txt`, source and checksums in `app/fonts/SOURCE.txt`).

## Layout

```
core/    C++20 library, no Qt (cards, state, equity, ranges, strategy, opponent, advice, storage)
app/     Qt 6 UI (QML screens and the QML bridge)
app/logic/  the app's logic without Qt (entry flow, keyboard, background advice, screen text)
tests/   Catch2 tests
tools/   offline tools
data/    shipped data files (strategy tables)
docs/    design docs and UI mockup
```

The speed tests (hand evaluator and equity queries) are hidden from `ctest`. Run them by hand on a Release build:

```sh
./build/tests/poker_tests "[.benchmark]"
```

## Data files and tools

`data/` holds files the app reads: strategy tables, range data and opponent priors (`data/opponent/priors_placeholder.txt`). Files named `*_placeholder.*` are hand-written stand-ins and say so on their first line. `data/ranges/preflop_order.txt` is generated:

```sh
./build/tools/hand_order data/ranges/preflop_order.txt --verify
```

It takes about 3 hours on a 12-core machine (both runs). Neighbouring hands that cannot be separated at the sample cap are listed as tied in the file header.

The accuracy benchmark (`docs/accuracy_plan.md`, part 6) runs the app's advice on every spot of `data/benchmark/spots_v1.txt` and reports agreement by category (about 20 s):

```sh
./build/tools/accuracy_bench data [--list-disagreements] [--write-baseline data/benchmark/baseline_v1.txt]
```

Your own preflop charts go in `~/Library/Application Support/Poker Advisor/charts/`; the guide is `docs/charts.md`, and `./build/tools/chart_check <file.chart>` checks a file.

The heads-up preflop pilot (M11) has its own tool; the commands and measured results are in `docs/reports/m11_heads_up_pilot.md`:

```sh
./build/tools/hu_preflop equity data/equity/hu_class_equity.txt          # about 3 minutes
./build/tools/hu_preflop pushfold data/equity/hu_class_equity.txt data/reference/hu_push_fold_holdemresources.txt
./build/tools/hu_preflop solve data/equity/hu_class_equity.txt data/strategy/hu_preflop_tree.txt data/strategy/hu_preflop_approximate.strategy
```

## Formatting

C++ code follows `.clang-format`: `clang-format -i <files>`.
