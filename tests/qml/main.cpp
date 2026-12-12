// Qt Quick Test runner for the QML screens (tst_*.qml in this folder). Runs offscreen with the
// software renderer (see CMakeLists.txt), so it needs no display.
#include <QtQml/qqmlextensionplugin.h>
#include <QtQuickTest>

Q_IMPORT_QML_PLUGIN(PokerAdvisorPlugin)

QUICK_TEST_MAIN(poker_ui)
