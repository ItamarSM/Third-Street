# Poker advisor: desktop UI

Design mockup (sample data): `docs/ui-mockup/Main.dc.html` (also https://claude.ai/artifact/D2YKsfiPQFPstYoJDRqevD). The file is design-tool HTML: use it as a reference for layout, colours and copy, not as code to run.

Desktop comes first (Windows, macOS, Linux, built with Qt 6 and QML). Phones reuse the same screens with a touch layout later. Every number in the mockup is sample data.

## Main table screen

One screen holds the whole hand. Two columns under a top bar.

**Top bar**

- App name, a table chip (stakes, number of players, hand number) and a street chip.
- Session profit (money and big blinds) with session time.
- Study / Live mode switch. Study is the default. Switching to Live shows a rules warning first.

**Left column**

1. **Table.** Oval table with one card per seat: name, stack, position tag, last action. Position tags by number of players dealt in, clockwise from the button: 2: BTN, BB (heads-up the button is also the small blind); 3: BTN, SB, BB; 4: + UTG; 5: + UTG, CO; 6: + UTG, HJ, CO; 7: + UTG, LJ, HJ, CO; 8: + UTG, UTG+1, LJ, HJ, CO; 9: + UTG, UTG+1, UTG+2, LJ, HJ, CO. The first seat after the big blind is always UTG. Hero's seat is outlined in green and shows hero's two cards. The seat to act is marked. The dealer button sits next to the button seat. The pot and five board slots are in the centre; used slots fill as cards are entered. Folded seats are greyed.
2. **Table tools.** Set dealer, Set blinds, Seat player, Stand up, Rebuy. All work at any moment, including mid-hand.
3. **Hand timeline.** Every event of the current hand as a chip. Select any chip and press Edit selected step to change, insert or delete it. Undo last removes the newest event. After any edit the advice, the pot and the opponent stats recompute, and the first illegal later event (if any) is highlighted for the user to fix. Events the engine fixed automatically (a call that became a check, a bet that became a raise, a bet larger than the stack that became all-in) are marked on their chips so the user can see what changed.
4. **Notes and stats for the selected player.** Core stats with the number of hands seen (VPIP, PFR, 3-bet), automatic notes, and a field for manual notes. Each automatic note says what the app saw (for example "raised big on the river, all-in, showed no value hand: counted as a bluff") and has a Delete button that also removes its small stat nudge.

**Right column**

1. **Advice card.** Action and size in large type ("Raise to $24"), the solver mix, equity against the opponents' ranges, equity needed to call, confidence, and a short reason. A line names the opponent tendency that changed the advice.
2. **Action entry.** Header says whose turn it is. Only legal actions are offered: Fold, Call (with amount) or Check, Raise. Raise sizes come from one-tap chips (Min, 3x, 4x, All-in) or a typed amount. Min raise is shown.
3. **Card picker.** Thirteen rank buttons, then four suit buttons. After a rank is chosen, suits with no copies left are disabled (ace of hearts in the mockup, since hero holds it). The cards already in use are listed above the picker.

## Interaction rules

- **Card entry is rank then suit,** by mouse or keyboard (`a` then `h`). When the app expects a card (hero's cards, flop, turn, river, showdown), the letter keys are card input. At other times they are action shortcuts.
- **Action shortcuts:** `F` fold, `C` call or check, `R` raise, `Enter` confirm, `Ctrl+Z` undo, `N` add a note to the selected seat.
- **Seat selection:** click a seat to select it. The notes panel follows the selected seat. The seat to act is selected automatically after each action.
- **Table events** (set dealer, blinds, sit down, stand up, rebuy) are available from the table tools and from a command palette (`Ctrl+K`).
- **Standing up mid-hand** asks nothing: the seat's cards fold and its committed chips stay in the pot.
- **Advice refreshes after every event,** and the previous advice stays visible with a "stale" mark while the new one computes.

## Other screens to design next

1. **Table setup:** stakes, ante, straddle, seat count, starting stacks, hero seat, button.
2. **Session summary:** profit chart over time, bb/100, hands played, profit per hour, buy-ins and cash-out, mismatch warning.
3. **Study review:** hands list; for each, the advice given against what the user did, and where they differed.
4. **Edit step dialog:** shows the old and new event and the effect on the pot, the advice and the stats before applying.
5. **Live mode warning:** one short screen that names the rules risk and asks for confirmation.
6. **Settings:** advice detail level, show mix frequencies, quiet mode (action only), keyboard shortcuts.

## Visual direction

- Dark neutral interface with one green accent for the recommended action and hero. Blue marks the opponent being inspected and the selected timeline step.
- Inter for all text. Body 13 px, secondary text 12 px, advice headline 30 px.
- Text meets contrast on its background, and information is never carried by colour alone (disabled suits are also dashed, the selected step is also outlined).
- Real buttons and labelled inputs throughout so the keyboard and screen readers work.
