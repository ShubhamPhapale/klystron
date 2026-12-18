#pragma once
#include "board.h"
#include <string>

namespace ce::syzygy {

// Results, from the side to move's view.
constexpr int LOSS = 0, DRAW = 2, WIN = 4, FAILED = -1;

// "" or "<empty>" unloads the tables. Returns the most pieces they cover.
int init(const std::string& path);
int largest();

// Only after a capture or pawn move: the tables ignore the 50-move counter.
int probe_wdl(const Position& pos);

// The move that keeps the result and makes progress, or a null move.
Move probe_root(Position& pos, int& wdl);

} // namespace ce::syzygy
