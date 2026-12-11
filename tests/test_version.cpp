#include <catch2/catch_test_macros.hpp>

#include "core/version.h"

TEST_CASE("core library links and reports its version", "[skeleton]") {
    REQUIRE(poker::version() == "0.1.0");
}
