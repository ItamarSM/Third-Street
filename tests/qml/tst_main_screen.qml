import QtQuick
import QtTest
import PokerAdvisor

// Smoke tests of the real main screen: everything is entered with key presses, as a user
// would, and checked through the text the screen shows.
Item {
    id: top
    width: 1360
    height: 1000

    Component {
        id: screenComponent
        MainScreen {
            width: 1360
            height: 1000
            databasePath: ":memory:"
        }
    }

    TestCase {
        name: "MainScreen"
        when: windowShown

        property var screen: null

        function init() {
            screen = createTemporaryObject(screenComponent, top)
            verify(screen.controller.ready, screen.controller.startupError)
            compare(screen.controller.dataErrors.length, 0, screen.controller.dataErrors.join("; "))
        }

        function type(keys) {
            for (const ch of keys) {
                if (ch === " ") continue
                if (ch === "\n") keyClick(Qt.Key_Return)
                else keyClick(ch)
            }
        }
        // Types into a text field, spaces included.
        function typeText(t) { for (const ch of t) keyClick(ch === " " ? Qt.Key_Space : ch) }
        function text(name) { return findChild(screen, name).text }
        // Clicks a button once it is shown, enabled and laid out (a click computed from a layout
        // that has not settled yet can miss).
        function click(name) {
            const item = findChild(screen, name)
            tryVerify(() => item.visible && item.enabled)
            if (isPolishScheduled(item)) waitForItemPolished(item)
            wait(20)
            mouseClick(item)
        }
        function state() { return screen.controller.screen }
        function timeline() { return state().timeline.map(t => t.text) }

        function startTable() {
            const setup = findChild(screen, "setupDialog")
            verify(setup.visible)
            keyClick(Qt.Key_Return)  // every setup field has a default
            tryVerify(() => !setup.visible)
            compare(findChild(screen, "tableChip").text, "$1 / $2 · 6 players · Hand 1")
        }

        function test_full_hand_with_the_keyboard_only() {
            startTable()
            compare(text("actionPrompt"), "Enter your cards: rank, then suit. Esc skips.")
            type("ah kd")
            compare(state().seats[0].cards.map(c => c.text), ["A♥", "K♦"])

            type("r6\n f c")  // Seat 4 raises to 6, Seat 5 folds, Seat 6 calls
            compare(text("actionHeader"), "Action for: You (BTN)")
            compare(findChild(screen, "callButton").text, "Call $6  C")
            tryVerify(() => state().advice.state === "ready", 15000, "advice did not arrive")
            verify(text("adviceHeadline").length > 0)
            verify(findChild(screen, "placeholderNote").visible)

            type("r")  // raise entry: Left/Right cycle the chips, digits type the amount
            verify(state().action.raising)
            keyClick(Qt.Key_Right)
            verify(state().action.chips.some(c => c.selected))
            type("24\n")
            compare(timeline()[timeline().length - 1], "You raise to $24")

            type("f f c f")  // blinds fold, Seat 4 calls, Seat 6 folds
            compare(text("actionPrompt"), "Enter the flop: three cards, rank then suit.")
            type("q s 9 d")
            compare(state().board.length, 2)  // the two entered so far show as pending
            type("4 c")
            compare(state().board.map(c => c.text), ["Q♠", "9♦", "4♣"])
            compare(findChild(screen, "streetChip").text, "Flop")

            keyClick(Qt.Key_Z, Qt.ControlModifier)  // undo removes the flop
            compare(state().board.length, 0)
            compare(findChild(screen, "streetChip").text, "Preflop")
            type("qs9d4c  c")  // re-enter it; Seat 4 checks
            compare(text("actionHeader"), "Action for: You (BTN)")
        }

        function test_used_cards_are_refused_and_esc_skips() {
            startTable()
            type("a h a h")
            compare(text("inputMessage"), "A♥ is already in use.")
            verify(!findChild(screen, "suitHearts").enabled)
            verify(findChild(screen, "suitSpades").enabled)
            keyClick(Qt.Key_Escape)  // clears the pending cards
            keyClick(Qt.Key_Escape)  // skips hero's cards
            compare(text("actionHeader"), "Action for: Seat 4 (UTG)")
            type("f f f")
            compare(text("adviceMessage"), "Enter your cards (press H) to get advice.")
        }

        function test_clicks_keep_the_keyboard_working() {
            startTable()
            type("ah kd")
            click("foldButton")  // Seat 4 folds by mouse
            compare(timeline()[timeline().length - 1], "Seat 4 folds")
            type("c")  // the keyboard still works after the click
            compare(timeline()[timeline().length - 1], "Seat 5 calls $2")
        }

        function test_edit_a_step_with_the_keyboard() {
            startTable()
            type("ah kd r6\n f c")
            keyClick(Qt.Key_Left); keyClick(Qt.Key_Left); keyClick(Qt.Key_Left)
            compare(state().selectedStep, 3)
            type("e")
            const dialog = findChild(screen, "editDialog")
            tryVerify(() => dialog.visible)
            compare(findChild(screen, "editTitle").text, "Edit step 4")
            tryVerify(() => findChild(screen, "field_seat").activeFocus)
            keyClick(Qt.Key_Tab)  // to the amount; its text is selected, so typing replaces it
            tryVerify(() => findChild(screen, "field_amount").activeFocus)
            type("20")
            compare(findChild(findChild(screen, "editDialog"), "previewNew").value, "Seat 4 raises to $20")
            compare(findChild(findChild(screen, "editDialog"), "previewPot").value, "Pot $15 → $43")
            compare(timeline()[3], "Seat 4 raises to $6")  // nothing applied yet
            keyClick(Qt.Key_Return)
            tryVerify(() => !dialog.visible)
            compare(timeline()[3], "Seat 4 raises to $20")
            compare(findChild(screen, "callButton").text, "Call $20  C")
            type("c")  // the keyboard is back on the screen: hero calls
            compare(timeline()[timeline().length - 1], "You call $20")
        }

        function test_delete_shows_the_illegal_later_step() {
            startTable()
            type("ah kd r6\n f c")
            keyClick(Qt.Key_Left); keyClick(Qt.Key_Left); keyClick(Qt.Key_Left)
            keyClick(Qt.Key_Delete)
            tryVerify(() => findChild(screen, "editDialog").visible)
            compare(findChild(screen, "editTitle").text, "Delete step 4")
            verify(findChild(findChild(screen, "editDialog"), "previewConflict").visible)
            tryVerify(() => findChild(screen, "applyButton").activeFocus)
            keyClick(Qt.Key_Return)
            tryVerify(() => !findChild(screen, "editDialog").visible)
            verify(state().timeline[3].conflict)  // highlighted for fixing
            compare(state().selectedStep, 3)
            compare(state().timeline.length, 5)
            keyClick(Qt.Key_Z, Qt.ControlModifier)  // undo removes the newest step
            compare(state().timeline.length, 4)
        }

        function test_table_tools_and_command_palette() {
            startTable()
            type("ah kd")
            click("tool_rebuy")
            tryVerify(() => findChild(screen, "editDialog").visible)
            compare(findChild(screen, "editTitle").text, "Rebuy")
            compare(findChild(findChild(screen, "editDialog"), "previewNew").value, "Seat 4 rebuys $200")  // the seat to act, 100 big blinds
            tryVerify(() => findChild(screen, "field_seat").activeFocus)
            keyClick(Qt.Key_Return)
            tryVerify(() => !findChild(screen, "editDialog").visible)
            compare(timeline()[timeline().length - 1], "Seat 4 rebuys $200")

            keyClick(Qt.Key_K, Qt.ControlModifier)
            const palette = findChild(screen, "commandPalette")
            tryVerify(() => palette.visible)
            tryVerify(() => findChild(screen, "paletteInput").activeFocus)
            typeText("stand 5")
            compare(findChild(palette, "previewNew").value, "Seat 5 stands up")
            keyClick(Qt.Key_Return)
            tryVerify(() => !palette.visible)
            compare(timeline()[timeline().length - 1], "Seat 5 stands up")

            keyClick(Qt.Key_K, Qt.ControlModifier)
            tryVerify(() => palette.visible)
            keyClick(Qt.Key_Escape)
            tryVerify(() => !palette.visible)
            type("f")  // keys reach the screen again: seat 4 folds
            compare(timeline()[timeline().length - 1], "Seat 4 folds")
        }

        function test_stats_panel_and_rename() {
            startTable()
            keyClick(Qt.Key_Escape)  // skip hero's cards
            type("r6\n f f f f f")    // seat 4 raises, everyone folds: a finished hand
            screen.controller.selectSeat(3)
            compare(text("notesTitle"), "Seat 4 · UTG · notes and stats")
            compare(text("handsSeen"), "1 hand seen")
            verify(findChild(screen, "statsUsed").visible)
            click("renamePlayer")  // opens the palette with "rename Seat 4 to "
            const palette = findChild(screen, "commandPalette")
            tryVerify(() => palette.visible)
            compare(findChild(screen, "paletteInput").text, "rename Seat 4 to ")
            tryVerify(() => findChild(screen, "paletteInput").activeFocus)
            keyClick(Qt.Key_End)
            typeText("Kim")
            compare(findChild(palette, "previewNew").value, "Renames Seat 4 to Kim in this session (1 finished hand).")
            keyClick(Qt.Key_Return)
            tryVerify(() => !palette.visible)
            compare(state().seats[3].name, "Kim")
            compare(text("handsSeen"), "1 hand seen")  // the same player, renamed
        }

        function test_manual_note_with_n_and_end_session() {
            startTable()
            keyClick(Qt.Key_Escape)  // skip hero's cards; seat 4 is to act and selected
            type("n")                // N: the note field for the selected player
            tryVerify(() => findChild(screen, "noteInput").activeFocus)
            typeText("Calls too much")
            keyClick(Qt.Key_Return)
            tryVerify(() => state().stats.notes.length === 1)
            compare(state().stats.notes[0].title, "Note · hand 1")
            compare(state().stats.notes[0].text, "Calls too much")
            type("f")  // the keyboard is back on the hand: seat 4 folds
            compare(timeline()[timeline().length - 1], "Seat 4 folds")
            type("f f f f")  // folds to the big blind
            verify(state().expect === "complete")

            click("endSession")  // opens the palette with "end <tracked stack>"
            const palette = findChild(screen, "commandPalette")
            tryVerify(() => palette.visible)
            compare(findChild(screen, "paletteInput").text, "end 200")
            verify(!findChild(palette, "previewConflict").visible)
            tryVerify(() => findChild(screen, "paletteInput").activeFocus)
            keyClick(Qt.Key_Backspace)
            typeText("5")  // 205: a mismatch, shown before ending
            verify(findChild(palette, "previewConflict").visible)
            keyClick(Qt.Key_Return)
            tryVerify(() => findChild(screen, "setupDialog").visible)  // ended: a new table can start
        }

        function test_review_screen_with_the_keyboard() {
            startTable()
            type("ah kd f f f")
            tryVerify(() => state().advice.state === "ready", 15000, "advice did not arrive")
            type("c f f")  // hero limps; the blinds fold: hand 1 is over
            type("\n")    // hand 2 starts
            const review = findChild(screen, "reviewScreen")
            verify(!review.visible)
            click("openReview")
            tryVerify(() => review.visible)
            compare(text("reviewListTitle"), "Saved hands · 2")
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Return)  // hand 1
            tryVerify(() => state().review.handOpen)
            compare(text("reviewStepText"), "Decision 1 of 1")
            verify(findChild(screen, "reviewDecision0").visible)
            verify(findChild(screen, "reviewVerdict0").text.length > 0)
            compare(state().review.seats.length, 6)
            keyClick(Qt.Key_Escape)
            tryVerify(() => !review.visible)
            compare(findChild(screen, "tableChip").text, "$1 / $2 · 6 players · Hand 2")
        }

        function test_empty_states_show_no_numbers() {
            startTable()
            compare(findChild(screen, "sessionProfit").text, "$0 · 0 bb")  // no finished hand yet
            compare(findChild(screen, "sessionProfitSub").text, "Session profit · 0m · 0 hands")
            verify(findChild(screen, "notesEmpty").visible)
            verify(findChild(screen, "studyMode") === null)  // one mode: no Study / Live switch
            verify(findChild(screen, "liveMode") === null)
        }
    }
}
