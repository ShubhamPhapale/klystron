#include "movegen.h"

namespace ce {

namespace {

void add_promotions(MoveList& ml, int from, int to) {
    ml.add(Move::promo(from, to, QUEEN));
    ml.add(Move::promo(from, to, ROOK));
    ml.add(Move::promo(from, to, BISHOP));
    ml.add(Move::promo(from, to, KNIGHT));
}

template <Color Us, bool CapturesOnly>
void pawn_moves(const Position& pos, MoveList& ml) {
    constexpr Color Them = Us == WHITE ? BLACK : WHITE;
    constexpr int Up = Us == WHITE ? 8 : -8;
    constexpr Bitboard PromoRank = rank_bb(Us == WHITE ? 7 : 0);
    constexpr int StartRank = Us == WHITE ? 1 : 6;

    const Bitboard enemies = pos.color_bb[Them];
    const Bitboard empty = ~pos.occupied();

    for (Bitboard pawns = pos.pieces(Us, PAWN); pawns; ) {
        const int s = pop_lsb(pawns);
        const int up = s + Up;
        if (empty & sq_bb(up)) {
            if (PromoRank & sq_bb(up)) {
                add_promotions(ml, s, up);
            } else if constexpr (!CapturesOnly) {
                ml.add(Move::quiet(s, up));
                if (rank_of(s) == StartRank && (empty & sq_bb(up + Up)))
                    ml.add(Move::dbl(s, up + Up));
            }
        }
        for (Bitboard caps = pawn_attacks(Us, s) & enemies; caps; ) {
            const int t = pop_lsb(caps);
            if (PromoRank & sq_bb(t)) add_promotions(ml, s, t);
            else ml.add(Move::capture(s, t));
        }
    }

    if (pos.ep_square != NO_SQ)
        for (Bitboard p = pawn_attacks(Them, pos.ep_square) & pos.pieces(Us, PAWN); p; )
            ml.add(Move::ep(pop_lsb(p), pos.ep_square));
}

template <Color Us>
void castling_moves(const Position& pos, MoveList& ml) {
    constexpr Color Them = Us == WHITE ? BLACK : WHITE;
    constexpr int E = Us == WHITE ? SQ_E1 : SQ_E8;
    constexpr int King = Us == WHITE ? CASTLE_WK : CASTLE_BK;
    constexpr int Queen = Us == WHITE ? CASTLE_WQ : CASTLE_BQ;
    if (!(pos.castling & ((1 << King) | (1 << Queen))) || pos.is_attacked(E, Them)) return;

    const Bitboard occ = pos.occupied();
    if ((pos.castling & (1 << King)) && !(occ & (sq_bb(E + 1) | sq_bb(E + 2)))
        && !pos.is_attacked(E + 1, Them) && !pos.is_attacked(E + 2, Them))
        ml.add(Move::castle(E, E + 2));
    if ((pos.castling & (1 << Queen)) && !(occ & (sq_bb(E - 1) | sq_bb(E - 2) | sq_bb(E - 3)))
        && !pos.is_attacked(E - 1, Them) && !pos.is_attacked(E - 2, Them))
        ml.add(Move::castle(E, E - 2));
}

template <Color Us, bool CapturesOnly>
void all_moves(const Position& pos, MoveList& ml) {
    const Bitboard enemies = pos.color_bb[opposite(Us)];
    const Bitboard occ = pos.occupied();

    pawn_moves<Us, CapturesOnly>(pos, ml);
    for (PieceType pt : {KNIGHT, BISHOP, ROOK, QUEEN, KING}) {
        for (Bitboard from = pos.pieces(Us, pt); from; ) {
            const int s = pop_lsb(from);
            const Bitboard atk = piece_attacks(pt, s, occ);
            for (Bitboard t = atk & enemies; t; ) ml.add(Move::capture(s, pop_lsb(t)));
            if constexpr (!CapturesOnly)
                for (Bitboard t = atk & ~occ; t; ) ml.add(Move::quiet(s, pop_lsb(t)));
        }
    }
    if constexpr (!CapturesOnly) castling_moves<Us>(pos, ml);
}

} // namespace

void MoveGen::generate(const Position& pos, MoveList& ml) {
    ml.clear();
    pos.side_to_move == WHITE ? all_moves<WHITE, false>(pos, ml) : all_moves<BLACK, false>(pos, ml);
}

void MoveGen::generate_captures(const Position& pos, MoveList& ml) {
    ml.clear();
    pos.side_to_move == WHITE ? all_moves<WHITE, true>(pos, ml) : all_moves<BLACK, true>(pos, ml);
}

void MoveGen::generate_legal(Position& pos, MoveList& ml) {
    MoveList pseudo;
    generate(pos, pseudo);
    ml.clear();
    for (int i = 0; i < pseudo.size(); i++) {
        const Undo u = pos.make_move(pseudo[i]);
        if (!pos.in_check(opposite(pos.side_to_move))) ml.add(pseudo[i]);
        pos.unmake_move(pseudo[i], u);
    }
}

bool MoveGen::has_legal_move(Position& pos) {
    MoveList ml;
    generate_legal(pos, ml);
    return ml.size() > 0;
}

uint64_t MoveGen::perft(Position& pos, int depth) {
    if (depth == 0) return 1;
    MoveList ml;
    generate(pos, ml);
    uint64_t nodes = 0;
    for (int i = 0; i < ml.size(); i++) {
        const Undo u = pos.make_move(ml[i]);
        if (!pos.in_check(opposite(pos.side_to_move)))
            nodes += depth == 1 ? 1 : perft(pos, depth - 1);
        pos.unmake_move(ml[i], u);
    }
    return nodes;
}

} // namespace ce
