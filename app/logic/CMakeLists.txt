# Qt-free part of the desktop app: the hand entry flow, keyboard input, background advice and
# the text the screen shows. Built even without Qt, so the Catch2 tests cover it everywhere.
find_package(Threads REQUIRED)

add_library(poker_app_logic STATIC
    advice_runner.cpp
    app_model.cpp
    event_text.cpp
    format.cpp
    hand_session.cpp
    input.cpp
    player_book.cpp
    benchmark.cpp
    review.cpp
    review_settings.cpp
)
add_library(poker::app_logic ALIAS poker_app_logic)
target_include_directories(poker_app_logic PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(poker_app_logic PUBLIC poker::core Threads::Threads)
if(MSVC)
    target_compile_options(poker_app_logic PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(poker_app_logic PRIVATE -Wall -Wextra -Wpedantic)
endif()
