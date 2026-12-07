#pragma once
// Four entries per 64-byte cluster. Flags: bound (2 bits) and generation (6).
#include "types.h"
#include "move.h"
#include <vector>

namespace ce {

struct TTEntry {
    Bitboard key = 0;    // 0 = empty
    Move move{};
    int16_t score = 0;
    int8_t depth = 0;
    uint8_t flags = 0;

    [[nodiscard]] uint8_t bound() const { return flags & 3; }
    [[nodiscard]] int generation() const { return flags >> 2; }
};

struct TranspositionTable {
    static constexpr int SLOTS = 4;
    struct alignas(64) Cluster { TTEntry slot[SLOTS]; };
    static_assert(sizeof(Cluster) == 64);

    std::vector<Cluster> clusters;  // power of two
    int generation = 1;

    void resize(int mb);
    void clear();
    // Older entries become replaceable.
    void new_search() { generation = (generation + 1) & 0x3F; }

    [[nodiscard]] TTEntry* probe(Bitboard key);
    void store(Bitboard key, Move move, int score, int depth, uint8_t bound);

    [[nodiscard]] Cluster& cluster_of(Bitboard key) { return clusters[key & (clusters.size() - 1)]; }

    // Mate scores are stored relative to the node, not the root.
    static constexpr int MATE_BOUND = MATE - 1000;
    static int score_to_tt(int score, int ply) {
        return score > MATE_BOUND ? score + ply : score < -MATE_BOUND ? score - ply : score;
    }
    static int score_from_tt(int score, int ply) {
        return score > MATE_BOUND ? score - ply : score < -MATE_BOUND ? score + ply : score;
    }
};

} // namespace ce
