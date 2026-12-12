# Qt 6 desktop app. Skipped (not an error) when Qt 6 is not installed, so the
# core library, the app's Qt-free logic (app/logic) and the tests still build.
find_package(Qt6 6.5 QUIET COMPONENTS Quick QuickControls2)

if(NOT Qt6_FOUND)
    message(WARNING
        "Qt 6 (>= 6.5, Quick and QuickControls2 modules) not found: skipping the 'app' target. "
        "The core library and tests still build. To build the app, install Qt 6 "
        "and pass -DCMAKE_PREFIX_PATH=<path-to-Qt>/lib/cmake, or set "
        "-DPOKER_BUILD_APP=OFF to silence this message.")
    return()
endif()

qt_standard_project_setup(REQUIRES 6.5)

# The screens and the QML bridge, as a static QML module shared by the app and the QML tests.
qt_add_library(poker_app_ui STATIC)
set(POKER_QML_COMPONENTS
    ActionEntry AdviceCard CardFace CardPicker CommandPalette EditDialog EditPreview MainScreen NotesPanel Panel PokerButton
    ResumeDialog ReviewScreen SeatCard SetupDialog TableTools TableView Theme Timeline TopBar UiText)
set(POKER_QML_FILES Main.qml)
foreach(component IN LISTS POKER_QML_COMPONENTS)
    # Served from the module's root, so every component sees the others without imports.
    set_source_files_properties(qml/${component}.qml PROPERTIES QT_RESOURCE_ALIAS ${component}.qml)
    list(APPEND POKER_QML_FILES qml/${component}.qml)
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(poker_app_ui
    URI PokerAdvisor
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/qml/PokerAdvisor
    QML_FILES ${POKER_QML_FILES}
    SOURCES
        hand_controller.cpp
        hand_controller.h
)
target_include_directories(poker_app_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(poker_app_ui PUBLIC Qt6::Quick Qt6::QuickControls2 poker::app_logic)

# Data files and the Inter font are compiled into the app, so it runs from anywhere.
qt_add_resources(poker_app_ui "poker_data"
    PREFIX /data
    BASE ${PROJECT_SOURCE_DIR}/data
    FILES
        ${PROJECT_SOURCE_DIR}/data/strategy/preflop_placeholder.strategy
        ${PROJECT_SOURCE_DIR}/data/strategy/hu_preflop_approximate.strategy
        ${PROJECT_SOURCE_DIR}/data/ranges/preflop_order.txt
        ${PROJECT_SOURCE_DIR}/data/ranges/preflop_widths_placeholder.txt
        ${PROJECT_SOURCE_DIR}/data/ranges/postflop_actions_placeholder.txt
        ${PROJECT_SOURCE_DIR}/data/opponent/priors_placeholder.txt
        ${PROJECT_SOURCE_DIR}/data/review/review_settings.txt
)
qt_add_resources(poker_app_ui "poker_fonts"
    PREFIX /fonts
    BASE fonts
    FILES fonts/Inter-Variable.ttf fonts/OFL.txt
)

qt_add_executable(poker_app main.cpp)
target_link_libraries(poker_app PRIVATE poker_app_uiplugin poker_app_ui)

set_target_properties(poker_app PROPERTIES
    OUTPUT_NAME "PokerAdvisor"
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)
