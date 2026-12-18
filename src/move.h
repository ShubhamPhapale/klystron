#pragma once
// from (6 bits) | to (6) | type (4). Promotions are types 5..8: N, B, R, Q.
#include "types.h"
#include <cstdint>
#include <string>
#include <utility>

namespace ce {

struct Move {
    uint16_t raw;

    constexpr Move() : raw(0) {}
    constexpr explicit Move(uint16_t r) : raw(r) {}

    constexpr int from() const { return raw & 0x3F; }
    constexpr int to() const { return (raw >> 6) & 0x3F; }
    constexpr uint8_t info() const { return (raw >> 12) & 0xF; }

    constexpr bool is_null() const { return raw == 0; }
    constexpr bool is_quiet() const { return info() == 0; }
    constexpr bool is_capture() const { return info() == 1; }
    constexpr bool is_tactical() const { return is_capture() || is_ep(); }
    constexpr bool is_double() const { return info() == 2; }
    constexpr bool is_ep() const { return info() == 3; }
    constexpr bool is_castle() const { return info() == 4; }
    constexpr bool is_promo() const { return info() >= 5; }
    constexpr int promo() const { return is_promo() ? (info() - 5) + KNIGHT : 0; }

    constexpr bool operator==(const Move& o) const { return raw == o.raw; }
    constexpr bool operator!=(const Move& o) const { return raw != o.raw; }

    static constexpr uint8_t INFO_QUIET = 0;
    static constexpr uint8_t INFO_CAPTURE = 1;
    static constexpr uint8_t INFO_DOUBLE = 2;
    static constexpr uint8_t INFO_EP = 3;
    static constexpr uint8_t INFO_CASTLE = 4;
    static constexpr uint8_t INFO_PROMO_N = 5;
    static constexpr uint8_t INFO_PROMO_B = 6;
    static constexpr uint8_t INFO_PROMO_R = 7;
    static constexpr uint8_t INFO_PROMO_Q = 8;

    static constexpr Move make(int from, int to, uint8_t inf) {
        return Move{static_cast<uint16_t>(from | (to << 6) | (inf << 12))};
    }

    static constexpr Move quiet(int from, int to) { return make(from, to, INFO_QUIET); }
    static constexpr Move capture(int from, int to) { return make(from, to, INFO_CAPTURE); }
    static constexpr Move dbl(int from, int to) { return make(from, to, INFO_DOUBLE); }
    static constexpr Move ep(int from, int to) { return make(from, to, INFO_EP); }
    static constexpr Move castle(int from, int to) { return make(from, to, INFO_CASTLE); }
    static constexpr Move promo(int from, int to, PieceType pt) {
        return make(from, to, static_cast<uint8_t>(INFO_PROMO_N + (pt - KNIGHT)));
    }

    // Castling is stored as king takes rook, which is also the Chess960 format.
    // Standard chess writes the king's destination instead.
    std::string to_uci(bool chess960 = false) const {
        const int dest = is_castle() && !chess960 ? (to() > from() ? 6 : 2) + (from() & ~7) : to();
        char buf[6];
        buf[0] = 'a' + file_of(from());
        buf[1] = '1' + rank_of(from());
        buf[2] = 'a' + file_of(dest);
        buf[3] = '1' + rank_of(dest);
        if (is_promo()) {
            buf[4] = "nbrq"[promo() - KNIGHT];
            buf[5] = 0;
        } else {
            buf[4] = 0;
        }
        return std::string(buf, 4 + (is_promo() ? 1 : 0));
    }

    static Move from_uci(const std::string& s) {
        // Squares and promotion only: match it against the legal moves.
        int from = (s[0] - 'a') | ((s[1] - '1') << 3);
        int to = (s[2] - 'a') | ((s[3] - '1') << 3);
        if (s.size() >= 5) {
            PieceType pt;
            switch (s[4]) {
                case 'n': case 'N': pt = KNIGHT; break;
                case 'b': case 'B': pt = BISHOP; break;
                case 'r': case 'R': pt = ROOK; break;
                default: pt = QUEEN; break;
            }
            return promo(from, to, pt);
        }
        return quiet(from, to);
    }
};

constexpr Move NULL_MOVE{};

// No position has more than 218 legal moves.
struct MoveList {
    Move moves[256];
    int count = 0;

    void add(Move m) { moves[count++] = m; }
    Move operator[](int i) const { return moves[i]; }
    Move& operator[](int i) { return moves[i]; }
    int size() const { return count; }
    void clear() { count = 0; }

    // Brings the best remaining move to i, so a cutoff skips sorting the rest.
    Move pick(int i, int scores[]) {
        int best = i;
        for (int j = i + 1; j < count; j++)
            if (scores[j] > scores[best]) best = j;
        std::swap(moves[i], moves[best]);
        std::swap(scores[i], scores[best]);
        return moves[i];
    }
};

} // namespace ce
