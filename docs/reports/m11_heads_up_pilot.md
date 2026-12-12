# M11 pilot report: heads-up preflop solver

December 2026. Release build on an Apple M6 (12 cores), macOS. Every number below was measured by `tools/hu_preflop` (commands at the end) or by the tests. Nothing is from memory.

## Summary

- **The solver works and is fast.** All 8 stack depths solve to under 0.5 mbb per hand in 6 s in total, including the sensitivity runs, with 8 MB of memory. The one-time exact equity matrix took 3 minutes.
- **The push/fold check passes for the big blind and falls just short of my bar for the small blind.** Solving every 0.1 bb from 1.1 to 20 bb, our result agrees with the published chart:
  - on 99.85% of (hand, stack) cells for the push and 99.98% for the call;
  - on 169 of 169 hand classes for the call;
  - on 156 of 169 for the push. The plan's bar was 95%, about 161, so this is **not met**.

  The 13 push classes differ only on short stretches of stacks. Each is a hand our solution mixes or finds near-indifferent: every gap is at most 0.013 bb per hand. Several are the hands the chart itself marks as irregular (63s, 53s, 43s).
- **The shortcut matters from about 15 bb up, and it shows.**

  | Depth | Hands at the shortcut | Pot share at the shortcut |
  |---|---|---|
  | 6 bb | 0.1% | 0.1% |
  | 10 bb | 14% | 4% |
  | 20 bb | 53% | 17% |
  | 100 bb | 67% | 61% |

  At 15–20 bb the solution limps 55–68% of hands. That is an artifact: with no betting after the flop, a limp keeps its full equity for free.
- **My recommendation:** the 6 bb depth is trustworthy, and 10 bb mostly is. From 15 bb up, don't use this table for advice; that needs a postflop model. Details in [Which depths to trust](#which-depths-to-trust).

## What was built

- **`tools/preflop/` library and the `hu_preflop` tool:**
  - an exact class equity matrix;
  - the tree, with its sizes in `data/strategy/hu_preflop_tree.txt`;
  - CFR+;
  - exact best response;
  - the push/fold comparison;
  - the table writer.
- **`data/equity/hu_class_equity.txt`:** all-in equity of each of the 169 classes against each other, computed exactly. Each class pair is averaged over every combo pair that shares no card, and each combo pair is enumerated over all 1,712,304 boards. Together with the combo-pair counts this makes every value in the tree exact, card removal included.
- **`data/strategy/hu_preflop_approximate.strategy`:** format 2, `source approximate`, 8 buckets, 429 KB. After this report it was approved for advice only heads-up at an effective stack of 10 bb or less.
- **`data/reference/hu_push_fold_holdemresources.txt`:**
  - **Source:** the HoldemResources.net "HeadsUp Push/Fold Nash Equilibrium" charts, No Ante tab, https://www.holdemresources.net/h/poker-theory/hune/usage.html, fetched 2026-12-12.
  - **How it was transcribed:** by a script from the page's HTML, checked against the page's own two examples.
  - **Unknown:** the page does not state its blind sizes; we assume 0.5/1.
- **In the core:**
  - the `approximate` strategy source;
  - format 2 history keys with sizes and nearest-size mapping on a log scale;
  - `preflopSteps()`.

## Game tree

| Spot | Actions |
| --- | --- |
| Small blind (button) first | fold, limp, raise to 2.5 bb, all-in |
| Big blind vs limp | check, raise to 4 bb, all-in |
| Facing the first raise | fold, call, 3-bet to 3× the raise, all-in |
| Facing the 3-bet | fold, call, 4-bet to 2.2× the 3-bet, all-in |
| Facing the 4-bet | fold, call, all-in |
| Facing an all-in | fold, call |

- A sized raise that would leave less than a third of the stack behind becomes all-in.
- Stack depths and their buckets:

  | Depth | 6 | 10 | 15 | 20 | 30 | 50 | 100 | 200 |
  |---|---|---|---|---|---|---|---|---|
  | Bucket | 0-8 | 8-12.5 | 12.5-17.5 | 17.5-25 | 25-40 | 40-75 | 75-150 | 150+ |

## Run times, memory and disk

| Step | Time | Peak memory | Output |
|---|---|---|---|
| Equity matrix (47,008 distinct matchups after suit symmetry, 12 threads) | 179.3 s | 47 MB | 281 KB |
| Push/fold grid, 190 stacks to 0.05 mbb | 2.2 s | 5 MB | report only |
| Push/fold grid, 190 stacks to 0.005 mbb | 6.9 s | 5 MB | report only |
| Full tree, 8 depths, base and sensitivity runs, to 0.5 mbb | 6.0 s | 8 MB | 429 KB table |

### Full tree, per depth

| Stack | Decision nodes | Terminals (fold / all-in / shortcut) | Iterations | Time | Exploitability (mbb/hand) | SB value (bb/hand) |
|---|---|---|---|---|---|---|
| 6 bb | 8 | 7 / 4 / 3 | 150 | 0.0 s | 0.424 | +0.0377 |
| 10 bb | 8 | 7 / 4 / 3 | 250 | 0.1 s | 0.472 | -0.0279 |
| 15 bb | 10 | 9 / 5 / 4 | 300 | 0.1 s | 0.481 | -0.0566 |
| 20 bb | 12 | 11 / 6 / 5 | 450 | 0.2 s | 0.473 | -0.0683 |
| 30 bb | 14 | 13 / 7 / 6 | 500 | 0.3 s | 0.471 | -0.0607 |
| 50 bb | 16 | 15 / 8 / 7 | 600 | 0.4 s | 0.492 | -0.0599 |
| 100 bb | 16 | 15 / 8 / 7 | 1025 | 0.7 s | 0.493 | -0.0732 |
| 200 bb | 16 | 15 / 8 / 7 | 2150 | 1.4 s | 0.493 | -0.0740 |

The small blind's value includes the 0.5 bb it posts. Exploitability is measured exactly, by a best response for each player against the other's average strategy.

### Convergence: iterations (and seconds) until exploitability first fell below each level

| Stack | < 10 mbb | < 5 mbb | < 2 mbb | < 1 mbb | < 0.5 mbb |
|---|---|---|---|---|---|
| 6 bb | 25 (0.0 s) | 50 (0.0 s) | 75 (0.0 s) | 100 (0.0 s) | 150 (0.0 s) |
| 10 bb | 50 (0.0 s) | 75 (0.0 s) | 125 (0.0 s) | 175 (0.1 s) | 250 (0.1 s) |
| 15 bb | 75 (0.0 s) | 100 (0.0 s) | 150 (0.1 s) | 200 (0.1 s) | 300 (0.1 s) |
| 20 bb | 75 (0.0 s) | 125 (0.1 s) | 200 (0.1 s) | 300 (0.1 s) | 450 (0.2 s) |
| 30 bb | 75 (0.0 s) | 125 (0.1 s) | 200 (0.1 s) | 325 (0.2 s) | 500 (0.3 s) |
| 50 bb | 100 (0.1 s) | 150 (0.1 s) | 275 (0.2 s) | 400 (0.3 s) | 600 (0.4 s) |
| 100 bb | 175 (0.1 s) | 250 (0.2 s) | 450 (0.3 s) | 675 (0.5 s) | 1025 (0.7 s) |
| 200 bb | 300 (0.2 s) | 475 (0.3 s) | 850 (0.6 s) | 1350 (0.9 s) | 2150 (1.4 s) |

## Accuracy against the push/fold chart

**Method:**
- Solve the push/fold game (the small blind pushes or folds; the big blind calls or folds) at every 0.1 bb from 1.1 to 20 bb.
- A class "pushes" when its average frequency is above one half.
- Compare each (class, stack) cell with the chart.
- A disagreement within one 0.1 bb step of the chart's own boundary counts as rounding, since the chart prints one decimal.
- A class "matches" when it has no other disagreement.

| Measure | To 0.05 mbb | To 0.005 mbb |
|---|---|---|
| Largest exploitability on the grid | 0.0499 mbb | 0.0050 mbb |
| Cells agreeing, push (combo-weighted) | 99.79% | 99.85% |
| Cells agreeing, call (combo-weighted) | 99.94% | 99.98% |
| Classes matching, push | 154 of 169 (91.1%) | 156 of 169 (92.3%) |
| Classes matching, call | 166 of 169 (98.2%) | **169 of 169 (100%)** |
| Disagreements at a chart boundary | 45 (largest EV gap 0.0066 bb) | 14 (largest EV gap 0.0011 bb) |

**The push classes that do not match, at 0.005 mbb:** each class is listed with the number of grid stacks where it differs and the largest |EV(push) − EV(fold)| there, in bb per hand.

| Class | Stacks differing | Largest EV gap (bb/hand) |
|---|---|---|
| 63s | 6 | 0.013 |
| T3s | 2 | 0.010 |
| 92s | 2 | 0.009 |
| 94s | 7 | 0.009 |
| 53s | 1 | 0.008 |
| T2s | 3 | 0.007 |
| 43s | 11 | 0.005 |
| 84s | 11 | 0.005 |
| J8o | 8 | 0.002 |
| T5s | 2 | 0.001 |
| 74s | 2 | 0.001 |
| 96o | 1 | 0.001 |
| 86o | 1 | 0.0003 |

**How to read this:**
- Every difference is a hand whose push and fold are worth almost the same: at most 0.013 bb per hand of that class. Many are hands our solution plays mixed.
- The chart says it leaves out mixed strategies and was "re-calculated with a later version", with "very slight differences" possible.
- The rounding allowance is one 0.1 bb step, and the chart's thresholds are themselves rounded to 0.1.

So I read this as agreement in substance. But it is below the 95% per-class bar I set in the plan, and I'm reporting it as not met rather than moving the bar. A test now guards the measured result (`tests/tools/test_hu_preflop.cpp`).

## The shortcut: what "approximate" leaves out, and how much it matters

**What "approximate" means:** an equilibrium, within the measured exploitability, of a simplified game:
- only the sizes above;
- a call that is not all-in, or a check after a limp, ends the hand, and the pot is split by all-in equity over a random board;
- hands ending with a fold or a called all-in are exact.

**What it leaves out:**
- all postflop betting: bluffs, value bets, folds to bets;
- position after the flop;
- playability (suited and connected hands realize more than raw equity, weak offsuit hands less);
- stack-to-pot effects and implied odds;
- rake and antes;
- every size not in the tree.

### Exposure: how often hands end at the shortcut, under the solved strategies

| Stack | Ends with a fold | Ends all-in | Ends at the shortcut | Pot share at the shortcut | Average pot (bb) |
|---|---|---|---|---|---|
| 6 bb | 63.6% | 36.2% | 0.1% | 0.1% | 7.06 |
| 10 bb | 66.2% | 19.5% | 14.3% | 3.8% | 8.85 |
| 15 bb | 54.7% | 9.4% | 35.9% | 9.4% | 9.25 |
| 20 bb | 41.7% | 5.2% | 53.1% | 16.8% | 8.65 |
| 30 bb | 29.7% | 2.1% | 68.1% | 33.7% | 6.81 |
| 50 bb | 31.5% | 1.0% | 67.5% | 42.5% | 6.91 |
| 100 bb | 33.0% | 0.2% | 66.8% | 61.0% | 5.83 |
| 200 bb | 30.7% | 0.0% | 69.3% | 70.7% | 5.30 |

### Sensitivity

The probe re-solves with the big blind keeping 90% of its equity at shortcut terminals and the small blind getting the rest. This is a probe, not a claim about real equity realization. The table shows the combos whose most frequent action changes.

| Stack | First action (BTN) | BB facing the open | All nodes, weighted by reach | SB value change (bb/hand) |
|---|---|---|---|---|
| 6 bb | 3.2% | 8.9% | 2.3% | +0.0002 |
| 10 bb | 10.1% | 16.4% | 9.4% | +0.0145 |
| 15 bb | 24.7% | 12.7% | 18.9% | +0.0409 |
| 20 bb | 26.5% | 10.1% | 19.5% | +0.0717 |
| 30 bb | 18.6% | 33.0% | 22.3% | +0.1050 |
| 50 bb | 24.9% | 32.0% | 26.9% | +0.1525 |
| 100 bb | 42.5% | 23.1% | 33.8% | +0.2112 |
| 200 bb | 50.1% | 15.5% | 35.4% | +0.2309 |

**The 6 bb exception:** the change at 6 bb is mostly near-indifferent hands. With 0.1% of hands reaching the shortcut, the probe hardly changes the game: SB value changes by 0.0002 bb.

### Full tree against push/fold at short stacks

| Stack | SB value, full tree | SB value, push/fold | SB all-in first | SB open-raise | SB limp | SB fold |
|---|---|---|---|---|---|---|
| 6 bb | +0.0377 | +0.0382 | 68.0% | 0.3% | 0.1% | 31.7% |
| 10 bb | -0.0279 | -0.0454 | 47.4% | 0.0% | 25.8% | 26.8% |
| 15 bb | -0.0566 | -0.1272 | 26.5% | 0.2% | 55.5% | 17.8% |
| 20 bb | -0.0683 | -0.1832 | 11.7% | 9.3% | 67.6% | 11.3% |

At 6 bb the full tree is essentially push/fold: the same value within 0.0005 bb, and 68% all-in. From 10 bb up the small blind limps more and more, and its value rises well above push/fold. Part of that rise is real, since the full tree has more options. Part is the shortcut: a limp that is checked through keeps its full equity, with no bet to face after the flop. The two parts cannot be separated without a postflop model.

## Which depths to trust

| Depth | Hands at shortcut | Pot share | Probe changes (all nodes) | My view |
|---|---|---|---|---|
| 6 bb | 0.1% | 0.1% | 2.3% | **Trustworthy.** Effectively exact: matches push/fold. |
| 10 bb | 14% | 4% | 9.4% | **Usable with care.** Most money is decided by folds and all-ins, but a quarter of SB hands limp, and that part leans on the shortcut. |
| 15 bb | 36% | 9% | 19% | **Doubtful.** More than half of SB hands limp. |
| 20 bb | 53% | 17% | 20% | **Not trustworthy.** |
| 30–200 bb | 67–69% | 34–71% | 22–35% | **Not trustworthy.** Most of the pot is decided by the shortcut, and a fifth to a third of combos change their main action under a 10% tilt. |

If you want to use part of the table, I'd suggest the 0-8 bucket only, perhaps 8-12.5 as well, still labelled approximate. The deeper buckets need postflop play: the open-source postflop solver already on the Later list, or at least an equity-realization model with sourced numbers.

## View on 6-max

The heads-up pilot was cheap, so compute isn't the obstacle. The obstacles are these:

1. **The shortcut gets worse.** Deep heads-up already decides 61% of the pot at the shortcut. 6-max at 100 bb has more flat calls and more multiway pots. Equity-split terminals would decide even more of the game, and multiway equity realization is further from raw equity than heads-up.
2. **No equilibrium guarantee.** CFR for three or more players converges to a coarse correlated equilibrium at best. Exploitability is not a meaningful measure there, so we couldn't check the result the way push/fold checked heads-up. The only external check would be published 6-max push/fold (ICM-free) charts, and those cover short stacks only.
3. **Terminal values grow.**
   - A 3-way pot needs class-triple equities: 169³ ≈ 4.8M entries with card removal. My estimate is about 2 hours of exact enumeration, or Monte Carlo with error bars. This estimate hasn't been measured.
   - Per-iteration work grows from 169² to 169³ per three-way terminal, roughly 170 times more.
   - The tree grows with each extra player's fold/call/raise.

   My guess is minutes to hours per depth. That is still feasible, but unmeasured.

My view: a 6-max preflop solver with this shortcut is technically practical, but it would produce numbers that look precise while resting mostly on the shortcut at normal stack depths. 6-max push/fold at short stacks (all-in or fold) is the exception: it has no shortcut and could be checked against published charts. I wouldn't start full 6-max work until there is a postflop model for the shortcut terminals. That's your decision; I haven't started any 6-max work.

## Commands

```sh
./build/tools/hu_preflop equity data/equity/hu_class_equity.txt
./build/tools/hu_preflop pushfold data/equity/hu_class_equity.txt data/reference/hu_push_fold_holdemresources.txt --target-mbb 0.005
./build/tools/hu_preflop solve data/equity/hu_class_equity.txt data/strategy/hu_preflop_tree.txt data/strategy/hu_preflop_approximate.strategy
```

## Addendum (December 2026): short-stack depths

After this report, the table was also solved at 3, 4, 5 and 8 bb. Each stack now uses the nearest solved depth at or below it (buckets 0-4, 4-5, 5-6, 6-8, 8-10, 10-15, and so on up to 200+). The same method and label were used. The table is still used only heads-up at 10 bb or less. Measured the same way as above:

| Stack | Decision nodes | Iterations | Exploitability (mbb/hand) | Ends with a fold | Ends all-in | Ends at the shortcut | Pot share at the shortcut |
|---|---|---|---|---|---|---|---|
| 3 bb | 4 | 75 | 0.278 | 27.5% | 72.5% | 0.0% | 0.0% |
| 4 bb | 6 | 75 | 0.413 | 45.5% | 54.4% | 0.1% | 0.0% |
| 5 bb | 6 | 100 | 0.351 | 56.1% | 43.8% | 0.1% | 0.0% |
| 8 bb | 8 | 200 | 0.443 | 67.1% | 26.0% | 6.9% | 2.1% |

The 6 to 200 bb rows are unchanged from the tables above. All twelve depths, base and sensitivity runs, solve in 6.3 s with 9 MB peak memory. The table file is 529 KB (541,326 bytes).
