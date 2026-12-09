#pragma once
#include "board.h"
#include <chrono>

namespace ce {

struct TimeManager {
    std::chrono::high_resolution_clock::time_point start_time;
    int soft_time = 0;       // ms, checked between iterations
    int hard_time = 0;       // ms, aborts the search
    int move_overhead = 100; // ms kept for lag
    int poll_mask = 1023;    // nodes between clock checks
    bool timed_game = false; // wtime/btime, not movetime

    void start() { start_time = std::chrono::high_resolution_clock::now(); }

    int elapsed_ms() const {
        auto now = std::chrono::high_resolution_clock::now();
        return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count());
    }

    // No stopping before depth 1 is done.
    bool min_depth_done = false;

    // Inside the search only the hard limit counts.
    bool should_abort() const {
        if (!min_depth_done) return false;
        return elapsed_ms() >= hard_time;
    }

    bool should_stop(uint64_t nodes) const {
        if (!min_depth_done) return false;
        int elapsed = elapsed_ms();
        if (elapsed >= hard_time) return true;
        if (elapsed >= soft_time && nodes > 10) return true;
        return false;
    }

    // Also stops when the next iteration is unlikely to finish in time.
    bool should_stop_iteration(int eff_soft, int last_iter_ms, int stability, bool unstable_score) const {
        if (!min_depth_done) return false;
        int elapsed = elapsed_ms();
        if (elapsed >= hard_time) return true;
        if (elapsed >= eff_soft) return true;
        if (timed_game && last_iter_ms > 0) {
            if (stability >= 2 && !unstable_score &&
                elapsed >= (eff_soft * 68) / 100 &&
                elapsed + (last_iter_ms * 150) / 100 > eff_soft) {
                return true;
            }
            if (elapsed >= (eff_soft * 90) / 100 &&
                elapsed + (last_iter_ms * 160) / 100 > hard_time) {
                return true;
            }
        }
        return false;
    }

    void set_min_depth_done(bool v) { min_depth_done = v; }

    // Soft and hard limits in ms. Material and ply refine the moves-left guess.
    static void calculate(int wtime, int btime, int winc, int binc, int moves_to_go, int stm,
                          int& soft, int& hard, int move_overhead = 100,
                          int non_pawn_mat = -1, int ply_num = 0);

    // 0.85 to 1.38: more time in sharp positions.
    static double position_stretch(const Position& pos);
};

} // namespace ce
