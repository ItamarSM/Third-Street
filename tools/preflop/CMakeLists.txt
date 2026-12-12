# Heads-up preflop solver pilot (M11): a library used by the hu_preflop tool and by the tests.
add_library(poker_preflop STATIC
    class_equity.cpp
    cfr.cpp
    hu_tree.cpp
    push_fold.cpp
    table_writer.cpp
)
target_link_libraries(poker_preflop PUBLIC poker::core Threads::Threads)
target_include_directories(poker_preflop PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
    target_compile_options(poker_preflop PRIVATE -Wall -Wextra -Wpedantic)
endif()
