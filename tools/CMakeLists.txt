# Offline tools. They are built with the project but never run by the build or the tests.
find_package(Threads REQUIRED)

add_executable(hand_order hand_order.cpp)
target_link_libraries(hand_order PRIVATE poker::core Threads::Threads)

# Heads-up preflop solver pilot (M11); the library is in tools/preflop.
add_executable(hu_preflop preflop/hu_preflop.cpp)
target_link_libraries(hu_preflop PRIVATE poker_preflop)

# Accuracy benchmark (docs/accuracy_plan.md, part 6).
add_executable(accuracy_bench accuracy_bench.cpp)
target_link_libraries(accuracy_bench PRIVATE poker::app_logic)

# Checks preflop chart files you supply (docs/charts.md).
add_executable(chart_check chart_check.cpp)
target_link_libraries(chart_check PRIVATE poker::core)
