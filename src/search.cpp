#include "search.h"
#include "see.h"
#include <algorithm>
#include <cstring>

namespace ce {

namespace {

constexpr bool is_quiet(Move m) { return !m.is_tactical() && !m.is_promo(); }

// History fits between the countermove and bad captures.
constexpr int ORDER_TT = 10'000'000;
constexpr int ORDER_PROMO = 2'000'000;
constexpr int ORDER_CAPTURE = 1'000'000;
constexpr int ORDER_KILLER_1 = 900'000;
constexpr int ORDER_KILLER_2 = 800'000;
constexpr int ORDER_COUNTER = 700'000;
constexpr int ORDER_BAD = -1'000'000;

int mvv_lva(const Position& pos, Move m) {
    const int victim = m.is_ep() ? PV_PAWN : PV[type_of(pos.get_piece(m.to()))];
    return victim * 16 - type_of(pos.get_piece(m.from()));
}

bool see_not_losing(const Position& pos, Move m) {
    if (m.is_capture()
        && PV[type_of(pos.get_piece(m.to()))] >= PV[type_of(pos.get_piece(m.from()))]) return true;
    return see(pos, m) >= 0;
}

} // namespace

void Search::clear() {
    std::memset(history, 0, sizeof(history));
    for (auto& k : killers) k[0] = k[1] = NULL_MOVE;
    for (auto& row : countermove) for (Move& m : row) m = NULL_MOVE;
}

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
    // Keep half the history. Killers belong to the old tree.
    for (auto& side : history) for (auto& row : side) for (int& h : row) h /= 2;
    for (auto& k : killers) k[0] = k[1] = NULL_MOVE;
    start_time = std::chrono::steady_clock::now();
    hard_time = hard_ms;
    aborted = false;
    min_depth_done = false;
    nodes = 0;
    pv_len[0] = 0;
    tt.new_search();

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
    int scores[256];
    score_moves(ml, scores, first, 0, NULL_MOVE);

    const int orig_alpha = alpha;
    int best_score = -INFINITE;
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml.pick(i, scores);
        Undo u;
        if (!make(m, u)) continue;
        const int score = -negamax(depth - 1, -beta, -alpha, 1, m);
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
    if (aborted) return best_score;

    const uint8_t bound = best_score >= beta ? TT_LOWER : best_score > orig_alpha ? TT_EXACT : TT_UPPER;
    tt.store(pos.zobrist_hash, best_out, TranspositionTable::score_to_tt(best_score, 0), depth, bound);
    return best_score;
}

int Search::negamax(int depth, int alpha, int beta, int ply, Move prev) {
    pv_len[ply] = 0;
    if (should_abort()) return 0;

    if (pos.is_repetition() || pos.is_insufficient_material()) return 0;
    const bool in_check = pos.in_check();
    // Checkmate on the 100th halfmove still wins.
    if (pos.halfmove >= 100 && (!in_check || MoveGen::has_legal_move(pos))) return 0;

    if (in_check) depth++;  // check extension
    if (depth <= 0) return quiescence(alpha, beta, ply, Q_MAX_PLY);
    if (ply >= MAX_PLY) return Evaluator::evaluate(pos);
    nodes++;
    seldepth = std::max(seldepth, ply + 1);

    // Mate distance pruning
    alpha = std::max(alpha, -(MATE - ply));
    beta = std::min(beta, MATE - ply - 1);
    if (alpha >= beta) return alpha;

    Move tt_move{};
    if (const TTEntry* tte = tt.probe(pos.zobrist_hash)) {
        tt_move = tte->move;
        const int s = TranspositionTable::score_from_tt(tte->score, ply);
        if (tte->depth >= depth
            && (tte->bound() == TT_EXACT || (tte->bound() == TT_LOWER ? s >= beta : s <= alpha)))
            return s;
    }

    MoveList ml;
    MoveGen::generate(pos, ml);
    int scores[256];
    score_moves(ml, scores, tt_move, ply, prev);

    const int orig_alpha = alpha;
    int best_score = -INFINITE, moves = 0, quiet_count = 0;
    Move best{};
    Move quiets[64];
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml.pick(i, scores);
        const bool quiet = is_quiet(m);
        Undo u;
        if (!make(m, u)) continue;
        moves++;
        const int score = -negamax(depth - 1, -beta, -alpha, ply + 1, m);
        unmake(m, u);
        if (aborted) return 0;

        if (score > best_score) best_score = score;
        if (score > alpha) {
            alpha = score;
            best = m;
            update_pv(ply, m);
            if (score >= beta) {
                if (quiet) record_cutoff(m, quiets, quiet_count, depth, ply, prev);
                break;
            }
        }
        if (quiet && quiet_count < 64) quiets[quiet_count++] = m;
    }
    if (moves == 0) return in_check ? -(MATE - ply) : 0;

    const uint8_t bound = best_score >= beta ? TT_LOWER : best_score > orig_alpha ? TT_EXACT : TT_UPPER;
    tt.store(pos.zobrist_hash, best, TranspositionTable::score_to_tt(best_score, ply), depth, bound);
    return best_score;
}

void Search::record_cutoff(Move best, const Move* tried, int tried_count, int depth, int ply, Move prev) {
    if (killers[ply][0] != best) {
        killers[ply][1] = killers[ply][0];
        killers[ply][0] = best;
    }
    if (!prev.is_null()) countermove[prev.from()][prev.to()] = best;

    auto& table = history[pos.side_to_move];
    const int bonus = std::min(16 * depth * depth + 32 * depth, 2000);
    update_history(table[best.from()][best.to()], bonus);
    for (int i = 0; i < tried_count; i++)
        update_history(table[tried[i].from()][tried[i].to()], -bonus);
}

// Captures and promotions, or all moves in check.
int Search::quiescence(int alpha, int beta, int ply, int q_ply) {
    pv_len[ply] = 0;
    if (should_abort()) return 0;
    nodes++;
    seldepth = std::max(seldepth, ply + 1);
    if (pos.is_insufficient_material()) return 0;
    if (ply >= MAX_PLY || q_ply <= 0) return Evaluator::evaluate(pos);

    Move tt_move{};
    if (const TTEntry* tte = tt.probe(pos.zobrist_hash)) {
        tt_move = tte->move;
        const int s = TranspositionTable::score_from_tt(tte->score, ply);
        if (tte->bound() == TT_EXACT || (tte->bound() == TT_LOWER ? s >= beta : s <= alpha))
            return s;
    }

    const bool in_check = pos.in_check();
    const int orig_alpha = alpha;
    int best_score = -INFINITE;
    if (!in_check) {
        best_score = Evaluator::evaluate(pos);
        if (best_score >= beta) return best_score;
        alpha = std::max(alpha, best_score);
    }

    MoveList ml;
    if (in_check) MoveGen::generate(pos, ml);
    else MoveGen::generate_captures(pos, ml);
    int scores[256];
    score_moves(ml, scores, tt_move, ply, NULL_MOVE);

    int moves = 0;
    Move best{};
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml.pick(i, scores);
        if (!in_check) {
            if (m.is_promo() && m.promo() != QUEEN) continue;
            if (!see_not_losing(pos, m)) continue;
        }
        Undo u;
        if (!make(m, u)) continue;
        moves++;
        const int score = -quiescence(-beta, -alpha, ply + 1, q_ply - 1);
        unmake(m, u);
        if (aborted) return 0;

        if (score > best_score) best_score = score;
        if (score > alpha) {
            alpha = score;
            best = m;
            if (score >= beta) break;
        }
    }
    if (in_check && moves == 0) return -(MATE - ply);

    const uint8_t bound = best_score >= beta ? TT_LOWER : best_score > orig_alpha ? TT_EXACT : TT_UPPER;
    tt.store(pos.zobrist_hash, best, TranspositionTable::score_to_tt(best_score, ply), 0, bound);
    return best_score;
}

void Search::score_moves(const MoveList& ml, int scores[], Move tt_move, int ply, Move prev) const {
    const auto& hist = history[pos.side_to_move];
    const Move counter = prev.is_null() ? NULL_MOVE : countermove[prev.from()][prev.to()];
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml[i];
        if (m == tt_move) scores[i] = ORDER_TT;
        else if (m.is_promo())
            scores[i] = m.promo() == QUEEN && see(pos, m) >= 0 ? ORDER_PROMO : ORDER_BAD + PV[m.promo()];
        else if (m.is_tactical())
            scores[i] = (see_not_losing(pos, m) ? ORDER_CAPTURE : ORDER_BAD) + mvv_lva(pos, m);
        else if (m == killers[ply][0]) scores[i] = ORDER_KILLER_1;
        else if (m == killers[ply][1]) scores[i] = ORDER_KILLER_2;
        else if (m == counter) scores[i] = ORDER_COUNTER;
        else scores[i] = hist[m.from()][m.to()];
    }
}

} // namespace ce
