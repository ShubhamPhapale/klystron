#pragma once
// Static exchange evaluation. Ignores pins.
#include "board.h"
#include "move.h"

namespace ce {

[[nodiscard]] int see(const Position& pos, Move m);

} // namespace ce
