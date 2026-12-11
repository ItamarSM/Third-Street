#pragma once

#include <stdexcept>
#include <string>

namespace poker::storage {

// Thrown for any storage failure: SQLite errors, an unsupported schema version, a missing row,
// or a stored event that cannot be decoded.
class StorageError : public std::runtime_error {
public:
    explicit StorageError(const std::string& message) : std::runtime_error(message) {}
};

}  // namespace poker::storage
