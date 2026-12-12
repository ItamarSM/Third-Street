# Accuracy plan: 6 to 9 players, about 100 big blinds

Status: **approved (December 2026), done one step at a time**. Part 6 (benchmark, version 1) is done: `docs/reports/accuracy_2026-12-12.md`. Part 1 (charts you supply) is done: `docs/charts.md` in the recommended order, each step waiting for approval before the next. Decisions:
- Downloads (the PHH dataset, a TexasSolver fork's source) only at the step that needs them.
- Before building any fork: check its provenance (who maintains it, its history, whether other mirrors match), build it in an isolated folder, and never run it with elevated permissions.
- No Rust cross-check for now (postflop-solver is not used).
- There are no charts to import yet: the import format is designed as planned, without waiting for charts.

**PHH caveat (repeated in the header of every file derived from it):** the PHH no-limit hands are online hands from July 2009, and may not match today's live $1/$2 players.

**The goal** is the most accurate advice the app can give at full-ring and 6-max no-limit hold'em tables with about 100 big blinds.

**How accuracy is measured.** Accuracy means agreement with solver answers on a fixed benchmark of spots (part 6). Where no solver answer exists (pots with three or more players), it means agreement with the best available reference, clearly labelled as weaker.

**What the app stands on today:**
- **Preflop:** a hand-written placeholder chart, plus our own heads-up approximate table, used only at 10 bb or less.
- **After the flop:** equity against estimated ranges, with heuristic thresholds.
- **Ranges and opponents:** placeholder range widths and placeholder priors.

Everything outside heads-up push/fold is unmeasured.

**Sources and estimates.**
- Every tool and data set below is cited.
- Each link was checked on 12 December 2026, unless the text says it could not be read.
- Effort and time figures marked *estimate* are mine. Each would be measured in its first step and reported before going further.

---

## Summary and recommended order

| # | Part | First step | Effort for the first useful result | Main risk |
|---|---|---|---|---|
| 6 | Accuracy benchmark | Harness, plus 50 heads-up flop spots with solver answers | 4–6 days | It only covers spots we can solve |
| 1 | Real preflop charts | Import charts you supply (text) | 3–4 days | Licence: charts you buy cannot ship with the app |
| 2 | Strategies after the flop | TexasSolver offline batch, for a first family of heads-up flop spots | 1.5–2 weeks, plus about 2 days of computing | AGPL tools, and the original repository is gone (404) |
| 5 | Real-player data | Import the PHH dataset (21.6 M online hands) to replace the placeholder priors | 1–1.5 weeks | The data is from 2009 and online-only |
| 4 | Ranges from strategies | Narrow ranges with real chart and solver frequencies, blended with population data | 1 week, after parts 1 and 2 | Real players are not balanced |
| 3 | Three or more players | Better heuristics, measured against Pluribus's play; keep confidence low | 1–2 weeks | No open solver exists to check against |

**Recommended order:**
1. Build the benchmark first (part 6), so every later step shows a measured gain or loss.
2. Do the chart import (part 1) and the PHH import for priors (part 5); they are independent of each other.
3. Do heads-up postflop solving (part 2), then ranges (part 4).
4. Do multiway (part 3) last, because it has the weakest reference.

**What I'd ask you to approve before each step:**
- Downloading and running third-party tools, which are AGPL-licensed and are run as separate programs, never linked into the app.
- Downloading data (CC BY 4.0).
- Adding Rust, needed only if we use postflop-solver. CLAUDE.md asks me to check before adding dependencies.

---

## 1. Real preflop charts

| Option | What it is | Effort (*estimate*) | Risks |
|---|---|---|---|
| **A. Import charts you supply** (recommended first) | A tool and an app command that read preflop charts from a text file you provide (range strings like `AA,AKs,AQo:0.5`, one per spot), and convert them to our table format (format 2, with sizes in the history key). Already on the Later list. | 3–4 days: parser, spot mapping, tests, an "imported" source label | Charts you buy from a training site are licensed to you, so they stay on your machine and are never shipped. Charts often cover only some spots (opens, versus an open, versus a 3-bet), one stack depth, and 6-max or 9-max only. Missing spots fall back to the current advice, and the label says which source answered. |
| **B. An existing open-source preflop solver** | I found no maintained open-source multiway preflop solver. The closest are experimental CFR projects: [serene](https://github.com/guy477/serene) (6-max; its README calls the code poorly maintained and limited for memory reasons) and [PokerAI](https://github.com/ivng8/PokerAI) (a 6-max blueprint bot loosely inspired by Pluribus; completeness unverified). [b-inary/poker-cfr](https://www.github.com/b-inary/poker-cfr) targets heads-up push/fold. Commercial multiway preflop solving exists, for example GTO Wizard's [multiway preflop solver](https://www.pokernews.com/news/2026/02/gto-wizard-launches-multiway-preflop-solver-50550.htm), but it is not open. | Weeks to get either research project running at useful scale, with no guarantee of quality | High: unmaintained code and unknown accuracy |
| **C. Extend our own solver to 6–9 players** | Our heads-up pilot (`docs/reports/m11_heads_up_pilot.md`) measured how much the "no betting after the flop" shortcut decides: 61% of the pot at 100 bb heads-up. It would be worse multiway. With three or more players, CFR has no equilibrium guarantee and exploitability is not a usable check. Pluribus reached superhuman 6-player play with a large abstraction and search, not a plain CFR table ([Brown & Sandholm, Science 2019](https://par.nsf.gov/biblio/10119653)). | 3–6 weeks (*estimate*), plus 3-way equity tables | High: numbers that look precise but rest on the shortcut |

**Recommendation:** start with option A, keeping the charts private to your machine. Don't do option B. Revisit option C only after there is a postflop model for the shortcut's terminals (parts 2 and 4).

## 2. Strategies after the flop

**Open-source solvers:**

| Solver | Facts (with sources) | Fit |
|---|---|---|
| **TexasSolver** (C++) | **License:** AGPL-3.0, from its README (read via the [Textcat/TexasSolver](https://github.com/Textcat/TexasSolver) fork; the original [bupticybee/TexasSolver](https://github.com/bupticybee/TexasSolver) returned **404** on 12 Dec 2026). **Interface:** a console solver driven by a text file (`set_pot`, `set_effective_stack`, `set_board`, `set_range_ip`, `set_range_oop`, `set_bet_sizes`, `build_tree`, `start_solve`, `dump_result output_result.json`). **Players:** exactly two ranges (in and out of position), so heads-up only. **Benchmark** (README; one flop spot, SPR 10, 6 threads, unstated hardware): 172 s, 1,600 MB, 0.275% exploitability. **Platforms:** Mac, Linux, Windows, via release packages or `cmake`. **Licensing:** its Chinese FAQ (via search, [gitee mirror](https://gitee.com/icybee/TexasSolver)) reportedly restricts redistributing the binary and using it in commercial software without a commercial licence. | Best fit: it has a CLI and JSON output. We'd build it ourselves on Apple Silicon (the README doesn't mention Apple Silicon). |
| **postflop-solver** (Rust library) | **License and status:** AGPL-3.0; development suspended in October 2023 ([README](https://www.github.com/b-inary/postflop-solver)). **Interface:** a library with no CLI; built with `cargo`; game trees saved with `bincode`. **Features:** optional 16-bit compression; a "bunching effect" feature that accounts for up to four folded players. It solves two-player pots. **Benchmarks:** none given. | A good second engine for cross-checking, but needs Rust and a small wrapper program |
| Desktop Postflop / WASM Postflop | GUIs over postflop-solver ([desktop-postflop](https://github.com/dylan-chong/desktop-postflop) fork); also suspended | For hand-checking only |

**Running them offline on your Mac:**
- **Build:** a TexasSolver fork with `cmake` (or postflop-solver with `cargo`, after your approval).
- **Isolation:** each runs as a separate process from a new tool, `tools/solve_batch`. It writes one input file per spot and runs `console_solver -i spot.txt`, which writes JSON.
- **Licensing:** no solver code is linked into the app. Shipping the computed strategy files is a licence question I'd check with you first. AGPL covers the program; whether its output may be redistributed should be read in its licence terms and FAQ before any table leaves your machine.

**Time and disk (*estimates*, to be measured on the first 10 spots):**
- **Time per spot:** 3 minutes (from the 172 s benchmark). A first family of 100 flops is about 5 hours on one solve at a time; on 12 cores, two solves in parallel would take about 3 hours.
- **The full set:** all 1,755 suit-distinct flops (a number we'll compute ourselves when building the flop list) for one spot is about 90 hours. Too much at first; a representative subset first.
- **Memory:** about 1.6 GB per solve, per the benchmark.
- **Disk:** JSON size isn't documented. TexasSolver dumps flop and turn by default (`set_dump_rounds 2`), and one user reported a dump taking 20 minutes ([issue #52](https://github.com/bupticybee/TexasSolver/issues/52), via search). The plan is to convert each JSON at once to a compact format and delete it. Expect a few MB per flop after conversion; this will be measured.

**Which spots first** (the most common heads-up pots at 100 bb):
1. **Single-raised pots, opener in position against the big blind's call:** BTN vs BB, CO vs BB, HJ/LJ vs BB, plus SB vs BB (opener out of position). About 100 flops each, chosen by frequency-weighted coverage of flop textures.
2. **3-bet pots:** BTN vs a blind's 3-bet, and in-position 3-bettor vs the opener (lower SPR, so faster solves).
3. **Turn and river:** at first from the flop solve's dumped turn nodes. Rivers stay with today's equity advice until measured.

**Input ranges** come from the preflop charts (part 1). That ties postflop accuracy to chart quality, and the benchmark records which charts were used.

**Converting to our format.** Our text table is preflop-shaped: per hand class, with a history key. Postflop needs:
- the board, canonicalised by suit symmetry;
- the line so far, with sizes as fractions of the pot;
- per-combo frequencies, since suits matter on a board.

That is a new **format 3** (a binary file behind the existing `StrategyTable` interface, as planned in `strategy_table.h`). The converter `tools/import_texassolver` maps TexasSolver's action labels to our pot-fraction sizes. At lookup:
- a real bet maps to the nearest tree size on a log scale, as preflop does;
- an unsolved flop maps to the nearest solved flop by texture, and the advice says so and lowers confidence.

**Effort (*estimate*):**
- solver build and batch tool: 3 days;
- format 3 and converter: 4 days;
- lookup and advice wiring: 3 days;
- computing: about 2 days for the first family.

**Risks:**
- AGPL and redistribution terms.
- The original TexasSolver repository has disappeared (we'd pin a fork and record its commit hash).
- Size abstraction against real bets.
- Ranges in are only as good as the charts.

**Recommendation:** run 10 BTN vs BB single-raised-pot flops end to end first. Measure time, memory, JSON size and agreement with postflop-solver on the same spots, then decide on the full family.

## 3. Pots with three or more players

**What exists:**
- **Open solvers are heads-up.** Both open solvers above solve two-player pots. postflop-solver's "bunching effect" only accounts for players who have already folded.
- **Commercial three-way solving exists:** GTO Wizard reports multiway solving for three players on its top tier ([PokerNews, Feb 2026](https://www.pokernews.com/news/2026/02/gto-wizard-launches-multiway-preflop-solver-50550.htm)). It is not open and can't feed our tables.
- **No ground truth:** there is no open solver answer to check multiway advice against. CLAUDE.md already requires lower confidence here.

**Plan:**
1. **Keep the equity approach.** Improve its inputs: better ranges (part 4, part 5) and players still to act (M6c).
2. **Calibrate the thresholds on data:** betting and calling thresholds per number of opponents, measured on real multiway pots in the PHH data (part 5). For example, how often a flop bet into three players is called. These replace today's heuristic numbers in `AdviceParameters`, each with its source.
3. **A secondary reference.** Pluribus played 10,000 six-player hands against professionals ([Brown & Sandholm 2019](https://par.nsf.gov/biblio/10119653)), and all 10,000 are in the PHH dataset ([Zenodo record](https://zenodo.org/records/13997158)). Its multiway decisions are play by a superhuman bot, not an equilibrium. Agreement with them is a useful but weaker check, and it stays labelled as such in the benchmark.
4. **Optional "pseudo heads-up" reduction**, for a heads-up postflop table after a multiway preflop: treat the most likely continuing opponent as the one opponent, with the others' ranges as dead cards. It is an approximation, measured against Pluribus's decisions before it's ever used.

**Effort (*estimate*):** 1–2 weeks after part 5.

**Risks:** weak references, so improvements may not show cleanly.

**Recommendation:** do this last, and keep multiway confidence Low until it shows a measured gain.

## 4. Ranges from solver strategies

**How it works today:** our range estimator already narrows each opponent's range by strategy-table frequencies when a table covers the spot (`core/ranges/range_estimate.cpp`), and falls back to placeholder widths. Real tables make this real:
- **Preflop:** each combo's weight is multiplied by the chart's frequency for the action taken (open, call, 3-bet), using the size-mapped spot.
- **After the flop:** the same with the solver's per-combo frequencies at each node reached (format 3). Board cards and hero's cards are removed as now.
- **Off-tree actions** (a size the tree doesn't have) use the nearest size. When the gap is large, the advice says so and lowers confidence.
- **Blend with real play:** solver ranges assume balanced play, and real players differ. Each narrowing step mixes the solver frequency with the population frequency from part 5, weighted by how much we know about the player. This is the shrinkage formula we already use for stats, with player data pulling toward their own tendencies.

**Effort (*estimate*):** 1 week once parts 1 and 2 have produced tables. Most of the plumbing exists.

**Risks:**
- Off-tree lines.
- The solver-versus-population blend is a modelling choice, which the benchmark must justify.

**Recommendation:** wire preflop narrowing to the imported charts as soon as part 1 lands (2 days), and postflop after part 2.

## 5. Data on how real players play

| Source | What it is (with sources) | Use | Caveats |
|---|---|---|---|
| **PHH dataset** (recommended, with the caveat above) | [A Dataset of Poker Hand Histories](https://zenodo.org/records/13997158), DOI 10.5281/zenodo.13997158, **CC BY 4.0**, a 1.9 GB zip. **No-limit hold'em hands:** 21,605,687 online hands from 1–23 July 2009 (HandHQ, 25NL to 1000NL), from Absolute, Full Tilt, iPoker, Ongame, PokerStars and PartyPoker. **Also included:** all 10,000 Pluribus hands and 83 televised WSOP 2023 hands. **Format:** PHH ([paper](https://arxiv.org/abs/2312.11753); [spec, MIT](https://www.github.com/uoftcprg/phh-std)). | Per-stake population priors to replace `priors_placeholder.txt` (opening, 3-bet and c-bet frequencies by position and table size); multiway calling rates (part 3); showdown hands for range checks | The data is from 2009, and today's games are tighter and more solver-influenced. It is online-only, not live. Cards are known only at showdown. CC BY requires attribution in the app and docs. |
| IRC Poker Database | [Michael Maurer's IRC Poker Database](https://poker.cs.ualberta.ca/irc_poker_database.html) (U. Alberta), about 10 M hands logged 1995–2001 on IRC channels; licence not stated on the page | Little: mostly play money and very old | Not recommended |
| **Your own hands** | Every hand you enter is in the app's database | The most relevant population over time; the M8 stats already use it per player | Small at first |

**Plan:**
- **Importer:** an offline importer, `tools/import_phh`, a C++ parser for the PHH subset we need, with no new library dependency.
- **Stats:** it computes population stats per stake band and table size with the same `countHand` code the app uses, then writes `data/opponent/priors_phh2009.txt`. Each number in that file is sourced: dataset, filter and hand count. Its header says the data is online hands from 2009 and may not match today's live $1/$2 players.
- **Placeholder priors:** the placeholder file stays until you approve the switch.
- **Disk:** about 2 GB zip plus the unzipped files. Processed once; only the small priors file is kept.

**Effort (*estimate*):** 1–1.5 weeks.

**Risks:**
- The data is old.
- Stake mapping (2009 online stakes against your live game).
- Parsing edge cases (the format has 11 variants; we read only no-limit hold'em).

**Recommendation:** start this alongside part 1. It replaces placeholder priors with sourced numbers, the open item CLAUDE.md lists.

## 6. Accuracy benchmark

**What it is.** A fixed, versioned set of spots in `data/benchmark/`, each:
- a table setup;
- the events up to hero's decision;
- hero's cards;
- a reference answer: the solver's action frequencies for that exact combo, with the reference's tree, accuracy and source recorded.

The tool `tools/accuracy_bench` runs the app's `advise()` on every spot.

**Measures:**
- **Agreement:** the share of spots where our action is in the reference's mix at least 10% of the time (the same rule as the Study review verdict).
- **Exact agreement:** our action is the reference's most frequent action.
- **Frequency distance:** total variation between our mix and the reference's, for table-based advice.
- **Size agreement:** the share of bet and raise sizes within a third of the reference's.
- **Expected-value loss** of our action against the reference's best, where the reference gives action values. Whether TexasSolver's JSON includes them will be checked on the first spots.

Results are reported per category and in total, with the number of spots, so a percentage is never shown without its base.

**Spot set, version 1 (*estimate* about 250 spots):**

| Category | Spots | Reference | Strength |
|---|---|---|---|
| Heads-up preflop, 6–100 bb | 50 | Our own heads-up solver (exploitability measured) | Strong in its own simplified game; deep stacks rest on the shortcut, so they're labelled so |
| Heads-up flop, single-raised pot, 100 bb | 100 | TexasSolver at 0.3% exploitability, ranges from the imported charts | Strong for that tree and those ranges |
| Heads-up flop, 3-bet pot, 100 bb | 50 | Same | Same |
| Multiway (three or more players) | 50 | Pluribus's actual decisions (PHH) | Weak: one bot's play, not an equilibrium |

**How it runs:**
- **Regression test:** a fast subset (about 30 spots) runs in `ctest`, comparing with a stored baseline so a change that lowers agreement fails the build.
- **Full run:** a separate command; its report goes to `docs/reports/accuracy_<date>.md`.

**Effort (*estimate*):**
- harness and format: 2 days;
- 50 heads-up preflop spots from our solver: 1 day;
- 50 flop spots with TexasSolver: 2–3 days, including the solver build from part 2.

**Risks:**
- The benchmark measures only what we can solve, mostly heads-up.
- Solver answers depend on the tree and the input ranges, so all are versioned.
- Overfitting to the set: a held-out half is kept and only reported, never tuned on.

**Recommendation:** build this first. The first report shows today's baseline (placeholder chart and equity heuristics), so every later part can show its measured effect.

---

## Decisions

1. **Approval of this plan and its order:** approved.
2. **Permission to download:** granted, only at the step that needs it, with the provenance check above before building a fork.
3. **Rust:** decided: no Rust cross-check for now.
4. **Your charts:** none yet. The import format is designed as planned (range strings per spot), without waiting for charts.
