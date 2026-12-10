#include "board.h"
#include <sstream>
#include <vector>

namespace ce {

namespace {

// Castling rights kept after a move from or to s.
constexpr std::array<uint8_t, 64> CASTLE_KEEP = [] {
    std::array<uint8_t, 64> t{};
    for (auto& v : t) v = ALL_CASTLE;
    t[SQ_E1] = ALL_CASTLE & ~((1 << CASTLE_WK) | (1 << CASTLE_WQ));
    t[SQ_E8] = ALL_CASTLE & ~((1 << CASTLE_BK) | (1 << CASTLE_BQ));
    t[SQ_H1] = ALL_CASTLE & ~(1 << CASTLE_WK);
    t[SQ_A1] = ALL_CASTLE & ~(1 << CASTLE_WQ);
    t[SQ_H8] = ALL_CASTLE & ~(1 << CASTLE_BK);
    t[SQ_A8] = ALL_CASTLE & ~(1 << CASTLE_BQ);
    return t;
}();

struct RookHop { int from, to; };
constexpr RookHop castle_rook(int king_to) {
    const int r = rank_of(king_to);
    return file_of(king_to) == 6 ? RookHop{sq(7, r), sq(5, r)} : RookHop{sq(0, r), sq(3, r)};
}

constexpr int ep_victim(int to) { return to ^ 8; }

// A FEN move counter.
bool parse_counter(const std::string& s, int min, int& out) {
    if (s.empty() || s.size() > 4 || s.find_first_not_of("0123456789") != std::string::npos) return false;
    out = std::stoi(s);
    return out >= min;
}

} // namespace

void Position::clear() { *this = Position{}; }

bool Position::set_fen(const std::string& fen) {
    clear();
    std::istringstream iss(fen);
    std::vector<std::string> parts;
    for (std::string tok; iss >> tok; ) parts.push_back(tok);
    if (parts.size() < 2) return false;

    static const std::string letters = " PNBRQKpnbrqk";  // index = Piece
    int rank = 7, file = 0;
    for (char c : parts[0]) {
        if (c == '/') {
            if (file != 8 || rank == 0) return false;
            rank--; file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) return false;
        } else {
            const size_t p = letters.find(c, 1);
            if (p == std::string::npos || file > 7) return false;
            set_piece(sq(file++, rank), static_cast<Piece>(p));
        }
    }
    if (rank != 0 || file != 8) return false;
    if (popcount(bb[WHITE_KING]) != 1 || popcount(bb[BLACK_KING]) != 1) return false;
    // Too many pieces could overflow MoveList.
    if (popcount(color_bb[WHITE]) > 16 || popcount(color_bb[BLACK]) > 16) return false;
    if (piece_type_bb[PAWN] & (rank_bb(0) | rank_bb(7))) return false;

    if (parts[1] != "w" && parts[1] != "b") return false;
    side_to_move = parts[1] == "b" ? BLACK : WHITE;
    if (in_check(opposite(side_to_move))) return false;  // king could be captured

    if (parts.size() > 2 && parts[2] != "-") {
        for (char c : parts[2]) {
            const size_t right = std::string("KQkq").find(c);
            if (right == std::string::npos || (castling & (1 << right))) return false;
            castling |= 1 << right;
        }
        auto keep = [&](int right, int ks, Piece k, int rs, Piece r) {
            if (get_piece(ks) != k || get_piece(rs) != r) castling &= ~(1 << right);
        };
        keep(CASTLE_WK, SQ_E1, WHITE_KING, SQ_H1, WHITE_ROOK);
        keep(CASTLE_WQ, SQ_E1, WHITE_KING, SQ_A1, WHITE_ROOK);
        keep(CASTLE_BK, SQ_E8, BLACK_KING, SQ_H8, BLACK_ROOK);
        keep(CASTLE_BQ, SQ_E8, BLACK_KING, SQ_A8, BLACK_ROOK);
    }

    if (parts.size() > 3 && parts[3] != "-") {
        const std::string& ep = parts[3];
        if (ep.size() != 2 || ep[0] < 'a' || ep[0] > 'h' || ep[1] < '1' || ep[1] > '8') return false;
        const int s = sq(ep[0] - 'a', ep[1] - '1');
        const Color them = opposite(side_to_move);
        if (rank_of(s) == (them == WHITE ? 2 : 5) && get_piece(s) == NONE
            && get_piece(ep_victim(s)) == make_piece(them, PAWN))
            ep_square = s;
    }

    if (parts.size() > 4 && !parse_counter(parts[4], 0, halfmove)) return false;
    if (parts.size() > 5 && !parse_counter(parts[5], 1, fullmove)) return false;

    compute_zobrist();
    return true;
}

std::string Position::to_fen() const {
    std::string fen;
    for (int r = 7; r >= 0; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            const Piece p = get_piece(sq(f, r));
            if (p == NONE) { empty++; continue; }
            if (empty) fen += static_cast<char>('0' + empty);
            empty = 0;
            fen += " PNBRQKpnbrqk"[p];
        }
        if (empty) fen += static_cast<char>('0' + empty);
        if (r) fen += '/';
    }
    fen += side_to_move == WHITE ? " w " : " b ";
    for (int right = 0; right < 4; right++)
        if (castling & (1 << right)) fen += "KQkq"[right];
    if (!castling) fen += '-';
    fen += ' ';
    fen += ep_square == NO_SQ ? "-" : sq_name(ep_square);
    return fen + " " + std::to_string(halfmove) + " " + std::to_string(fullmove);
}

void Position::compute_zobrist() {
    zobrist_hash = ZOBRIST.castling[castling] ^ ep_key();
    for (int s = 0; s < 64; s++) zobrist_hash ^= ZOBRIST.piece[s][get_piece(s)];
    if (side_to_move == BLACK) zobrist_hash ^= ZOBRIST.side_to_move;
}

Undo Position::make_move(Move m) {
    Undo u{NONE, castling, ep_square, halfmove, zobrist_hash};
    const int from = m.from(), to = m.to();
    const Color us = side_to_move;
    const Piece mover = get_piece(from);
    const Piece placed = m.is_promo() ? make_piece(us, static_cast<PieceType>(m.promo())) : mover;

    Bitboard h = zobrist_hash ^ ep_key() ^ ZOBRIST.castling[castling];

    const int cap_sq = m.is_ep() ? ep_victim(to) : to;
    u.captured = get_piece(cap_sq);
    h ^= ZOBRIST.piece[cap_sq][u.captured];  // zero key for NONE
    if (m.is_ep()) remove_piece(cap_sq);

    remove_piece(from);
    set_piece(to, placed);
    h ^= ZOBRIST.piece[from][mover] ^ ZOBRIST.piece[to][placed];

    if (m.is_castle()) {
        const RookHop hop = castle_rook(to);
        const Piece rook = get_piece(hop.from);
        remove_piece(hop.from);
        set_piece(hop.to, rook);
        h ^= ZOBRIST.piece[hop.from][rook] ^ ZOBRIST.piece[hop.to][rook];
    }

    castling &= CASTLE_KEEP[from] & CASTLE_KEEP[to];
    halfmove = (type_of(mover) == PAWN || u.captured != NONE) ? 0 : halfmove + 1;
    ep_square = m.is_double() ? (from + to) / 2 : NO_SQ;
    side_to_move = opposite(us);
    if (us == BLACK) fullmove++;

    zobrist_hash = h ^ ZOBRIST.castling[castling] ^ ep_key() ^ ZOBRIST.side_to_move;
    return u;
}

void Position::unmake_move(Move m, const Undo& u) {
    side_to_move = opposite(side_to_move);
    const Color us = side_to_move;
    if (us == BLACK) fullmove--;
    castling = u.castling;
    ep_square = u.ep_square;
    halfmove = u.halfmove;
    zobrist_hash = u.zobrist_hash;

    const int from = m.from(), to = m.to();
    const Piece mover = m.is_promo() ? make_piece(us, PAWN) : get_piece(to);
    set_piece(from, mover);
    if (m.is_ep()) {
        remove_piece(to);
        set_piece(ep_victim(to), u.captured);
    } else {
        set_piece(to, u.captured);
    }
    if (m.is_castle()) {
        const RookHop hop = castle_rook(to);
        set_piece(hop.from, get_piece(hop.to));
        remove_piece(hop.to);
    }
}

Undo Position::make_null() {
    Undo u{NONE, castling, ep_square, halfmove, zobrist_hash};
    zobrist_hash ^= ep_key() ^ ZOBRIST.side_to_move;
    ep_square = NO_SQ;
    side_to_move = opposite(side_to_move);
    return u;
}

void Position::unmake_null(const Undo& u) {
    side_to_move = opposite(side_to_move);
    ep_square = u.ep_square;
    zobrist_hash = u.zobrist_hash;
}

bool Position::is_repetition() const {
    int count = 0;
    const int n = hash_count < HISTORY_SIZE ? hash_count : HISTORY_SIZE;
    for (int step = 1; step <= n; step++) {
        const int idx = (hash_count - step) % HISTORY_SIZE;
        if (hash_history[idx] == zobrist_hash && ++count >= 2) return true;
        // Compared first: the position after a capture can repeat too.
        if (halfmove_history[idx] == 0) break;
    }
    return false;
}

bool Position::is_insufficient_material() const {
    if (piece_type_bb[PAWN] | piece_type_bb[ROOK] | piece_type_bb[QUEEN]) return false;
    const Bitboard w = non_pawn_pieces(WHITE), b = non_pawn_pieces(BLACK);
    if (popcount(w) > 1 || popcount(b) > 1) return false;
    const Bitboard wb = w & piece_type_bb[BISHOP], bb_ = b & piece_type_bb[BISHOP];
    if (wb && bb_) {
        auto shade = [](int s) { return (file_of(s) + rank_of(s)) & 1; };
        return shade(lsb(wb)) == shade(lsb(bb_));
    }
    return true;
}

} // namespace ce
