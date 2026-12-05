#include "eval.h"

namespace ce {

int Evaluator::evaluate(const Position& pos) {
    int v = 0;
    for (int pt = PAWN; pt < KING; pt++)
        v += PV[pt] * (popcount(pos.pieces(WHITE, static_cast<PieceType>(pt)))
                     - popcount(pos.pieces(BLACK, static_cast<PieceType>(pt))));
    return pos.side_to_move == WHITE ? v : -v;
}

} // namespace ce
