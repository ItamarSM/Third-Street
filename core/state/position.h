#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace poker {

enum class Position : std::uint8_t { BTN, SB, BB, UTG, UTG1, UTG2, LJ, HJ, CO };

// "BTN", "SB", "BB", "UTG", "UTG+1", "UTG+2", "LJ", "HJ", "CO".
std::string_view toString(Position position) noexcept;
// The reverse of toString (exact, case-sensitive). nullopt for anything else.
std::optional<Position> parsePosition(std::string_view text) noexcept;

// Labels for the players dealt in, clockwise starting at the button, for 2 to 9 players.
// Heads-up the button is also the small blind and is labelled BTN. The first seat after the
// big blind is always UTG; the seats before the button fill in as CO, HJ, LJ, then UTG+1,
// UTG+2:
//   2: BTN BB                  6: BTN SB BB UTG HJ CO
//   3: BTN SB BB               7: BTN SB BB UTG LJ HJ CO
//   4: BTN SB BB UTG           8: BTN SB BB UTG UTG+1 LJ HJ CO
//   5: BTN SB BB UTG CO        9: BTN SB BB UTG UTG+1 UTG+2 LJ HJ CO
std::vector<Position> positionLabels(int players);

}  // namespace poker
