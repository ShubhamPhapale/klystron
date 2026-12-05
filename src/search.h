#pragma once
#include "board.h"
#include "eval.h"
#include "movegen.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <vector>

namespace ce {

struct SearchResult {
    Move best_move{};
    int score = 0;       // centipawns or a ply-relative mate score
    int depth = 0;       // last completed iteration
    int seldepth = 0;    // deepest ply
    uint64_t nodes = 0;
    std::vector<Move> pv;
};

struct Search {
    Position pos;
    SearchResult result;

    // Called after each iteration, for info lines.
    std::function<void(const SearchResult&)> on_iteration;

    // 0 = no limit
    uint64_t node_limit = 0;

    static constexpr int MAX_PLY = 96;

    // The caller clears the flag before each search, not search() itself, so a
    // stop sent right after go is not lost.
    void stop() { stop_flag.store(true, std::memory_order_relaxed); }
    void clear_stop() { stop_flag.store(false, std::memory_order_relaxed); }
    [[nodiscard]] bool stop_requested() const { return stop_flag.load(std::memory_order_relaxed); }

    // No new iteration after soft_ms, abort at hard_ms.
    SearchResult search(int depth, int soft_ms, int hard_ms);

    [[nodiscard]] int elapsed_ms() const;

private:
    std::atomic<bool> stop_flag{false};
    bool aborted = false;
    bool min_depth_done = false;
    uint64_t nodes = 0;
    int seldepth = 0;
    int hard_time = 0;
    std::chrono::steady_clock::time_point start_time;

    // Triangular PV table
    Move pv[MAX_PLY + 1][MAX_PLY + 1]{};
    int pv_len[MAX_PLY + 1]{};

    // False, and nothing changed, if m is illegal.
    bool make(Move m, Undo& u);
    void unmake(Move m, const Undo& u);

    int root_search(int depth, int alpha, int beta, Move first, Move& best_out);
    int negamax(int depth, int alpha, int beta, int ply);

    bool should_abort();
    void update_pv(int ply, Move m);
    void publish(int depth, int score, Move best);
};

} // namespace ce
