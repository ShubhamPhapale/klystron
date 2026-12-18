#pragma once
#include "types.h"
#include "attacks.h"
#include "move.h"
#include "zobrist.h"
#include <array>
#include <string>

namespace ce {

// What unmake_move() can't recompute.
struct Undo {
    Piece captured = NONE;  // for EP, the taken pawn
    int castling = 0;
    int ep_square = NO_SQ;
    int halfmove = 0;
    Bitboard zobrist_hash = 0;
};

struct Position {
    std::array<Piece, 64> mailbox{};

    Bitboard bb[13]{};
    Bitboard color_bb[2]{};
    Bitboard piece_type_bb[6]{};

    Color side_to_move = WHITE;
    int castling = 0;
    int castle_rook[4] = {NO_SQ, NO_SQ, NO_SQ, NO_SQ};  // rook start square per right
    std::array<uint8_t, 64> castle_keep{};             // rights kept after a move from or to s
    int ep_square = NO_SQ;        // square behind a double push
    int halfmove = 0;             // for the 50-move rule
    int fullmove = 1;
    Bitboard zobrist_hash = 0;

    // Earlier positions, for repetitions.
    static constexpr int HISTORY_SIZE = 1024;
    std::array<Bitboard, HISTORY_SIZE> hash_history{};
    std::array<int, HISTORY_SIZE> halfmove_history{};
    int hash_count = 0;

    int king_sq[2] = {NO_SQ, NO_SQ};

    void clear();

    // False for a bad or illegal FEN. Impossible castling or EP fields are
    // dropped instead. Castling may be KQkq or rook files as in Shredder-FEN.
    bool set_fen(const std::string& fen);
    [[nodiscard]] std::string to_fen() const;

    // Does not touch the hash.
    void set_piece(int s, Piece p) {
        const Bitboard b = sq_bb(s);
        const Piece old = mailbox[s];
        if (old != NONE) {
            bb[old] ^= b;
            color_bb[color_of(old)] ^= b;
            piece_type_bb[type_of(old)] ^= b;
        }
        mailbox[s] = p;
        if (p != NONE) {
            bb[p] |= b;
            color_bb[color_of(p)] |= b;
            piece_type_bb[type_of(p)] |= b;
            if (type_of(p) == KING) king_sq[color_of(p)] = s;
        }
    }
    void remove_piece(int s) { set_piece(s, NONE); }

    [[nodiscard]] Piece get_piece(int s) const { return mailbox[s]; }
    [[nodiscard]] Bitboard pieces(Color c, PieceType pt) const { return bb[make_piece(c, pt)]; }
    [[nodiscard]] Bitboard occupied() const { return color_bb[WHITE] | color_bb[BLACK]; }
    [[nodiscard]] Bitboard non_pawn_pieces(Color c) const {
        return color_bb[c] & ~piece_type_bb[PAWN] & ~piece_type_bb[KING];
    }

    void compute_zobrist();

    // A castling move goes from the king to its own rook. These give where both land.
    static int castle_king_to(int king, int rook) { return sq(rook > king ? 6 : 2, rank_of(king)); }
    static int castle_rook_to(int king, int rook) { return sq(rook > king ? 5 : 3, rank_of(king)); }

    // The caller checks that the king is safe.
    Undo make_move(Move m);
    void unmake_move(Move m, const Undo& u);

    Undo make_null();
    void unmake_null(const Undo& u);

    [[nodiscard]] bool is_attacked(int s, Color by) const {
        if (pawn_attacks(opposite(by), s) & pieces(by, PAWN)) return true;
        if (knight_attacks(s) & pieces(by, KNIGHT)) return true;
        if (king_attacks(s) & pieces(by, KING)) return true;
        const Bitboard occ = occupied(), queens = pieces(by, QUEEN);
        return (rook_attacks(s, occ) & (pieces(by, ROOK) | queens))
            || (bishop_attacks(s, occ) & (pieces(by, BISHOP) | queens));
    }
    [[nodiscard]] bool in_check(Color c) const { return is_attacked(king_sq[c], opposite(c)); }
    [[nodiscard]] bool in_check() const { return in_check(side_to_move); }

    void record_hash() { push_history(halfmove); }
    // For null moves: repetition checks stop here.
    void record_barrier() { push_history(0); }
    void pop_hash() { hash_count--; }

    [[nodiscard]] bool is_repetition() const;

    // No mate is possible: a lone knight, or bishops all on one color.
    [[nodiscard]] bool is_insufficient_material() const;

private:
    void push_history(int hm) {
        hash_history[hash_count % HISTORY_SIZE] = zobrist_hash;
        halfmove_history[hash_count % HISTORY_SIZE] = hm;
        hash_count++;
    }
    // EP only counts when a pawn can take, or repetitions are missed.
    [[nodiscard]] Bitboard ep_key() const {
        return ep_square != NO_SQ
                && (pawn_attacks(opposite(side_to_move), ep_square) & pieces(side_to_move, PAWN))
            ? ZOBRIST.ep_file[file_of(ep_square)] : 0;
    }
};

} // namespace ce
