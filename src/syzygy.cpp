#include "syzygy.h"
#include "movegen.h"
#include "tbprobe.h"

namespace ce::syzygy {

namespace {

bool covered(const Position& pos) {
    return pos.castling == 0 && popcount(pos.occupied()) <= static_cast<int>(TB_LARGEST);
}

unsigned ep_of(const Position& pos) { return pos.ep_square == NO_SQ ? 0 : pos.ep_square; }

} // namespace

int init(const std::string& path) {
    tb_init(path.c_str());
    return static_cast<int>(TB_LARGEST);
}

int largest() { return static_cast<int>(TB_LARGEST); }

int probe_wdl(const Position& pos) {
    if (!covered(pos) || pos.halfmove != 0) return FAILED;
    const auto& t = pos.piece_type_bb;
    const unsigned r = tb_probe_wdl(pos.color_bb[WHITE], pos.color_bb[BLACK], t[KING], t[QUEEN], t[ROOK],
                                    t[BISHOP], t[KNIGHT], t[PAWN], 0, 0, ep_of(pos), pos.side_to_move == WHITE);
    return r == TB_RESULT_FAILED ? FAILED : static_cast<int>(r);
}

Move probe_root(Position& pos, int& wdl) {
    if (!covered(pos)) return NULL_MOVE;
    const auto& t = pos.piece_type_bb;
    const unsigned r = tb_probe_root(pos.color_bb[WHITE], pos.color_bb[BLACK], t[KING], t[QUEEN], t[ROOK],
                                     t[BISHOP], t[KNIGHT], t[PAWN], pos.halfmove, 0, ep_of(pos),
                                     pos.side_to_move == WHITE, nullptr);
    if (r == TB_RESULT_FAILED || r == TB_RESULT_CHECKMATE || r == TB_RESULT_STALEMATE) return NULL_MOVE;
    wdl = static_cast<int>(TB_GET_WDL(r));

    // Fathom numbers promotions queen 1 to knight 4.
    const unsigned promo = TB_GET_PROMOTES(r);
    MoveList ml;
    MoveGen::generate_legal(pos, ml);
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml[i];
        if (m.from() == static_cast<int>(TB_GET_FROM(r)) && m.to() == static_cast<int>(TB_GET_TO(r))
            && (promo == TB_PROMOTES_NONE ? !m.is_promo() : m.promo() == static_cast<int>(QUEEN + 1 - promo)))
            return m;
    }
    return NULL_MOVE;
}

} // namespace ce::syzygy
