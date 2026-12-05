#pragma once
// Attack tables, built at compile time. Sliders use hyperbola quintessence,
// with a small lookup table for ranks.
#include "types.h"

namespace ce {

inline constexpr Bitboard FILE_A_BB = 0x0101010101010101ULL;
inline constexpr Bitboard RANK_1_BB = 0xFFULL;
constexpr Bitboard file_bb(int f) { return FILE_A_BB << f; }
constexpr Bitboard rank_bb(int r) { return RANK_1_BB << (8 * r); }

inline constexpr std::array<Bitboard, 8> FILE_BB = [] {
    std::array<Bitboard, 8> t{};
    for (int f = 0; f < 8; f++) t[f] = file_bb(f);
    return t;
}();

inline constexpr std::array<Bitboard, 8> ADJACENT_FILES_BB = [] {
    std::array<Bitboard, 8> t{};
    for (int f = 0; f < 8; f++)
        t[f] = (f > 0 ? file_bb(f - 1) : 0) | (f < 7 ? file_bb(f + 1) : 0);
    return t;
}();

struct AttackTables {
    Bitboard pawn[2][64]{};    // [color][sq]
    Bitboard knight[64]{};
    Bitboard king[64]{};
    Bitboard file[64]{};       // lines through sq, without sq
    Bitboard diag[64]{};       // a1-h8 direction
    Bitboard anti[64]{};       // h1-a8 direction
    uint8_t rank[64][8]{};     // [inner occupancy b..g][file]
    // Squares ahead of sq: on its file, and on its and the adjacent files.
    Bitboard forward_file[2][64]{};
    Bitboard passed_mask[2][64]{};

    static constexpr AttackTables build() {
        AttackTables t;
        auto on = [](int f, int r) { return f >= 0 && f < 8 && r >= 0 && r < 8; };
        constexpr int kn[8][2] = {{-1,-2},{1,-2},{-2,-1},{2,-1},{-2,1},{2,1},{-1,2},{1,2}};
        for (int s = 0; s < 64; s++) {
            const int f = file_of(s), r = rank_of(s);
            for (int df = -1; df <= 1; df += 2) {
                if (on(f + df, r + 1)) t.pawn[WHITE][s] |= sq_bb(sq(f + df, r + 1));
                if (on(f + df, r - 1)) t.pawn[BLACK][s] |= sq_bb(sq(f + df, r - 1));
            }
            for (auto& d : kn)
                if (on(f + d[0], r + d[1])) t.knight[s] |= sq_bb(sq(f + d[0], r + d[1]));
            for (int df = -1; df <= 1; df++)
                for (int dr = -1; dr <= 1; dr++)
                    if ((df || dr) && on(f + df, r + dr)) t.king[s] |= sq_bb(sq(f + df, r + dr));
            for (int x = 0; x < 64; x++) {
                if (x == s) continue;
                const int xf = file_of(x), xr = rank_of(x);
                if (xf == f) t.file[s] |= sq_bb(x);
                if (xf - xr == f - r) t.diag[s] |= sq_bb(x);
                if (xf + xr == f + r) t.anti[s] |= sq_bb(x);
                const int df = xf > f ? xf - f : f - xf;
                if (df <= 1 && xr > r) t.passed_mask[WHITE][s] |= sq_bb(x);
                if (df <= 1 && xr < r) t.passed_mask[BLACK][s] |= sq_bb(x);
            }
            for (int c = 0; c < 2; c++)
                t.forward_file[c][s] = t.passed_mask[c][s] & file_bb(f);
        }
        for (int occ6 = 0; occ6 < 64; occ6++) {
            const int occ = occ6 << 1;  // a and h files never matter
            for (int f = 0; f < 8; f++) {
                int atk = 0;
                for (int x = f - 1; x >= 0; x--) { atk |= 1 << x; if (occ & (1 << x)) break; }
                for (int x = f + 1; x < 8; x++)  { atk |= 1 << x; if (occ & (1 << x)) break; }
                t.rank[occ6][f] = static_cast<uint8_t>(atk);
            }
        }
        return t;
    }
};

inline constexpr AttackTables ATTACKS = AttackTables::build();

constexpr Bitboard pawn_attacks(Color c, int s) { return ATTACKS.pawn[c][s]; }
constexpr Bitboard knight_attacks(int s) { return ATTACKS.knight[s]; }
constexpr Bitboard king_attacks(int s) { return ATTACKS.king[s]; }

// o^(o-2r), once as is and once byte-swapped for the blockers below.
constexpr Bitboard line_attacks(int s, Bitboard occ, Bitboard mask) {
    const Bitboard r = sq_bb(s), o = occ & mask;
    return ((o - r) ^ __builtin_bswap64(__builtin_bswap64(o) - __builtin_bswap64(r))) & mask;
}

constexpr Bitboard rook_attacks(int s, Bitboard occ) {
    const int shift = s & 56;
    const int occ6 = static_cast<int>((occ >> (shift + 1)) & 63);
    return line_attacks(s, occ, ATTACKS.file[s])
         | (static_cast<Bitboard>(ATTACKS.rank[occ6][file_of(s)]) << shift);
}
constexpr Bitboard bishop_attacks(int s, Bitboard occ) {
    return line_attacks(s, occ, ATTACKS.diag[s]) | line_attacks(s, occ, ATTACKS.anti[s]);
}
constexpr Bitboard queen_attacks(int s, Bitboard occ) {
    return rook_attacks(s, occ) | bishop_attacks(s, occ);
}

constexpr Bitboard piece_attacks(PieceType pt, int s, Bitboard occ) {
    switch (pt) {
        case KNIGHT: return knight_attacks(s);
        case BISHOP: return bishop_attacks(s, occ);
        case ROOK:   return rook_attacks(s, occ);
        case QUEEN:  return queen_attacks(s, occ);
        case KING:   return king_attacks(s);
        default:     return 0;
    }
}

// All pawns of one color at once.
template <Color C>
constexpr Bitboard pawn_attacks_bb(Bitboard pawns) {
    if constexpr (C == WHITE)
        return ((pawns & ~file_bb(0)) << 7) | ((pawns & ~file_bb(7)) << 9);
    else
        return ((pawns & ~file_bb(0)) >> 9) | ((pawns & ~file_bb(7)) >> 7);
}

} // namespace ce
