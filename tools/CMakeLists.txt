# Offline tools. They are built with the project but never run by the build or the tests.
find_package(Threads REQUIRED)

add_executable(hand_order hand_order.cpp)
target_link_libraries(hand_order PRIVATE poker::core Threads::Threads)
