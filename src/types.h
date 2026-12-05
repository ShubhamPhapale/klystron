#pragma once
#include <cstdint>
#include <cstddef>
#include <array>
#include <string>

namespace ce {

// White pieces are 1..6, black 7..12, NONE is an empty square.
enum Piece : uint8_t {
    NONE = 0,
    WHITE_PAWN = 1,
    WHITE_KNIGHT = 2,
    WHITE_BISHOP = 3,
    WHITE_ROOK = 4,
    WHITE_QUEEN = 5,
    WHITE_KING = 6,
    BLACK_PAWN = 7,
    BLACK_KNIGHT = 8,
    BLACK_BISHOP = 9,
    BLACK_ROOK = 10,
    BLACK_QUEEN = 11,
    BLACK_KING = 12,
};

enum Color : uint8_t {
    WHITE = 0,
    BLACK = 1,
    NUM_COLORS = 2,
};

enum PieceType : uint8_t {
    PAWN = 0,
    KNIGHT = 1,
    BISHOP = 2,
    ROOK = 3,
    QUEEN = 4,
    KING = 5,
    NUM_PIECE_TYPES = 6,
};

constexpr int SQ_A1 = 0, SQ_B1 = 1, SQ_C1 = 2, SQ_D1 = 3, SQ_E1 = 4, SQ_F1 = 5, SQ_G1 = 6, SQ_H1 = 7;
constexpr int SQ_A2 = 8, SQ_B2 = 9, SQ_C2 = 10, SQ_D2 = 11, SQ_E2 = 12, SQ_F2 = 13, SQ_G2 = 14, SQ_H2 = 15;
constexpr int SQ_A3 = 16, SQ_B3 = 17, SQ_C3 = 18, SQ_D3 = 19, SQ_E3 = 20, SQ_F3 = 21, SQ_G3 = 22, SQ_H3 = 23;
constexpr int SQ_A4 = 24, SQ_B4 = 25, SQ_C4 = 26, SQ_D4 = 27, SQ_E4 = 28, SQ_F4 = 29, SQ_G4 = 30, SQ_H4 = 31;
constexpr int SQ_A5 = 32, SQ_B5 = 33, SQ_C5 = 34, SQ_D5 = 35, SQ_E5 = 36, SQ_F5 = 37, SQ_G5 = 38, SQ_H5 = 39;
constexpr int SQ_A6 = 40, SQ_B6 = 41, SQ_C6 = 42, SQ_D6 = 43, SQ_E6 = 44, SQ_F6 = 45, SQ_G6 = 46, SQ_H6 = 47;
constexpr int SQ_A7 = 48, SQ_B7 = 49, SQ_C7 = 50, SQ_D7 = 51, SQ_E7 = 52, SQ_F7 = 53, SQ_G7 = 54, SQ_H7 = 55;
constexpr int SQ_A8 = 56, SQ_B8 = 57, SQ_C8 = 58, SQ_D8 = 59, SQ_E8 = 60, SQ_F8 = 61, SQ_G8 = 62, SQ_H8 = 63;

constexpr int NO_SQ = -1;

constexpr int file_of(int sq) { return sq & 7; }
constexpr int rank_of(int sq) { return sq >> 3; }
constexpr int sq(int file, int rank) { return (rank << 3) | file; }

constexpr Color color_of(Piece p) { return (p >= WHITE_PAWN && p <= WHITE_KING) ? WHITE : BLACK; }
constexpr Color opposite(Color c) { return static_cast<Color>(c ^ 1); }
// type_of(NONE) is PAWN, so it is always a valid index.
constexpr PieceType type_of(Piece p) { return p == NONE ? PAWN : static_cast<PieceType>((p - 1) % 6); }
constexpr Piece make_piece(Color c, PieceType t) { return static_cast<Piece>(c * 6 + t + 1); }
constexpr Piece flip_color(Piece p) { return p == NONE ? NONE : static_cast<Piece>(p <= WHITE_KING ? p + 6 : p - 6); }

// Castling rights
constexpr int CASTLE_WK = 0;
constexpr int CASTLE_WQ = 1;
constexpr int CASTLE_BK = 2;
constexpr int CASTLE_BQ = 3;
constexpr int ALL_CASTLE = 0xF;

constexpr int MATE_SCORE = 30000;
constexpr int MATE = MATE_SCORE;
constexpr int INFINITE = 32000;

// Plain piece values for SEE, move ordering and time management.
constexpr int PV_PAWN = 100;
constexpr int PV_KNIGHT = 320;
constexpr int PV_BISHOP = 330;
constexpr int PV_ROOK = 500;
constexpr int PV_QUEEN = 900;

// The king is last to recapture in SEE.
inline constexpr int PV[6] = { PV_PAWN, PV_KNIGHT, PV_BISHOP, PV_ROOK, PV_QUEEN, 20000 };

using Bitboard = uint64_t;

constexpr Bitboard ALL_SQ = ~0ULL;
constexpr Bitboard EMPTY_BB = 0;

// lsb and msb of an empty board are -1.
constexpr Bitboard sq_bb(int s) { return 1ULL << s; }
constexpr int popcount(Bitboard b) { return __builtin_popcountll(b); }
constexpr int lsb(Bitboard b) { return b ? __builtin_ctzll(b) : -1; }
constexpr int msb(Bitboard b) { return b ? 63 - __builtin_clzll(b) : -1; }
// b must not be empty.
constexpr int pop_lsb(Bitboard& b) { int s = __builtin_ctzll(b); b &= b - 1; return s; }

// thread_local: used by both threads.
inline const char* sq_name(int s) {
    static const char files[] = "abcdefgh";
    thread_local char buf[3];
    buf[0] = files[file_of(s)];
    buf[1] = '1' + rank_of(s);
    buf[2] = 0;
    return buf;
}

// TT entry flags
constexpr uint8_t TT_EXACT = 0;
constexpr uint8_t TT_LOWER = 1;
constexpr uint8_t TT_UPPER = 2;

} // namespace ce
