#include "board.h"
#include <cctype>
#include <sstream>
#include <vector>

namespace ce {

namespace {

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

    castle_keep.fill(ALL_CASTLE);
    if (parts.size() > 2 && parts[2] != "-") {
        for (char c : parts[2]) {
            const Color us = std::isupper(static_cast<unsigned char>(c)) ? WHITE : BLACK;
            const char l = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (l != 'k' && l != 'q' && (l < 'a' || l > 'h')) return false;
            const int back = us == WHITE ? 0 : 7, king = king_sq[us];
            if (rank_of(king) != back) continue;

            // K and Q mean the outermost rook on that side.
            const Piece rook = make_piece(us, ROOK);
            int rs = NO_SQ;
            if (l == 'k')
                for (int f = 7; f > file_of(king) && rs == NO_SQ; f--) rs = get_piece(sq(f, back)) == rook ? sq(f, back) : NO_SQ;
            else if (l == 'q')
                for (int f = 0; f < file_of(king) && rs == NO_SQ; f++) rs = get_piece(sq(f, back)) == rook ? sq(f, back) : NO_SQ;
            else if (get_piece(sq(l - 'a', back)) == rook)
                rs = sq(l - 'a', back);
            if (rs == NO_SQ) continue;

            const int right = (us == WHITE ? CASTLE_WK : CASTLE_BK) + (rs > king ? 0 : 1);
            if (castling & (1 << right)) return false;
            castling |= 1 << right;
            castle_rook[right] = rs;
            castle_keep[king] &= ~(3 << (us == WHITE ? CASTLE_WK : CASTLE_BK));
            castle_keep[rs] &= ~(1 << right);
        }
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
    // KQkq for the standard setup, rook files otherwise.
    bool standard = true;
    for (int right = 0; right < 4; right++)
        if (castling & (1 << right))
            standard &= file_of(king_sq[right < 2 ? WHITE : BLACK]) == 4
                     && file_of(castle_rook[right]) == (right % 2 == 0 ? 7 : 0);
    for (int right = 0; right < 4; right++)
        if (castling & (1 << right))
            fen += standard ? "KQkq"[right] : static_cast<char>((right < 2 ? 'A' : 'a') + file_of(castle_rook[right]));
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
    Bitboard h = zobrist_hash ^ ep_key() ^ ZOBRIST.castling[castling];

    if (m.is_castle()) {
        const int king_to = castle_king_to(from, to), rook_to = castle_rook_to(from, to);
        const Piece rook = get_piece(to);
        remove_piece(from);
        remove_piece(to);
        set_piece(king_to, mover);
        set_piece(rook_to, rook);
        h ^= ZOBRIST.piece[from][mover] ^ ZOBRIST.piece[to][rook]
           ^ ZOBRIST.piece[king_to][mover] ^ ZOBRIST.piece[rook_to][rook];
    } else {
        const Piece placed = m.is_promo() ? make_piece(us, static_cast<PieceType>(m.promo())) : mover;
        const int cap_sq = m.is_ep() ? ep_victim(to) : to;
        u.captured = get_piece(cap_sq);
        h ^= ZOBRIST.piece[cap_sq][u.captured];  // zero key for NONE
        if (m.is_ep()) remove_piece(cap_sq);

        remove_piece(from);
        set_piece(to, placed);
        h ^= ZOBRIST.piece[from][mover] ^ ZOBRIST.piece[to][placed];
    }

    castling &= castle_keep[from] & castle_keep[to];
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
    if (m.is_castle()) {
        const int king_to = castle_king_to(from, to), rook_to = castle_rook_to(from, to);
        const Piece king = get_piece(king_to), rook = get_piece(rook_to);
        remove_piece(king_to);
        remove_piece(rook_to);
        set_piece(from, king);
        set_piece(to, rook);
        return;
    }
    const Piece mover = m.is_promo() ? make_piece(us, PAWN) : get_piece(to);
    set_piece(from, mover);
    if (m.is_ep()) {
        remove_piece(to);
        set_piece(ep_victim(to), u.captured);
    } else {
        set_piece(to, u.captured);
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
    const Bitboard knights = piece_type_bb[KNIGHT], bishops = piece_type_bb[BISHOP];
    if (knights) return popcount(knights) == 1 && !bishops;
    constexpr Bitboard DARK = 0xAA55AA55AA55AA55ULL;
    return !(bishops & DARK) || !(bishops & ~DARK);
}

} // namespace ce
