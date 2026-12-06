#include "see.h"
#include <algorithm>

namespace ce {

int see(const Position& pos, Move m) {
    const int from = m.from(), to = m.to();
    const Bitboard diag_sliders = pos.piece_type_bb[BISHOP] | pos.piece_type_bb[QUEEN];
    const Bitboard line_sliders = pos.piece_type_bb[ROOK] | pos.piece_type_bb[QUEEN];

    // gain[d]: balance for the side making capture d if it stops there.
    int gain[32];
    const Piece victim = pos.get_piece(to);
    gain[0] = m.is_ep() ? PV_PAWN : victim != NONE ? PV[type_of(victim)] : 0;
    int on_square = PV[type_of(pos.get_piece(from))];
    if (m.is_promo()) {
        gain[0] += PV[m.promo()] - PV_PAWN;
        on_square = PV[m.promo()];
    }

    Bitboard occ = (pos.occupied() ^ sq_bb(from)) | sq_bb(to);
    if (m.is_ep()) occ ^= sq_bb(to ^ 8);

    Bitboard attackers = (pawn_attacks(BLACK, to) & pos.bb[WHITE_PAWN])
                       | (pawn_attacks(WHITE, to) & pos.bb[BLACK_PAWN])
                       | (knight_attacks(to) & pos.piece_type_bb[KNIGHT])
                       | (king_attacks(to) & pos.piece_type_bb[KING])
                       | (bishop_attacks(to, occ) & diag_sliders)
                       | (rook_attacks(to, occ) & line_sliders);

    int d = 0;
    Color turn = opposite(pos.side_to_move);
    while (d < 31) {
        attackers &= occ;
        const Bitboard ours = attackers & pos.color_bb[turn];
        if (!ours) break;

        int pt = PAWN;
        while (!(ours & pos.piece_type_bb[pt])) pt++;
        // The king can't take into an attack.
        if (pt == KING && (attackers & pos.color_bb[opposite(turn)])) break;

        d++;
        gain[d] = on_square - gain[d - 1];
        on_square = PV[pt];
        if (pt == PAWN && (rank_of(to) == 0 || rank_of(to) == 7)) {  // recapture promotes
            gain[d] += PV_QUEEN - PV_PAWN;
            on_square = PV_QUEEN;
        }
        occ ^= sq_bb(lsb(ours & pos.piece_type_bb[pt]));
        // x-rays
        attackers |= (bishop_attacks(to, occ) & diag_sliders)
                   | (rook_attacks(to, occ) & line_sliders);
        turn = opposite(turn);
    }

    // Either side may stop.
    for (; d > 0; d--) gain[d - 1] = std::min(gain[d - 1], -gain[d]);
    return gain[0];
}

} // namespace ce
