#pragma once
#include "board.h"
#include "move.h"

namespace ce {

struct MoveGen {
    // Pseudo-legal, but castling only when legal.
    static void generate(const Position& pos, MoveList& ml);

    // Captures and all promotions.
    static void generate_captures(const Position& pos, MoveList& ml);

    static void generate_legal(Position& pos, MoveList& ml);

    static bool has_legal_move(Position& pos);

    static uint64_t perft(Position& pos, int depth);
};

} // namespace ce
