#include "tt.h"
#include <algorithm>
#include <new>

namespace ce {

void TranspositionTable::resize(int mb) {
    const size_t fit = static_cast<size_t>(std::max(mb, 1)) * 1024 * 1024 / sizeof(Cluster);
    size_t n = 1;
    while (n * 2 <= fit) n *= 2;
    clusters = {};  // free the old table first
    for (;; n /= 2) {
        try {
            clusters.assign(n, Cluster{});
            break;
        } catch (const std::bad_alloc&) {
            if (n == 1) throw;
        }
    }
    generation = 1;
}

void TranspositionTable::clear() {
    std::fill(clusters.begin(), clusters.end(), Cluster{});
    generation = 1;
}

TTEntry* TranspositionTable::probe(Bitboard key) {
    if (clusters.empty()) return nullptr;
    for (TTEntry& e : cluster_of(key).slot)
        if (e.key == key) return &e;
    return nullptr;
}

void TranspositionTable::store(Bitboard key, Move move, int score, int depth, uint8_t bound) {
    if (clusters.empty()) return;
    // Replace empty, then old, then shallow entries.
    auto worth = [this](const TTEntry& e) {
        return e.key == 0 ? -1 : e.depth + (e.generation() == generation ? 256 : 0);
    };
    TTEntry* victim = nullptr;
    for (TTEntry& e : cluster_of(key).slot) {
        if (e.key == key) { victim = &e; break; }
        if (!victim || worth(e) < worth(*victim)) victim = &e;
    }
    if (victim->key == key) {
        // Keep a much deeper entry over a shallow bound.
        if (bound != TT_EXACT && victim->generation() == generation && depth + 3 < victim->depth) return;
        // Fail low: keep the old move.
        if (move.is_null()) move = victim->move;
    }
    *victim = TTEntry{key, move, static_cast<int16_t>(score), static_cast<int8_t>(depth),
                      static_cast<uint8_t>(bound | (generation << 2))};
}

} // namespace ce
