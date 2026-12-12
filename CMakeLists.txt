cmake_minimum_required(VERSION 3.21)

project(PokerAdvisor
    VERSION 0.1.0
    DESCRIPTION "Texas Hold'em advisor"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(POKER_BUILD_TESTS "Build the Catch2 test suite" ON)
option(POKER_BUILD_APP "Build the Qt 6 desktop app (skipped if Qt 6 is not found)" ON)
option(POKER_BUILD_TOOLS "Build the offline tools in tools/" ON)

add_subdirectory(core)
# The app's Qt-free logic; always built so its tests run even without Qt.
add_subdirectory(app/logic)
# The preflop solver library (M11); its tool is in tools/, its tests in tests/.
find_package(Threads REQUIRED)
add_subdirectory(tools/preflop)

if(POKER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(POKER_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

if(POKER_BUILD_APP)
    add_subdirectory(app)
    # QML smoke tests need the app's QML module, so they come after it.
    if(POKER_BUILD_TESTS AND TARGET poker_app_ui)
        add_subdirectory(tests/qml)
    endif()
endif()
