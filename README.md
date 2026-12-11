# Poker Advisor

A Texas Hold'em advisor for desktop (Windows, macOS, Linux). You enter the table setup and every action as it happens; the app answers fold, check/call or raise, with a size and a one-line reason. Study mode (post-hand review) is the default; Live mode is opt-in, because real-time assistance is banned by most online sites and many card rooms.

Design docs: `docs/architecture.md` (system design), `docs/ui.md` (screens), `docs/tasks.md` (milestones). Project rules for contributors: `CLAUDE.md`.

## Requirements

- CMake 3.21 or newer
- A C++20 compiler (Clang 15+, GCC 12+, MSVC 2022)
- Catch2 v3 for tests: used if installed, otherwise CMake downloads v3.7.1 at configure time (needs network once)
- Qt 6.5 or newer (Quick module) for the desktop app, optional: without it the app is skipped and the core library and tests still build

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

## Layout

```
core/    C++20 library, no Qt (cards, state, equity, ranges, strategy, opponent, advice, storage)
app/     Qt 6 UI (QML)
tests/   Catch2 tests
tools/   offline tools
docs/    design docs and UI mockup
```

The hand-evaluator speed test is hidden from `ctest`. Run it by hand:

```sh
./build/tests/poker_tests "[.benchmark]"
```

## Formatting

C++ code follows `.clang-format`: `clang-format -i <files>`.
