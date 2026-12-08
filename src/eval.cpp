#include "eval.h"
#include "eval_weights.h"
#include <algorithm>

namespace ce {

namespace {

constexpr int relative_sq(Color c, int s) { return c == WHITE ? s : s ^ 56; }

template <Color Us>
Score material_and_psts(const Position& pos, const EvalWeights& w) {
    Score sc;
    for (int pt = PAWN; pt <= KING; pt++) {
        for (Bitboard b = pos.pieces(Us, static_cast<PieceType>(pt)); b; ) {
            const int s = pop_lsb(b);
            if (pt != KING) sc += w.material[pt];
            sc += w.pst[pt][relative_sq(Us, s)];
        }
    }
    return sc;
}

} // namespace

int Evaluator::game_phase(const Position& pos) {
    const int phase = popcount(pos.piece_type_bb[KNIGHT] | pos.piece_type_bb[BISHOP])
                    + 2 * popcount(pos.piece_type_bb[ROOK])
                    + 4 * popcount(pos.piece_type_bb[QUEEN]);
    return std::min(phase, PHASE_MAX);
}

int Evaluator::evaluate(const Position& pos, const EvalWeights& w) {
    Score sc;
    sc += material_and_psts<WHITE>(pos, w);
    sc -= material_and_psts<BLACK>(pos, w);
    if (pos.side_to_move == WHITE) sc += w.tempo;
    else sc -= w.tempo;

    const int phase = game_phase(pos);
    const int v = (sc.mg * phase + sc.eg * (PHASE_MAX - phase)) / PHASE_MAX;
    return pos.side_to_move == WHITE ? v : -v;
}

int Evaluator::evaluate(const Position& pos) { return evaluate(pos, EVAL_WEIGHTS); }

} // namespace ce
