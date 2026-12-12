# Poker advisor: desktop UI

Design mockup (sample data): `docs/ui-mockup/Main.dc.html` (also https://claude.ai/artifact/D2YKsfiPQFPstYoJDRqevD). The file is design-tool HTML: use it as a reference for layout, colours and copy, not as code to run.

Desktop comes first (Windows, macOS, Linux, built with Qt 6 and QML). Phones reuse the same screens with a touch layout later. Every number in the mockup is sample data.

## Main table screen

One screen holds the whole hand. Two columns under a top bar.

**Top bar**

- App name, a table chip (stakes, number of players, hand number) and a street chip.
- Review: opens the Study review screen (see "Other screens" below).
- Session profit (money and big blinds) with session time and hands (finished hands only; the sign carries the meaning, the colour repeats it), and End session: it opens the command palette with `end <tracked stack>`, shows the session's buy-ins, tracked stack and profit, warns when the cash-out typed differs from the tracked stack, and returns to the new table screen.

**Left column**

1. **Table.** Oval table with one card per seat: name, stack, position tag, last action. Position tags by number of players dealt in, clockwise from the button: 2: BTN, BB (heads-up the button is also the small blind); 3: BTN, SB, BB; 4: + UTG; 5: + UTG, CO; 6: + UTG, HJ, CO; 7: + UTG, LJ, HJ, CO; 8: + UTG, UTG+1, LJ, HJ, CO; 9: + UTG, UTG+1, UTG+2, LJ, HJ, CO. The first seat after the big blind is always UTG. Hero's seat is outlined in green and shows hero's two cards. The seat to act is marked. The dealer button sits next to the button seat. The pot and five board slots are in the centre; used slots fill as cards are entered. Folded and sitting-out seats are greyed. A seat may show a hint in amber: "May owe a blind" (the blinds passed the player while they sat out; nothing is posted automatically), "Sits out next hand" or "Back next hand".
2. **Table tools.** Set dealer, Set blinds, Seat player, Stand up, Rebuy, Sit out, Back in, Post dead, and Commands (`Ctrl+K`). All work at any moment, including mid-hand. Each opens the edit dialog for that table event, filled in from the table (the selected seat, the current button or blinds, 100 big blinds for a rebuy or a new player), with the same preview before it is added. Mid-hand, stack and seat changes take effect at the next hand, and the dialog says so. Set dealer and Set blinds correct the current hand; if the blinds already posted no longer fit, the change is still allowed and the step to fix is highlighted.
3. **Hand timeline.** Every event of the current hand as a chip. Select a chip (click it, or `Left` and `Right`) and press Edit selected step (`E`, or double-click), Insert before (`I`) or Delete step (`Delete`); each opens the edit dialog. Undo last removes the newest event. After any edit the advice, the pot and the opponent stats recompute, and the first illegal later event (if any) is highlighted for the user to fix. Events the engine fixed automatically (a call that became a check, a bet that became a raise, a bet larger than the stack that became all-in) are marked on their chips so the user can see what changed.
4. **Notes and stats for the selected player.** Core stats with the number of hands seen (built in M8a: VPIP, PFR, 3-bet, fold to 3-bet, c-bet, fold to c-bet, aggression and WTSD, each shown as its share with how many chances it is based on, for example "VPIP 33% (2/6)"; finished hands only, in every session under the same name), a line with what the advice uses (shrunk toward the placeholder priors), Rename, Merge into… and Reset stats (each opens the command palette with the command filled in), automatic notes (newest first, "Auto · hand 11 · ..."; Delete removes the note and its nudge, and it does not come back if the hand is analysed again), and a field for manual notes (`N` focuses it, Enter adds; shown but never used in the math). Each automatic note says what the app saw (for example "raised big on the river, all-in, showed no value hand: counted as a bluff") and has a Delete button that also removes its small stat nudge.

**Right column**

1. **Advice card.** Action and size in large type ("Raise to $24"), the solver mix, equity against the opponents' ranges, equity needed to call, confidence, and a short reason. A line names the opponent tendency that changed the advice.
2. **Action entry.** Header says whose turn it is. Only legal actions are offered: Fold, Call (with amount) or Check, Raise (Bet when nobody has bet). Raise sizes come from one-tap chips or a typed amount. Facing a bet the chips are Min, 3× and 4× the bet, and All-in; with no bet yet they are Min, ½ pot, Pot and All-in. Each chip is kept within the legal range, and chips that land on the same amount are merged (one at the whole stack is labelled All-in). Min raise is shown. The button for the advised action is filled green. When the hand needs something other than a betting action (cards, blinds, a pot award, the next hand), the panel says what to enter instead.
3. **Card picker.** Thirteen rank buttons, then four suit buttons. After a rank is chosen, suits with no copies left are disabled (ace of hearts in the mockup, since hero holds it). The cards already in use are listed above the picker.

## Interaction rules

- **Card entry is rank then suit,** by mouse or keyboard (`a` then `h`). When the app expects a card (hero's cards, flop, turn, river, showdown), the letter keys are card input. At other times they are action shortcuts.
- **Action shortcuts:** `F` fold, `C` call or check, `R` raise, `Enter` confirm, `Ctrl+Z` undo. The full key map is under "Keyboard" below. `N` (add a note to the selected seat) arrives with the opponent model.
- **Seat selection:** click a seat to select it. The notes panel follows the selected seat. The seat to act is selected automatically after each action.
- **Table events** (set dealer, blinds, sit down, stand up, rebuy, sit out, back in, post dead) are available from the table tools and from a command palette (`Ctrl+K`).
- **Command palette** (`Ctrl+K`, also `Cmd+K` on macOS): type a step as a short command and see the same preview as the edit dialog; `Enter` adds it. Seats are numbered from 1; the last field takes the rest of the line. Table: `button 3`, `blinds 2 3` (`0` for a dead small blind), `sit 7 200 Dana`, `stand 4`, `rebuy 4 100`, `addon 4 50`, `move 2 8`, `sitout 4`, `back 4` (dealt in again), `back 4 wait` (waits for the big blind), `dead 4 1` (a dead post, for example a missed blind; nothing is posted automatically). Hand: `fold 4`, `check 4`, `call 4`, `bet 4 10`, `raise 4 20`, `allin 4`, `post 2 1`, `ante 3 1`, `straddle 4 4`, `hero Ah Kd`, `board Qs 9d 4c`, `show 4 Jh Jd`, `award 1 4 6` (pot 1 is the main pot). Players: `rename Mika to Mikka`, `merge Mikka into Mika` (one player's hands join another's), `reset Mika` (starts their stats again; the earlier hands move to "Mika (before reset 1)", which can be merged back). An unnamed seat ("Seat 4") is renamed in this session only. Session: `end 312` (End session with a cash-out of 312), `review` (opens the Study review).
- **Standing up mid-hand** asks nothing: the seat's cards fold and its committed chips stay in the pot.
- **Advice refreshes after every event,** and the previous advice stays visible with a "stale" mark while the new one computes.
- **Hero's cards are asked for first,** right after the blinds are posted (they are posted automatically when a hand starts). `Esc` skips them; there is no advice until they are entered (`H` brings the entry back), and they stay editable through the timeline.
- **Every event is saved as it is entered.** If the app was closed in the middle of a hand, the next start offers to resume it (`Enter` resumes, `Esc` sets up a new table; the unfinished hand stays saved).
- **No sample numbers.** Profit starts at $0, and a player with no finished hands shows an empty state.

## Keyboard

Every key goes to the screen unless a text field has focus. Clicking a button does not take focus away from the screen, so shortcuts keep working after a click. What letters do depends on what the hand needs next:

| When | Keys | Effect |
| --- | --- | --- |
| A card is expected (hero's cards, board, showdown) | `2`–`9`, `t`, `j`, `q`, `k`, `a`, then `c`, `d`, `h`, `s` | Rank, then suit. A card already in use is refused with a message. |
| | `Backspace` | Drops the chosen rank, or else the last card entered |
| | `Esc` | Clears what was typed; with nothing typed: skips hero's cards, or marks a showdown hand as mucked |
| A betting action is expected | `F` | Fold |
| | `C` | Check, or call |
| | `R` | Opens raise entry (a bet when nobody has bet) |
| | `H` | Brings back hero's card entry after it was skipped |
| Raise entry is open (after `R`) | `0`–`9` | Type the amount; the first digit replaces the chip's amount |
| | `Left`, `Right` | Cycle through the size chips (Min, 3×, 4×, All-in, or the pot chips) |
| | `Backspace` | Deletes a digit |
| | `Enter` | Confirms; an amount equal to the whole stack is an all-in. `R` again also confirms. |
| | `Esc` | Closes raise entry without acting |
| Blinds to post (after undoing them) | `Enter` | Posts every missing ante and blind |
| A pot to award (cards could not decide it) | `1`–`9` | Adds or removes that seat as a winner; `Backspace` removes the last |
| | `Enter` | Awards the pot |
| Hand complete | `Enter` | Starts the next hand (the button moves on) |
| Raise entry closed | `Left`, `Right` | Select the previous or next timeline step (`Left` with nothing selected picks the newest) |
| A step is selected | `E` | Edit it (with nothing selected, `E` edits the newest step) |
| | `I` | Insert a step before it (with nothing selected, `I` adds a step at the end) |
| | `Delete` | Delete it, after the preview |
| | `Esc` | Clear the selection |
| Edit dialog or palette open | `Tab`, `Enter`, `Esc` | Move between fields; apply; cancel |
| Any time | `Ctrl+K` (also `Cmd+K` on macOS) | Command palette |
| Any time | `Ctrl+Z` (also `Cmd+Z` on macOS) | Undo the last event |
| | `Tab`, `Shift+Tab` | Move between buttons and fields; `Space` presses the focused button |
| New table screen | `Enter` | Starts the table (every field has a default); `Tab` moves between fields |
| Resume prompt | `Enter`, `Esc` | Resume the hand, or set up a new table |
| Study review open | `Up`, `Down` | Choose a hand in the list |
| | `Enter` | Open the chosen hand |
| | `Left`, `Right`, `Home`, `End` | Previous, next, first, last decision of the open hand |
| | `F` | Only hands that differed from the advice (again: every hand) |
| | `R` | Recompute advice marked outdated |
| | `Esc` | Back to the live table; every other key is ignored, so nothing reaches the live hand |

`N` (when the key has no other use) puts the cursor in the note field for the selected player; `Enter` adds the note, `Esc` leaves the field.

## Other screens to design next

1. **Table setup:** stakes, ante, straddle, seat count, starting stacks, hero seat, button. A first version exists (players, blinds, ante, one starting stack for all, hero's seat, button seat, names); straddle and per-seat stacks come later.
2. **Session summary:** profit chart over time, bb/100, hands played, profit per hour, buy-ins and cash-out, mismatch warning.
3. **Study review** (built, M10b): opened with Review in the top bar or the `review` palette command; read-only, `Esc` returns to the live table untouched. Left: the saved hands, newest first, each with its hand number and session, hero's cards, the result ("+$3", "Unfinished") and "N decisions · K differed" (amber when any differed; "open to recompute" when the hand has decisions without logged advice). Right, for the open hand: the table as hero faced the selected decision (the normal table view), Previous / Next with "Decision 2 of 3", and one card per decision: street, pot and amount to call, the advice in green beside what you did, the verdict ("Differed: the advice was raise to $5; you called $2."), mix and equity, the reason, and a label in amber for placeholder or approximate data, "Recomputed now, not what was shown" or "Outdated: an earlier step was edited after this advice". Differences are amber, and the verdict text says so, so colour is never the only signal. The selected decision's card says "shown on the table". Screenshots: `docs/screenshots/review_list.png`, `review_hand.png`.
4. **Edit step dialog** (built): the kind of step and its fields (seat, amount, cards, ...), then a preview before anything is applied: the step now and after the change, the pot before and after, the advice now and after (computed in the background), the stats (none are recorded until the opponent model exists, and the dialog says so), the steps the engine will fix automatically, and the first later step that becomes illegal, outlined in red. A change that is illegal where it is put is refused with the reason. Your cards are edited here too. `Enter` applies, `Esc` cancels, `Tab` moves between fields. Screenshots: `docs/screenshots/edit_dialog.png`, `edit_dialog_conflict.png`, `table_tool.png`.
5. **Settings:** advice detail level, show mix frequencies, quiet mode (action only), keyboard shortcuts.

## Visual direction

- Dark neutral interface with one green accent for the recommended action and hero. Blue marks the opponent being inspected and the selected timeline step.
- Inter for all text. Body 13 px, secondary text 12 px, advice headline 30 px.
- Text meets contrast on its background, and information is never carried by colour alone (disabled suits are also dashed, the selected step is also outlined).
- Real buttons and labelled inputs throughout so the keyboard and screen readers work.
