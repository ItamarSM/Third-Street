#pragma once

#include <cstdint>
#include <random>

namespace poker {

// The random number generator passed into everything random in the core. Seed it to make a
// result reproducible. std::mt19937_64's output is fixed by the C++ standard, and the helpers
// below avoid std::uniform_*_distribution (whose output differs between standard libraries),
// so the same seed gives the same result on every platform.
using Rng = std::mt19937_64;

// Uniform integer in [0, n). Precondition: n > 0. Unbiased (rejects the uneven top slice).
inline std::uint64_t uniformBelow(Rng& rng, std::uint64_t n) {
    const std::uint64_t threshold = (0 - n) % n;  // 2^64 mod n
    while (true) {
        const std::uint64_t r = rng();
        if (r >= threshold) {
            return r % n;
        }
    }
}

// Uniform double in [0, 1), from the top 53 bits.
inline double uniformReal(Rng& rng) {
    return static_cast<double>(rng() >> 11) * (1.0 / 9007199254740992.0);
}

}  // namespace poker
