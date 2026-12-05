#include "search.h"
#include <algorithm>

namespace ce {

int Search::elapsed_ms() const {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start_time).count());
}

bool Search::should_abort() {
    if (aborted) return true;
    // Always finish depth 1, so there is a move to play.
    if (!min_depth_done) return false;
    if (stop_requested()
        || (node_limit && nodes >= node_limit)
        || ((nodes & 1023) == 0 && elapsed_ms() >= hard_time))
        aborted = true;
    return aborted;
}

bool Search::make(Move m, Undo& u) {
    u = pos.make_move(m);
    if (pos.in_check(opposite(pos.side_to_move))) {
        pos.unmake_move(m, u);
        return false;
    }
    pos.record_hash();
    return true;
}

void Search::unmake(Move m, const Undo& u) {
    pos.pop_hash();
    pos.unmake_move(m, u);
}

void Search::update_pv(int ply, Move m) {
    pv[ply][0] = m;
    const int n = std::min(pv_len[ply + 1], MAX_PLY - 1);
    std::copy_n(pv[ply + 1], n, pv[ply] + 1);
    pv_len[ply] = n + 1;
}

void Search::publish(int depth, int score, Move best) {
    result.depth = depth;
    result.score = score;
    result.best_move = best;
    result.seldepth = seldepth;
    result.nodes = nodes;
    result.pv.assign(pv[0], pv[0] + pv_len[0]);
    if (on_iteration) on_iteration(result);
}

SearchResult Search::search(int depth, int soft_ms, int hard_ms) {
    start_time = std::chrono::steady_clock::now();
    hard_time = hard_ms;
    aborted = false;
    min_depth_done = false;
    nodes = 0;
    pv_len[0] = 0;

    result = SearchResult{};
    MoveList legal;
    MoveGen::generate_legal(pos, legal);
    if (legal.size() == 0) {
        result.score = pos.in_check() ? -MATE : 0;
        return result;
    }
    result.best_move = legal[0];

    for (int d = 1; d <= std::min(depth, MAX_PLY); d++) {
        Move best;
        const int score = root_search(d, -INFINITE, INFINITE, result.best_move, best);
        if (aborted) {
            // The old best move goes first, so this one beat it.
            if (!best.is_null()) result.best_move = best;
            break;
        }
        min_depth_done = true;
        publish(d, score, best);
        if (elapsed_ms() >= soft_ms) break;
    }

    result.nodes = nodes;
    return result;
}

int Search::root_search(int depth, int alpha, int beta, Move first, Move& best_out) {
    seldepth = 0;
    pv_len[0] = 0;
    best_out = NULL_MOVE;

    MoveList ml;
    MoveGen::generate(pos, ml);
    for (int i = 0; i < ml.size(); i++)
        if (ml[i] == first) { std::swap(ml[0], ml[i]); break; }

    int best_score = -INFINITE;
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml[i];
        Undo u;
        if (!make(m, u)) continue;
        const int score = -negamax(depth - 1, -beta, -alpha, 1);
        unmake(m, u);
        if (aborted) break;

        best_score = std::max(best_score, score);
        if (score > alpha) {
            alpha = score;
            best_out = m;
            update_pv(0, m);
            if (score >= beta) break;
        }
    }
    return best_score;
}

int Search::negamax(int depth, int alpha, int beta, int ply) {
    pv_len[ply] = 0;
    if (should_abort()) return 0;
    nodes++;
    seldepth = std::max(seldepth, ply + 1);

    if (pos.is_repetition() || pos.is_insufficient_material()) return 0;
    const bool in_check = pos.in_check();
    // Checkmate on the 100th halfmove still wins.
    if (pos.halfmove >= 100 && (!in_check || MoveGen::has_legal_move(pos))) return 0;

    if (in_check) depth++;  // check extension
    if (depth <= 0 || ply >= MAX_PLY) return Evaluator::evaluate(pos);

    MoveList ml;
    MoveGen::generate(pos, ml);
    int best_score = -INFINITE, moves = 0;
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml[i];
        Undo u;
        if (!make(m, u)) continue;
        moves++;
        const int score = -negamax(depth - 1, -beta, -alpha, ply + 1);
        unmake(m, u);
        if (aborted) return 0;

        if (score > best_score) best_score = score;
        if (score > alpha) {
            alpha = score;
            update_pv(ply, m);
            if (score >= beta) break;
        }
    }
    if (moves == 0) return in_check ? -(MATE - ply) : 0;
    return best_score;
}

} // namespace ce
