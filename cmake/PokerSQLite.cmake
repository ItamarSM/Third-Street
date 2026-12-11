# Provides the target poker::sqlite3.
#
# Uses the system SQLite when CMake finds one (macOS ships it; on Linux install the
# libsqlite3 development package). Otherwise, or when POKER_USE_BUNDLED_SQLITE is ON, it
# downloads the official SQLite amalgamation at a fixed version and checks it against the
# SHA3-256 published on https://www.sqlite.org/download.html.

option(POKER_USE_BUNDLED_SQLITE "Always build SQLite from the pinned official source" OFF)

set(POKER_SQLITE_VERSION "3.55.0")
set(POKER_SQLITE_URL "https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip")
set(POKER_SQLITE_SHA3_256 "d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214")

if(NOT POKER_USE_BUNDLED_SQLITE)
    find_package(SQLite3 QUIET)
endif()

if(SQLite3_FOUND AND NOT POKER_USE_BUNDLED_SQLITE)
    message(STATUS "Using system SQLite ${SQLite3_VERSION}")
    add_library(poker_sqlite3 INTERFACE)
    # CMake 4.1+ names the imported target SQLite3::SQLite3; older versions SQLite::SQLite3.
    if(TARGET SQLite3::SQLite3)
        target_link_libraries(poker_sqlite3 INTERFACE SQLite3::SQLite3)
    else()
        target_link_libraries(poker_sqlite3 INTERFACE SQLite::SQLite3)
    endif()
    add_library(poker::sqlite3 ALIAS poker_sqlite3)
else()
    message(STATUS "Building SQLite ${POKER_SQLITE_VERSION} from the official amalgamation")
    enable_language(C)
    include(FetchContent)
    FetchContent_Declare(sqlite_amalgamation
        URL      "${POKER_SQLITE_URL}"
        URL_HASH SHA3_256=${POKER_SQLITE_SHA3_256}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(sqlite_amalgamation)

    add_library(poker_sqlite3 STATIC ${sqlite_amalgamation_SOURCE_DIR}/sqlite3.c)
    target_include_directories(poker_sqlite3 SYSTEM PUBLIC ${sqlite_amalgamation_SOURCE_DIR})
    target_compile_definitions(poker_sqlite3 PRIVATE
        SQLITE_DQS=0
        SQLITE_OMIT_LOAD_EXTENSION
        SQLITE_DEFAULT_FOREIGN_KEYS=1)
    set_target_properties(poker_sqlite3 PROPERTIES POSITION_INDEPENDENT_CODE ON)
    find_package(Threads REQUIRED)
    target_link_libraries(poker_sqlite3 PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
    add_library(poker::sqlite3 ALIAS poker_sqlite3)
endif()
