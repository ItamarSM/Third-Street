# Core library: pure C++20, no Qt dependency. Storage uses SQLite.
include(${PROJECT_SOURCE_DIR}/cmake/PokerSQLite.cmake)

add_library(poker_core STATIC
    version.cpp
    advice/advice.cpp
    opponent/hand_stats.cpp
    opponent/notes.cpp
    opponent/opponent_stats.cpp
    opponent/priors.cpp
    cards/card.cpp
    equity/equity.cpp
    equity/hand_evaluator.cpp
    equity/range.cpp
    ranges/hand_groups.cpp
    ranges/range_data.cpp
    ranges/range_estimate.cpp
    state/edit.cpp
    state/events.cpp
    state/hand_state.cpp
    state/next_hand.cpp
    state/position.cpp
    state/replay.cpp
    state/rules.cpp
    state/table_state.cpp
    storage/database.cpp
    storage/event_codec.cpp
    storage/sqlite.cpp
    strategy/chart.cpp
    strategy/hand_class.cpp
    strategy/history.cpp
    strategy/push_fold_chart.cpp
    strategy/strategy_table.cpp
)
add_library(poker::core ALIAS poker_core)

target_include_directories(poker_core PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}>
)

target_compile_features(poker_core PUBLIC cxx_std_20)
target_link_libraries(poker_core PRIVATE poker::sqlite3)

if(MSVC)
    target_compile_options(poker_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(poker_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

target_compile_definitions(poker_core PRIVATE
    POKER_VERSION_STRING="${PROJECT_VERSION}"
)
