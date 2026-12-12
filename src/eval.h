#pragma once
#include "board.h"

namespace ce {

struct Score {
    int mg = 0, eg = 0;
    constexpr Score& operator+=(Score o) { mg += o.mg; eg += o.eg; return *this; }
    constexpr Score& operator-=(Score o) { mg -= o.mg; eg -= o.eg; return *this; }
    friend constexpr Score operator*(Score s, int n) { return {s.mg * n, s.eg * n}; }
};

// Scores only, so a tuner can treat it as an array. Ranks are relative.
struct EvalWeights {
    Score material[5];            // pawn .. queen
    Score pst[6][64];             // white's view, a1 = 0
    Score tempo;

    // Mobility: squares not ours and not attacked by enemy pawns.
    Score mobility_knight[9], mobility_bishop[14], mobility_rook[15], mobility_queen[28];
    Score bishop_pair;
    Score outpost[2];             // knight, bishop
    Score trapped_bishop;         // a7/h7 bishop shut in by a b6/g6 pawn
    Score rook_open, rook_semi_open;
    Score rook_seventh;           // with pawns or the king to attack

    // Pawns
    Score doubled, isolated, backward;
    Score connected[8];           // by rank
    Score passed[8];              // by rank
    Score passed_connected[8];    // extra if connected
    Score passed_free[8];         // extra if the stop square is empty
    Score passed_own_king[8];     // by distance to the stop square
    Score passed_enemy_king[8];

    // King safety, for the defending side
    Score shield[2];              // pawns one and two ranks ahead
    Score king_open_file, king_semi_open_file;
    Score king_danger[16];        // by attack units
    Score safe_check[4];          // knight, bishop, rook, queen

    // Threats, by the attacked piece
    Score threat_by_pawn[5], threat_by_minor[5], threat_by_rook[5];
    Score hanging;                // attacked and undefended
};

struct Evaluator {
    static constexpr int PHASE_MAX = 24;

    // 24 at the start, 0 with only pawns left.
    [[nodiscard]] static int game_phase(const Position& pos);

    [[nodiscard]] static int evaluate(const Position& pos);
    [[nodiscard]] static int evaluate(const Position& pos, const EvalWeights& w);

    [[nodiscard]] static Bitboard passed_pawns(const Position& pos, Color c);
    [[nodiscard]] static Bitboard isolated_pawns(const Position& pos, Color c);
    // Backward: all neighbours ahead and the stop square hit by a pawn.
    [[nodiscard]] static Bitboard backward_pawns(const Position& pos, Color c);

    // Out of 64.
    [[nodiscard]] static int draw_scale(const Position& pos, Color stronger);
};

} // namespace ce
