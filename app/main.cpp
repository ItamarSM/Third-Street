#include <QFontDatabase>
#include <QImage>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>
#include <QtQml/qqmlextensionplugin.h>

#include "hand_controller.h"

Q_IMPORT_QML_PLUGIN(PokerAdvisorPlugin)

namespace {

// Loads the bundled Inter font; on failure the system font stays in use.
void loadFont(QGuiApplication& app) {
    const int id = QFontDatabase::addApplicationFont(":/fonts/Inter-Variable.ttf");
    const QStringList families = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList{};
    if (families.isEmpty()) {
        qWarning("Could not load the Inter font; using the system font.");
        return;
    }
    QFont font(families.first());
    font.setPixelSize(13);
    app.setFont(font);
}

QString argument(const QStringList& args, const QString& name) {
    const qsizetype i = args.indexOf(name);
    return i >= 0 && i + 1 < args.size() ? args[i + 1] : QString();
}

// --demo enters the hand from the design mockup (sample names and stacks) by keyboard, so the
// screen can be compared with docs/ui-mockup/Main.dc.html. Use it with --database :memory:.
// --demo-open edit|tool then opens the edit dialog or a table tool (see main()).
void runDemo(HandController* controller, bool history) {
    controller->startTable({{"players", 6}, {"smallBlind", 1}, {"bigBlind", 2}, {"stack", 250}, {"heroSeat", 1},
                            {"button", 1}, {"names", QStringList{"You", "Lee", "Ori", "Mika", "Dana", "Sam"}}});
    const auto keys = [&](const QString& text) {
        for (const QChar c : text) {
            if (c == ' ') continue;
            if (c == '\n') controller->handleKey(Qt::Key_Return, {}, 0);
            else if (c == '~') controller->handleKey(Qt::Key_Escape, {}, 0);
            else controller->handleKey(0, QString(c), 0);
        }
    };
    if (history) {
        // Six finished hands first (sample play), so the stats panel has data; the button goes
        // round once and hero is on the button again. "~" skips hero's cards.
        const QString heroSteals = "~ f f f r6\n f f \n";                          // hand 1: hero raises on the button, wins the blinds
        const QString bluff = "~ f f f c c c 2c7d9h c c c js c c c 4d r10\n f c ahas 3h5s \n";  // hand 2: Ori bluffs the river, Lee calls with aces
        const QString reRaise = "~ r6\n r18\n f f f f f \n";                      // hand 3: Sam opens, hero re-raises
        const QString cbet = "~ f f f r6\n f c 2c7d9h c r8\n f \n";               // hand 4: Mika c-bets, Sam folds
        const QString showdown = "~ f f f c c c 2c7d9h c c c js c c c 4d c c c ahas khks qhqs \n";  // hand 5: checked down
        const QString raiseAndTakeIt = "~ r6\n f f f f f \n";                      // hand 6: Ori opens, everyone folds
        keys(heroSteals + bluff + reRaise + cbet + showdown + raiseAndTakeIt);
    }
    keys("ahkd r6\n f c");  // hero A♥ K♦; Mika raises to 6, Dana folds, Sam calls
    controller->selectSeat(3);  // inspect Mika, as in the mockup
}

}  // namespace

int main(int argc, char* argv[]) {
    // Screenshots render offscreen with the software renderer, so they need no display.
    const bool screenshot = [&] {
        for (int i = 1; i < argc; ++i) {
            if (QString(argv[i]) == "--screenshot") return true;
        }
        return false;
    }();
    if (screenshot) QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);

    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("Poker Advisor");
    loadFont(app);

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    engine.loadFromModule("PokerAdvisor", "Main");
    if (engine.rootObjects().isEmpty()) return 1;

    const QStringList args = app.arguments();
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    auto* controller = window ? window->findChild<HandController*>() : nullptr;
    if (args.contains("--demo") && controller) {
        const QString openWhat = argument(args, "--demo-open");
        runDemo(controller, openWhat == "stats" || openWhat == "notes");
        if (openWhat == "notes") controller->selectSeat(2);  // Ori, who bluffed in hand 2
        // --demo-open edit: the edit dialog on Mika's raise, changed to 20.
        // --demo-open conflict: deleting Mika's raise, which makes a later step illegal.
        // --demo-open tool: the Rebuy table tool for Sam.
        // --demo-open stats: six sample hands first, so the stats panel (Mika) has data.
        // --demo-open notes: the same hands, with Ori (an automatic note) selected.
        // --crop-top N saves only the top N pixels (the top bar).
        const QString open = argument(args, "--demo-open");
        if (open == "edit") {
            controller->editStep(3);
            controller->setDraftField("amount", "20");
        } else if (open == "conflict") {
            controller->deleteStep(3);  // without Mika's raise, Dana's fold is out of turn
        } else if (open == "tool") {
            controller->selectSeat(5);
            controller->openTool("rebuy");
            controller->setDraftField("amount", "100");
        }
    }

    const QString shotPath = argument(args, "--screenshot");
    if (!shotPath.isEmpty() && window && controller) {
        // Waits for the advice (at most 15 s), then saves the window and quits.
        auto* timer = new QTimer(&app);
        auto* waited = new int(0);
        QObject::connect(timer, &QTimer::timeout, &app, [=] {
            const QVariantMap screen = controller->screen();
            const bool computing = screen.value("advice").toMap().value("state").toString() == "computing" ||
                                   screen.value("editor").toMap().value("adviceComputing").toBool();
            if ((computing && *waited < 150) || *waited < 5) {
                ++*waited;
                return;
            }
            timer->stop();
            QImage image = window->grabWindow();
            const int crop = argument(args, "--crop-top").toInt();
            if (crop > 0) image = image.copy(0, 0, image.width(), std::min(crop, image.height()));
            const bool saved = image.save(shotPath);
            delete waited;
            QCoreApplication::exit(saved ? 0 : 2);
        });
        timer->start(100);
    }
    return app.exec();
}
