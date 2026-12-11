#pragma once

#include <string_view>

namespace poker {

// Version of the core library, taken from the top-level CMake project.
std::string_view version() noexcept;

}  // namespace poker
