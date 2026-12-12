# QML smoke tests with Qt Quick Test: load the real main screen, type keys, check the text shown.
find_package(Qt6 6.5 QUIET COMPONENTS Quick QuickControls2 QuickTest)
if(NOT Qt6QuickTest_FOUND)
    message(WARNING "Qt Quick Test not found: skipping the QML smoke tests.")
    return()
endif()

qt_add_executable(poker_ui_tests main.cpp)
target_link_libraries(poker_ui_tests PRIVATE Qt6::QuickTest poker_app_uiplugin poker_app_ui)
target_compile_definitions(poker_ui_tests PRIVATE QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(poker_ui_tests PROPERTIES MACOSX_BUNDLE FALSE WIN32_EXECUTABLE FALSE)

add_test(NAME qml_main_screen COMMAND poker_ui_tests)
set_tests_properties(qml_main_screen PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    TIMEOUT 120)
