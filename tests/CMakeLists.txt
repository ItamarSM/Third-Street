# Use an installed Catch2 v3 if there is one; otherwise fetch a pinned release.
find_package(Catch2 3 QUIET)
if(NOT Catch2_FOUND)
    message(STATUS "Catch2 3 not found on the system; fetching v3.7.1")
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.7.1
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
endif()

include(Catch)

add_executable(poker_tests
    reference_evaluator.cpp
    equity/reference_equity.cpp
    equity/test_equity.cpp
    equity/test_range.cpp
    test_cards.cpp
    test_hand_evaluator.cpp
    test_version.cpp
    state/test_golden_betting.cpp
    state/test_golden_table.cpp
    state/test_state_properties.cpp
    storage/test_storage.cpp
)
# poker::sqlite3 lets tests write raw SQL to set up broken or foreign database files.
target_link_libraries(poker_tests PRIVATE poker::core poker::sqlite3 Catch2::Catch2WithMain)

catch_discover_tests(poker_tests)
