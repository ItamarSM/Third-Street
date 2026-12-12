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
    ranges/test_ranges.cpp
    advice/test_advice.cpp
    advice/test_pending.cpp
    app/test_app_edit.cpp
    app/test_app_logic.cpp
    app/test_app_notes.cpp
    app/test_app_charts.cpp
    app/test_app_review.cpp
    app/test_benchmark.cpp
    app/test_app_stats.cpp
    equity/reference_equity.cpp
    equity/test_equity.cpp
    equity/test_range.cpp
    opponent/test_opponent.cpp
    test_cards.cpp
    test_hand_evaluator.cpp
    test_version.cpp
    state/test_golden_betting.cpp
    state/test_golden_table.cpp
    state/test_golden_sitout.cpp
    state/test_state_properties.cpp
    storage/test_storage.cpp
    strategy/test_strategy.cpp
    strategy/test_strategy_v2.cpp
    strategy/test_chart.cpp
    tools/test_hand_order_ties.cpp
    tools/test_hu_preflop.cpp
)
# poker::sqlite3 lets tests write raw SQL to set up broken or foreign database files.
target_link_libraries(poker_tests PRIVATE poker::app_logic poker_preflop poker::sqlite3 Catch2::Catch2WithMain)

# Tests read the shipped data files (strategy tables) from the source tree.
target_compile_definitions(poker_tests PRIVATE POKER_DATA_DIR="${PROJECT_SOURCE_DIR}/data")

catch_discover_tests(poker_tests)
