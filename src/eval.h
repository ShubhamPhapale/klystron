#pragma once
#include "board.h"

namespace ce {

struct Score {
    int mg = 0, eg = 0;
    constexpr Score& operator+=(Score o) { mg += o.mg; eg += o.eg; return *this; }
    constexpr Score& operator-=(Score o) { mg -= o.mg; eg -= o.eg; return *this; }
    friend constexpr Score operator*(Score s, int n) { return {s.mg * n, s.eg * n}; }
};

// Scores only, so a tuner can treat it as an array.
struct EvalWeights {
    Score material[5];            // pawn .. queen
    Score pst[6][64];             // white's view, a1 = 0
    Score tempo;
};

struct Evaluator {
    static constexpr int PHASE_MAX = 24;

    // 24 at the start, 0 with only pawns left.
    [[nodiscard]] static int game_phase(const Position& pos);

    [[nodiscard]] static int evaluate(const Position& pos);
    [[nodiscard]] static int evaluate(const Position& pos, const EvalWeights& w);
};

} // namespace ce
