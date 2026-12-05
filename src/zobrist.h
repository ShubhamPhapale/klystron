#pragma once
#include "types.h"

namespace ce {

struct Zobrist {
    Bitboard piece[64][13]{};  // zero for NONE
    Bitboard castling[16]{};
    Bitboard ep_file[8]{};     // by file
    Bitboard side_to_move{};

    static constexpr Zobrist generate() {
        Zobrist z;
        uint64_t state = 0xDEADBEEF;
        auto next = [&state]() {  // splitmix64
            uint64_t x = (state += 0x9E3779B97F4A7C15ULL);
            x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
            x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
            return x ^ (x >> 31);
        };
        for (auto& square : z.piece)
            for (int p = 1; p <= 12; p++) square[p] = next();
        for (auto& k : z.castling) k = next();
        for (auto& k : z.ep_file) k = next();
        z.side_to_move = next();
        return z;
    }
};

inline constexpr Zobrist ZOBRIST = Zobrist::generate();

} // namespace ce
