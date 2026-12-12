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
        function text(name) { return findChild(screen, name).text }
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
            mouseClick(findChild(screen, "foldButton"))  // Seat 4 folds by mouse
            compare(timeline()[timeline().length - 1], "Seat 4 folds")
            type("c")  // the keyboard still works after the click
            compare(timeline()[timeline().length - 1], "Seat 5 calls $2")
        }

        function test_empty_states_show_no_numbers() {
            startTable()
            compare(findChild(screen, "sessionProfit").text, "No profit data yet")
            verify(findChild(screen, "notesEmpty").visible)
            verify(!state().live)  // Study is the starting mode
            mouseClick(findChild(screen, "liveMode"))
            verify(state().live)
            type("ah kd")  // Live works the same way
            compare(state().seats[0].cards.length, 2)
            mouseClick(findChild(screen, "studyMode"))
            verify(!state().live)
        }
    }
}
