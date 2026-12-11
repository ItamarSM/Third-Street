# Qt 6 desktop app. Skipped (not an error) when Qt 6 is not installed, so the
# core library and tests still build.
find_package(Qt6 6.5 QUIET COMPONENTS Quick)

if(NOT Qt6_FOUND)
    message(WARNING
        "Qt 6 (>= 6.5, Quick module) not found: skipping the 'app' target. "
        "The core library and tests still build. To build the app, install Qt 6 "
        "and pass -DCMAKE_PREFIX_PATH=<path-to-Qt>/lib/cmake, or set "
        "-DPOKER_BUILD_APP=OFF to silence this message.")
    return()
endif()

qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(poker_app
    main.cpp
)

qt_add_qml_module(poker_app
    URI PokerAdvisor
    VERSION 1.0
    QML_FILES Main.qml
)

target_link_libraries(poker_app PRIVATE poker::core Qt6::Quick)

set_target_properties(poker_app PROPERTIES
    OUTPUT_NAME "PokerAdvisor"
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)
