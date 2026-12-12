# Making a preflop chart file

You can give the app your own preflop charts. A chart file is plain text, and the app reads every `*.chart` file in

```
~/Library/Application Support/Poker Advisor/charts/
```

when it starts. Where a chart has the spot, its answer comes first, before the app's own tables. The advice then says "Imported chart (your label)", with confidence Medium and the note "imported chart, not checked by the app".

A file with any error is not loaded at all. Its errors appear on the main screen under "Some data files did not load".

## A complete example

```
format poker-chart 1
name coach_x_6max_100
source Coach X 6-max 100bb
players 6
stack 100

# UTG opens to 2.5 bb.
situation UTG open
raise 2.5 77+,ATs+,KQs,AQo+,A5s:0.5
fold rest

# The big blind facing that open.
situation BB vs-open UTG 2.5
raise 10 QQ+,AKs
call JJ-22,AQs-A2s,KQs-K9s,AKo-AJo,KQo
fold rest

# UTG facing a 3-bet to 8 from the button.
situation UTG vs-3bet BTN 2.5 8
raise 20 KK+
call QQ-TT,AKs,AQs,AKo
fold rest
```

The hands above are made up. `data/charts_sample/` in the project has this file as a sample; it is never loaded by the app.

## The header

| Line | Meaning |
|---|---|
| `format poker-chart 1` | Always the first line |
| `name coach_x_6max_100` | One word, different for each of your charts. Names containing `placeholder` or `approximate` are reserved for the app. |
| `source Coach X 6-max 100bb` | Your label. The advice shows it: "Imported chart (Coach X 6-max 100bb)". |
| `kind imported` | Optional; `imported` is the default. Write `kind solver` only if the chart really is solver output. The app never assumes it. |
| `players 6` | The number of players dealt in, 2 to 9 |
| `stack 100` | The stack depth in big blinds |

**Which chart is used at a given stack:** for a hand, the app uses your charts for that number of players whose stack is the **nearest at or below** the effective stack. With charts at 40 and 100 bb, a 70 bb spot uses the 40 bb chart. Below your smallest stack, no chart is used.

## Situations

Each situation starts with `situation`, then the position you are in, then one of the following:

| Situation | Example | Meaning |
|---|---|---|
| `open` | `situation CO open` | Everyone before you folded |
| `vs-open <opener> <size>` | `situation BB vs-open UTG 2.5` | The opener raised to 2.5 bb |
| `vs-3bet <3-bettor> <open> <3-bet>` | `situation UTG vs-3bet BTN 2.5 8` | You opened to 2.5; the 3-bettor raised to 8 |
| `vs-4bet <4-bettor> <open> <3-bet> <4-bet>` | `situation BTN vs-4bet UTG 2.5 8 20` | UTG opened, you 3-bet to 8, UTG 4-bet to 20 |

- **Positions:** UTG, UTG+1, UTG+2, LJ, HJ, CO, BTN, SB, BB. Use those that exist at your table size; heads-up there are only BTN and BB.
- **Sizes** are raise-to totals in big blinds. Write `allin` for an all-in.
- **Other bet sizes:** a real raise of a different size is matched to the nearest size your chart has.
- **Not in this version:** limped pots, squeezes and pots with callers.

## Actions and hands

Under each situation, one line per action:

```
raise 2.5 <hands>     a raise to 2.5 bb
call <hands>
allin <hands>
fold <hands>
```

**Hands:**
- **Classes:** `AA`, `AKs`, `AKo`, or `AK` for both suited and offsuit, separated by commas.
- **Shorthand:**
  - `22+` means every pair from 22 up.
  - `A2s+` means A2s to AKs.
  - `K9o+` means K9o to KQo.
  - `KTo-K8o` means KTo, K9o and K8o.
  - `QQ-99` means QQ, JJ, TT and 99.
- **Mixed hands:** add `:frequency`. `A5s:0.5` under `raise` means half the time; put the other half under another action, or let `rest` take it.
- **`rest`:** what is left of every hand, as in `fold rest`. It usually ends a situation.

**Every hand's frequencies in a situation must add up to 1.**

## Ranges from Pio or Monker

If you have range text like `AKs:0.5,QQ,JTs:0.25`, save each range in its own file next to the chart and point an action at it:

```
situation UTG open
raise 2.5 from utg_open_raise.txt
fold rest
```

How range files are read:
- Hands may be separated by commas or line breaks.
- Single combos such as `AhKh:0.5` are allowed. The app keeps one frequency per hand class, so combos are averaged: the class's missing combos count as 0.
- `from` takes only a file name in the same folder: no paths.

## Checking a file

The project builds a checker:

```sh
./build/tools/chart_check ~/Library/Application\ Support/Poker\ Advisor/charts/*.chart
```

It prints `OK` with a summary, or every error with its line number, for example:

```
coach.chart:8: QQ now adds up to 1.2, more than 1
coach.chart:9: check is not possible in these situations (open, vs-open, vs-3bet, vs-4bet)
coach.chart:15: this situation leaves 156 hand classes without an action: AKs, AQs, ... (add them, or end with 'fold rest')
```

**Common mistakes:**
- **A frequency above 1** for a hand across its actions.
- **Hands left without an action:** end each situation with `fold rest`.
- **A position the table size doesn't have:** for example UTG+1 at 6 players.
- **An impossible order:** for example `situation UTG vs-open BTN 2.5`, since the button acts after UTG.
- **A raise not above the bet faced,** or a size as large as the stack (write `allin`).
- **The same situation given twice,** in one file or in two charts with the same players and stack.

## Licences

Charts you buy are usually licensed to you alone. They stay in your charts folder and are never added to the project.
