#pragma once
#include "board.h"
#include "eval.h"
#include "movegen.h"
#include "nnue.h"
#include "timeman.h"
#include "tt.h"
#include <atomic>
#include <functional>
#include <vector>

namespace ce {

struct SearchResult {
    Move best_move{};
    int score = 0;       // centipawns or a ply-relative mate score
    int depth = 0;       // last completed iteration
    int seldepth = 0;    // deepest PV ply
    uint64_t nodes = 0;
    std::vector<Move> pv;
};

struct Search {
    Position pos;
    TranspositionTable own_tt;
    TranspositionTable& tt;  // helper threads share the main thread's table
    SearchResult result;
    TimeManager tm;

    // Called after each iteration, for info lines.
    std::function<void(const SearchResult&)> on_iteration;

    // 0 = no limit. The soft limit is checked between iterations.
    uint64_t node_limit = 0;
    uint64_t soft_node_limit = 0;

    // Network evaluation; the HCE is used when it is off or not loaded.
    NNUE nnue{MAX_PLY + 32};
    bool use_nnue = true;
    [[nodiscard]] bool nnue_active() const { return use_nnue && nnue.loaded(); }

    static constexpr int MAX_PLY = 96;
    static constexpr int Q_MAX_PLY = 16;
    static constexpr int EVAL_CLAMP = 20000;  // keeps evals clear of mate scores
    static constexpr int RFP_MARGIN = 70;     // per ply
    static constexpr int RAZOR_MARGIN = 250;  // per ply
    static constexpr int HIST_MAX = 16384;
    static constexpr int TB_WIN = TranspositionTable::MATE_BOUND - 2 * MAX_PLY;

    // The caller clears the flag before each search, not search() itself, so a
    // stop sent right after go is not lost.
    void stop() { stop_flag.store(true, std::memory_order_relaxed); }
    void clear_stop() { stop_flag.store(false, std::memory_order_relaxed); }
    [[nodiscard]] bool stop_requested() const { return stop_flag.load(std::memory_order_relaxed); }

    // While pondering, the limits only apply once ponderhit comes.
    void set_pondering(bool on) { ponder_done = false; ponder_flag = on; }
    void ponderhit() { if (ponder_flag.exchange(false) && ponder_done) stop(); }
    [[nodiscard]] bool pondering() const { return ponder_flag; }

    Search() : tt(own_tt) {}
    explicit Search(TranspositionTable& shared) : tt(shared) {}

    void set_tt_size(int mb) { tt.resize(mb); }
    [[nodiscard]] uint64_t nodes_searched() const { return node_count.load(std::memory_order_relaxed); }

    // Everything but the TT.
    void clear();

    // Returns a legal move whenever there is one.
    SearchResult search(int depth, int soft_ms, int hard_ms, int move_overhead = 100,
                        bool timer_started = false);

    // Public for the tests.

    Move killers[MAX_PLY + 1][2]{};
    // [side][from][to]
    int history[2][64][64]{};
    // Quiet replies that refuted the opponent's [from][to].
    Move countermove[64][64]{};
    // Continuation history, by the moves one and two plies back.
    static constexpr int CONT_SIZE = 12 * 64;
    std::vector<int16_t> cont_hist = std::vector<int16_t>(CONT_SIZE * CONT_SIZE);
    // [piece][to][captured type]
    int capture_hist[12][64][6]{};
    // piece * 64 + to of the move made at each ply, -1 for a null move
    int move_key[MAX_PLY + 1]{};
    // Static eval by ply, NO_EVAL in check.
    static constexpr int NO_EVAL = -INFINITE;
    int eval_stack[MAX_PLY + 1]{};

    // History gravity: stays within +-HIST_MAX.
    template <typename T>
    static void update_history(T& entry, int bonus) {
        entry += bonus - entry * (bonus < 0 ? -bonus : bonus) / HIST_MAX;
    }

    [[nodiscard]] int quiet_history(Move m, int ply) const;
    [[nodiscard]] int& capture_history(Move m) {
        const PieceType victim = m.is_ep() ? PAWN : type_of(pos.get_piece(m.to()));
        return capture_hist[pos.get_piece(m.from()) - 1][m.to()][victim];
    }

    [[nodiscard]] int static_eval() const;

    static int lmr_reduction(int depth, int moves_searched);

private:
    std::atomic<bool> stop_flag{false};
    std::atomic<bool> ponder_flag{false};
    std::atomic<bool> ponder_done{false};  // a limit was reached while pondering
    bool aborted = false;
    uint64_t nodes = 0;
    std::atomic<uint64_t> node_count{0};  // nodes, readable from other threads
    int seldepth = 0;
    int root_depth = 0;

    // For time management.
    int root_legal_moves = 0;
    uint64_t best_move_nodes = 0, iter_nodes = 0;

    // Triangular PV table
    Move pv[MAX_PLY + 1][MAX_PLY + 1]{};
    int pv_len[MAX_PLY + 1]{};

    // False, and nothing changed, if m is illegal.
    bool make(Move m, Undo& u);
    void unmake(Move m, const Undo& u);

    int root_search(int depth, int alpha, int beta, Move first, Move& best_out);
    int negamax(int depth, int alpha, int beta, int ply, bool pv_node, Move prev, bool allow_null = true,
                Move excluded = NULL_MOVE);
    int quiescence(int alpha, int beta, int ply, int q_ply, bool pv_node);

    bool should_abort();
    void update_pv(int ply, Move m);
    void score_moves(const MoveList& ml, int scores[], Move tt_move, int ply, Move prev);
    void record_cutoff(Move best, const Move* tried, int tried_count, int depth, int ply, Move prev);
    void record_captures(Move best, const Move* tried, int tried_count, int depth);
    [[nodiscard]] int key_of(Move m) const { return (pos.get_piece(m.from()) - 1) * 64 + m.to(); }
    // Start of the continuation row for the move `back` plies ago, or -1.
    [[nodiscard]] int cont_base(int ply, int back) const {
        return ply >= back && move_key[ply - back] >= 0 ? move_key[ply - back] * CONT_SIZE : -1;
    }
    void publish(int depth, int score, Move best);
    [[nodiscard]] bool time_to_stop(int depth, int score, int score_drop, int iter_ms,
                                    bool fail_low, int stability, int mate_streak) const;
};

} // namespace ce
