#pragma once

namespace poker {

// Measured opponent tendencies. Empty until M8 (opponent model) fills it; advise() already
// takes it so its signature does not change then.
struct OpponentStats {
    friend bool operator==(const OpponentStats&, const OpponentStats&) = default;
};

}  // namespace poker
