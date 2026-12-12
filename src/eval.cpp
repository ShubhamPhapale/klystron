#include "eval.h"
#include "eval_weights.h"
#include <algorithm>
#include <cstdlib>

namespace ce {

namespace {

constexpr int relative_rank(Color c, int s) { return c == WHITE ? rank_of(s) : 7 - rank_of(s); }
constexpr int relative_sq(Color c, int s) { return c == WHITE ? s : s ^ 56; }
constexpr int distance(int a, int b) {
    const int df = file_of(a) - file_of(b), dr = rank_of(a) - rank_of(b);
    return std::max(df < 0 ? -df : df, dr < 0 ? -dr : dr);
}
// 0 in the center, 6 in a corner.
constexpr int center_distance(int s) {
    const int f = file_of(s), r = rank_of(s);
    return std::max(3 - f, f - 4) + std::max(3 - r, r - 4);
}

Bitboard all_pawn_attacks(const Position& pos, Color c) {
    return c == WHITE ? pawn_attacks_bb<WHITE>(pos.bb[WHITE_PAWN])
                      : pawn_attacks_bb<BLACK>(pos.bb[BLACK_PAWN]);
}

// Attack maps of both sides, filled before they are compared.
struct EvalInfo {
    Bitboard by[2][6]{};    
    Bitboard all[2]{};
    Bitboard king_ring[2]{};   // king and its neighbours
    int danger_units[2]{};
    int king_attackers[2]{};
};

// King attack units per square, by piece type.
constexpr int DANGER_UNITS[6] = {0, 2, 2, 3, 4, 0};

template <Color Us>
Score pawns_and_material(const Position& pos, const EvalWeights& w) {
    constexpr Color Them = Us == WHITE ? BLACK : WHITE;
    Score sc;
    for (int pt = PAWN; pt <= KING; pt++) {
        for (Bitboard b = pos.pieces(Us, static_cast<PieceType>(pt)); b; ) {
            const int s = pop_lsb(b);
            if (pt != KING) sc += w.material[pt];
            sc += w.pst[pt][relative_sq(Us, s)];
        }
    }

    const Bitboard ours = pos.pieces(Us, PAWN);
    const Bitboard passers = Evaluator::passed_pawns(pos, Us);
    sc += w.isolated * popcount(Evaluator::isolated_pawns(pos, Us));
    sc += w.backward * popcount(Evaluator::backward_pawns(pos, Us));

    // Defended by a pawn, or one beside it.
    const Bitboard connected = ours & (pawn_attacks_bb<Us>(ours)
                                     | ((ours & ~file_bb(7)) << 1) | ((ours & ~file_bb(0)) >> 1));
    for (Bitboard b = ours; b; ) {
        const int s = pop_lsb(b), r = relative_rank(Us, s);
        if (ours & ATTACKS.forward_file[Us][s]) sc += w.doubled;
        if (connected & sq_bb(s)) sc += w.connected[r];
        if (passers & sq_bb(s)) {
            const int stop = s + (Us == WHITE ? 8 : -8);
            sc += w.passed[r];
            if (connected & sq_bb(s)) sc += w.passed_connected[r];
            if (pos.get_piece(stop) == NONE) sc += w.passed_free[r];
            if (r >= 3) {
                sc += w.passed_own_king[distance(pos.king_sq[Us], stop)];
                sc += w.passed_enemy_king[distance(pos.king_sq[Them], stop)];
            }
        }
    }
    return sc;
}

template <Color Us>
Score pieces(const Position& pos, const EvalWeights& w, EvalInfo& ei) {
    constexpr Color Them = Us == WHITE ? BLACK : WHITE;
    Score sc;
    const Bitboard occ = pos.occupied();
    const Bitboard our_pawns = pos.pieces(Us, PAWN), their_pawns = pos.pieces(Them, PAWN);
    const Bitboard mobility_area = ~pos.color_bb[Us] & ~ei.by[Them][PAWN];

    auto record = [&](PieceType pt, Bitboard atk) {
        ei.by[Us][pt] |= atk;
        ei.all[Us] |= atk;
        if (const Bitboard hits = atk & ei.king_ring[Them]) {
            ei.danger_units[Them] += DANGER_UNITS[pt] * popcount(hits);
            ei.king_attackers[Them]++;
        }
        return popcount(atk & mobility_area);
    };
    auto is_outpost = [&](int s) {
        const int r = relative_rank(Us, s);
        return r >= 3 && r <= 5 && (ei.by[Us][PAWN] & sq_bb(s))
            && !(their_pawns & ATTACKS.passed_mask[Us][s] & ~file_bb(file_of(s)));
    };

    for (Bitboard b = pos.pieces(Us, KNIGHT); b; ) {
        const int s = pop_lsb(b);
        sc += w.mobility_knight[record(KNIGHT, knight_attacks(s))];
        if (is_outpost(s)) sc += w.outpost[0];
    }
    // Look through queens, and rooks through our rooks.
    const Bitboard queens = pos.piece_type_bb[QUEEN];
    for (Bitboard b = pos.pieces(Us, BISHOP); b; ) {
        const int s = pop_lsb(b);
        sc += w.mobility_bishop[record(BISHOP, bishop_attacks(s, occ ^ queens))];
        if (is_outpost(s)) sc += w.outpost[1];
        const int rel = relative_sq(Us, s);
        if ((rel == SQ_A7 && (their_pawns & sq_bb(relative_sq(Us, SQ_B6))))
            || (rel == SQ_H7 && (their_pawns & sq_bb(relative_sq(Us, SQ_G6)))))
            sc += w.trapped_bishop;
    }
    if (popcount(pos.pieces(Us, BISHOP)) >= 2) sc += w.bishop_pair;

    const Bitboard seventh = rank_bb(Us == WHITE ? 6 : 1);
    for (Bitboard b = pos.pieces(Us, ROOK); b; ) {
        const int s = pop_lsb(b);
        sc += w.mobility_rook[record(ROOK, rook_attacks(s, occ ^ queens ^ pos.pieces(Us, ROOK)))];
        const Bitboard file = FILE_BB[file_of(s)];
        if (!(our_pawns & file)) sc += (their_pawns & file) ? w.rook_semi_open : w.rook_open;
        if ((seventh & sq_bb(s))
            && ((their_pawns & seventh) || relative_rank(Us, pos.king_sq[Them]) == 7))
            sc += w.rook_seventh;
    }
    for (Bitboard b = pos.pieces(Us, QUEEN); b; )
        sc += w.mobility_queen[record(QUEEN, queen_attacks(pop_lsb(b), occ))];
    return sc;
}

template <Color Us>
Score king_safety(const Position& pos, const EvalWeights& w, const EvalInfo& ei) {
    constexpr Color Them = Us == WHITE ? BLACK : WHITE;
    Score sc;
    const int ks = pos.king_sq[Us], kf = file_of(ks), kr = rank_of(ks);
    const Bitboard our_pawns = pos.pieces(Us, PAWN), their_pawns = pos.pieces(Them, PAWN);

    const Bitboard near_files = FILE_BB[kf] | ADJACENT_FILES_BB[kf];
    for (int step = 1; step <= 2; step++) {
        const int r = Us == WHITE ? kr + step : kr - step;
        if (r >= 0 && r < 8)
            sc += w.shield[step - 1] * popcount(our_pawns & near_files & rank_bb(r));
    }
    for (int f = std::max(kf - 1, 0); f <= std::min(kf + 1, 7); f++)
        if (!(our_pawns & FILE_BB[f]))
            sc += (their_pawns & FILE_BB[f]) ? w.king_semi_open_file : w.king_open_file;

    if (ei.king_attackers[Us] >= 2)
        sc += w.king_danger[std::min(ei.danger_units[Us] / 2, 15)];

    // Safe checks
    const Bitboard safe = ~pos.color_bb[Them] & ~ei.all[Us];
    const Bitboard occ = pos.occupied();
    const Bitboard diag = bishop_attacks(ks, occ), line = rook_attacks(ks, occ);
    const Bitboard from[4] = {knight_attacks(ks), diag, line, diag | line};
    for (int i = 0; i < 4; i++)
        sc += w.safe_check[i] * popcount(from[i] & safe & ei.by[Them][KNIGHT + i]);
    return sc;
}

template <Color Us>
Score threats(const Position& pos, const EvalWeights& w, const EvalInfo& ei) {
    constexpr Color Them = Us == WHITE ? BLACK : WHITE;
    Score sc;
    const Bitboard minors = ei.by[Us][KNIGHT] | ei.by[Us][BISHOP];
    for (int pt = PAWN; pt <= QUEEN; pt++) {
        const Bitboard targets = pos.pieces(Them, static_cast<PieceType>(pt));
        sc += w.threat_by_pawn[pt]  * popcount(targets & ei.by[Us][PAWN]);
        sc += w.threat_by_minor[pt] * popcount(targets & minors);
        sc += w.threat_by_rook[pt]  * popcount(targets & ei.by[Us][ROOK]);
    }
    sc += w.hanging * popcount(pos.color_bb[Them] & ~pos.piece_type_bb[KING]
                               & ei.all[Us] & ~ei.all[Them]);
    return sc;
}

// Drive a lone king to the edge, or to the right corner with B+N.
int mop_up(const Position& pos, Color strong) {
    const Color weak = opposite(strong);
    if (popcount(pos.color_bb[weak]) != 1) return 0;
    const int rooks_queens = popcount(pos.pieces(strong, ROOK) | pos.pieces(strong, QUEEN));
    const int bishops = popcount(pos.pieces(strong, BISHOP));
    const int knights = popcount(pos.pieces(strong, KNIGHT));
    if (!rooks_queens && bishops < 2 && !(bishops && knights)) return 0;

    const int wk = pos.king_sq[weak];
    int bonus = 20 * center_distance(wk) + 10 * (7 - distance(pos.king_sq[strong], wk));
    if (!rooks_queens && bishops == 1 && knights == 1) {
        const int b = lsb(pos.pieces(strong, BISHOP));
        const bool dark = ((file_of(b) + rank_of(b)) & 1) == 0;  // a1 is dark
        const int corner = dark ? std::min(distance(wk, SQ_A1), distance(wk, SQ_H8))
                                : std::min(distance(wk, SQ_A8), distance(wk, SQ_H1));
        bonus += 30 * (7 - corner);
    }
    return bonus;
}

} // namespace

int Evaluator::game_phase(const Position& pos) {
    const int phase = popcount(pos.piece_type_bb[KNIGHT] | pos.piece_type_bb[BISHOP])
                    + 2 * popcount(pos.piece_type_bb[ROOK])
                    + 4 * popcount(pos.piece_type_bb[QUEEN]);
    return std::min(phase, PHASE_MAX);
}

Bitboard Evaluator::passed_pawns(const Position& pos, Color c) {
    Bitboard out = 0;
    const Bitboard enemy = pos.pieces(opposite(c), PAWN);
    for (Bitboard b = pos.pieces(c, PAWN); b; ) {
        const int s = pop_lsb(b);
        if (!(enemy & ATTACKS.passed_mask[c][s])) out |= sq_bb(s);
    }
    return out;
}

Bitboard Evaluator::isolated_pawns(const Position& pos, Color c) {
    Bitboard out = 0;
    const Bitboard ours = pos.pieces(c, PAWN);
    for (int f = 0; f < 8; f++)
        if (!(ours & ADJACENT_FILES_BB[f])) out |= ours & FILE_BB[f];
    return out;
}

Bitboard Evaluator::backward_pawns(const Position& pos, Color c) {
    Bitboard out = 0;
    const Bitboard ours = pos.pieces(c, PAWN);
    const Bitboard enemy_attacks = all_pawn_attacks(pos, opposite(c));
    for (Bitboard b = ours; b; ) {
        const int s = pop_lsb(b), stop = s + (c == WHITE ? 8 : -8);
        const Bitboard neighbours = ours & ADJACENT_FILES_BB[file_of(s)];
        if (neighbours && !(neighbours & ~ATTACKS.passed_mask[c][s]) && (enemy_attacks & sq_bb(stop)))
            out |= sq_bb(s);
    }
    return out;
}

int Evaluator::draw_scale(const Position& pos, Color stronger) {
    const Color weaker = opposite(stronger);
    const Bitboard wb = pos.bb[WHITE_BISHOP], bb = pos.bb[BLACK_BISHOP];
    if (popcount(wb) == 1 && popcount(bb) == 1 && pos.piece_type_bb[PAWN]
        && pos.non_pawn_pieces(WHITE) == wb && pos.non_pawn_pieces(BLACK) == bb) {
        const int a = lsb(wb), b = lsb(bb);
        if (((file_of(a) + rank_of(a)) ^ (file_of(b) + rank_of(b))) & 1) return 32;
    }
    if (!pos.pieces(stronger, PAWN)) {
        // No pawns: a minor up rarely wins, two knights never.
        auto material = [&](Color c) {
            int v = 0;
            for (int pt = KNIGHT; pt <= QUEEN; pt++)
                v += PV[pt] * popcount(pos.pieces(c, static_cast<PieceType>(pt)));
            return v;
        };
        const int strong = material(stronger);
        if (strong - material(weaker) <= PV_BISHOP) return 8;
        if (strong == 2 * PV_KNIGHT && popcount(pos.pieces(stronger, KNIGHT)) == 2) return 8;
    }
    return 64;
}

int Evaluator::evaluate(const Position& pos, const EvalWeights& w) {
    EvalInfo ei;
    for (Color c : {WHITE, BLACK}) {
        const Bitboard king = king_attacks(pos.king_sq[c]);
        ei.king_ring[c] = king | sq_bb(pos.king_sq[c]);
        ei.by[c][KING] = king;
        ei.by[c][PAWN] = all_pawn_attacks(pos, c);
        ei.all[c] = king | ei.by[c][PAWN];
    }

    Score sc;
    sc += pawns_and_material<WHITE>(pos, w);
    sc -= pawns_and_material<BLACK>(pos, w);
    sc += pieces<WHITE>(pos, w, ei);
    sc -= pieces<BLACK>(pos, w, ei);
    sc += king_safety<WHITE>(pos, w, ei);
    sc -= king_safety<BLACK>(pos, w, ei);
    sc += threats<WHITE>(pos, w, ei);
    sc -= threats<BLACK>(pos, w, ei);
    if (pos.side_to_move == WHITE) sc += w.tempo;
    else sc -= w.tempo;

    const int phase = game_phase(pos);
    int v = (sc.mg * phase + sc.eg * (PHASE_MAX - phase)) / PHASE_MAX;
    if (v) {
        const Color stronger = v > 0 ? WHITE : BLACK;
        v = v * draw_scale(pos, stronger) / 64;
        v += v > 0 ? mop_up(pos, WHITE) : -mop_up(pos, BLACK);
    }
    return pos.side_to_move == WHITE ? v : -v;
}

int Evaluator::evaluate(const Position& pos) { return evaluate(pos, EVAL_WEIGHTS); }

} // namespace ce
