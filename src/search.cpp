#include "search.h"
#include "see.h"
#include "syzygy.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace ce {

namespace {

constexpr int MATE_BOUND = TranspositionTable::MATE_BOUND;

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
    std::fill(cont_hist.begin(), cont_hist.end(), 0);
    std::memset(capture_hist, 0, sizeof(capture_hist));
    for (int& e : eval_stack) e = NO_EVAL;
}

int Search::quiet_history(Move m, int ply) const {
    int h = history[pos.side_to_move][m.from()][m.to()];
    const int key = key_of(m);
    for (int back = 1; back <= 2; back++)
        if (const int b = cont_base(ply, back); b >= 0) h += cont_hist[b + key];
    return h;
}

int Search::static_eval() const {
    const int v = nnue_active() ? nnue.evaluate(pos.side_to_move) : Evaluator::evaluate(pos);
    return std::clamp(v, -EVAL_CLAMP, EVAL_CLAMP);
}

int Search::lmr_reduction(int depth, int moves_searched) {
    static const auto table = [] {
        std::array<std::array<int8_t, 64>, 64> t{};
        for (int d = 1; d < 64; d++)
            for (int n = 1; n < 64; n++)
                t[d][n] = static_cast<int8_t>(0.75 + std::log(d) * std::log(n) / 2.25);
        return t;
    }();
    return table[std::min(depth, 63)][std::min(moves_searched, 63)];
}

bool Search::should_abort() {
    node_count.store(nodes, std::memory_order_relaxed);
    if (aborted) return true;
    // Always finish depth 1, so there is a move to play.
    if (!tm.min_depth_done) return false;
    const bool limit_hit = (node_limit && nodes >= node_limit)
                           || ((nodes & tm.poll_mask) == 0 && tm.should_abort());
    if (stop_requested() || (limit_hit && !pondering())) aborted = true;
    return aborted;
}

bool Search::make(Move m, Undo& u) {
    u = pos.make_move(m);
    if (pos.in_check(opposite(pos.side_to_move))) {
        pos.unmake_move(m, u);
        return false;
    }
    pos.record_hash();
    if (nnue_active()) nnue.push(pos, m, u.captured);
    return true;
}

void Search::unmake(Move m, const Undo& u) {
    if (nnue_active()) nnue.pop();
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

SearchResult Search::search(int depth, int soft_ms, int hard_ms, int move_overhead, bool timer_started) {
    // Keep half the history. Killers belong to the old tree.
    for (auto& side : history) for (auto& row : side) for (int& h : row) h /= 2;
    for (int16_t& h : cont_hist) h /= 2;
    for (auto& piece : capture_hist) for (auto& sq : piece) for (int& h : sq) h /= 2;
    for (auto& k : killers) k[0] = k[1] = NULL_MOVE;
    aborted = false;
    nodes = 0;
    pv_len[0] = 0;

    tm.soft_time = soft_ms;
    tm.hard_time = hard_ms;
    tm.move_overhead = move_overhead;
    tm.poll_mask = hard_ms <= 100 ? 255 : 1023;
    tm.min_depth_done = false;
    if (!timer_started) tm.start();

    if (nnue_active()) nnue.refresh(pos);
    result = SearchResult{};
    MoveList legal;
    MoveGen::generate_legal(pos, legal);
    if (legal.size() == 0) {
        result.score = pos.in_check() ? -MATE : 0;
        return result;
    }
    result.best_move = legal[0];

    int stability = 0, mate_streak = 0;

    for (int d = 1; d <= std::min(depth, MAX_PLY); d++) {
        const int iter_start_ms = tm.elapsed_ms();
        const int prev_score = result.score;
        const Move prev_best = result.best_move;

        // Aspiration windows: 20, 40, 80, then open on the side that failed.
        constexpr int WINDOW = 20, WINDOW_MAX = 80;
        const bool bounded = d >= 4 && std::abs(prev_score) < MATE_BOUND;
        int lo = bounded ? WINDOW : INFINITE, hi = lo;
        int score;
        Move best;
        bool fail_low = false;
        while (true) {
            const int alpha = lo > WINDOW_MAX ? -INFINITE : prev_score - lo;
            const int beta = hi > WINDOW_MAX ? INFINITE : prev_score + hi;
            score = root_search(d, alpha, beta, prev_best, best);
            if (aborted) {
                // The old best move goes first, so this one beat it. Report
                // it, so the last PV starts with the move played.
                if (!best.is_null() && score > alpha && best != result.best_move) publish(d, score, best);
                break;
            }
            if (score <= alpha) { fail_low = true; lo *= 2; }
            else if (score >= beta) hi *= 2;
            else break;
        }
        if (aborted) break;
        tm.set_min_depth_done(true);

        const bool same_move = d > 1 && best == prev_best;
        stability = same_move ? stability + 1 : 0;
        mate_streak = same_move && std::abs(score) >= MATE_BOUND ? mate_streak + 1 : 0;
        publish(d, score, best);

        const int drop = d > 1 ? prev_score - score : 0;
        if (time_to_stop(d, score, drop, tm.elapsed_ms() - iter_start_ms, fail_low, stability, mate_streak)) {
            ponder_done = true;
            if (!pondering()) break;
        }
    }

    result.nodes = nodes;
    node_count.store(nodes, std::memory_order_relaxed);
    return result;
}

bool Search::time_to_stop(int depth, int score, int score_drop, int iter_ms,
                          bool fail_low, int stability, int mate_streak) const {
    if (soft_node_limit && nodes >= soft_node_limit) return true;
    if (!tm.timed_game) return tm.should_stop(nodes);

    // Forced move: bank the time.
    if (root_legal_moves == 1 && (depth >= 4 || tm.hard_time <= 25)) return true;

    // Mate found and confirmed.
    if (std::abs(score) >= MATE_BOUND) {
        const int plies = MATE - std::abs(score);
        if (plies <= 2 || (mate_streak >= 2 && depth >= plies + 2)) return true;
    }

    // Spend more when the search is in trouble, less when it is settled.
    double factor = 1.0;
    if (depth >= 4) {
        if (fail_low)              factor *= 1.45;
        if (score_drop >= 40)      factor *= 1.35;
        else if (score_drop >= 18) factor *= 1.18;
        if (depth >= 5 && stability == 0 && !fail_low) factor *= 1.25;
        if (!fail_low && score_drop < 12) {
            const double share = iter_nodes ? static_cast<double>(best_move_nodes) / static_cast<double>(iter_nodes) : 0;
            if (stability >= 4 && share >= 0.72)      factor *= 0.60;
            else if (stability >= 3 && share >= 0.58) factor *= 0.72;
            else if (stability >= 2 && share >= 0.65) factor *= 0.82;
        }
        factor = std::clamp(factor, 0.50, 1.85);
    }
    const int soft = std::clamp(static_cast<int>(tm.soft_time * factor), 1, std::max(tm.hard_time, 1));
    return tm.should_stop_iteration(soft, iter_ms, stability, fail_low || score_drop >= 15);
}

// best_out stays null on a fail low.
int Search::root_search(int depth, int alpha, int beta, Move first, Move& best_out) {
    root_depth = depth;
    seldepth = 0;
    pv_len[0] = 0;
    best_out = NULL_MOVE;
    best_move_nodes = 0;
    const uint64_t start_nodes = nodes;
    const bool in_check = pos.in_check();
    eval_stack[0] = in_check ? NO_EVAL : static_eval();

    MoveList ml;
    MoveGen::generate(pos, ml);
    int scores[256];
    score_moves(ml, scores, first, 0, NULL_MOVE);

    const int orig_alpha = alpha;
    int best_score = -INFINITE, moves = 0;
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml.pick(i, scores);
        move_key[0] = key_of(m);
        Undo u;
        if (!make(m, u)) continue;
        moves++;

        const uint64_t before = nodes;
        int score;
        if (moves == 1) {
            score = -negamax(depth - 1, -beta, -alpha, 1, true, m);
        } else {
            int r = 0;
            if (depth >= 3 && moves > 4 && is_quiet(m) && !in_check && !pos.in_check())
                r = std::clamp(lmr_reduction(depth, moves - 1) - 1, 0, depth - 2);
            score = -negamax(depth - 1 - r, -alpha - 1, -alpha, 1, false, m);
            if (r && score > alpha) score = -negamax(depth - 1, -alpha - 1, -alpha, 1, false, m);
            if (score > alpha && score < beta) score = -negamax(depth - 1, -beta, -alpha, 1, true, m);
        }
        unmake(m, u);
        if (aborted) break;

        best_score = std::max(best_score, score);
        if (score > alpha) {
            alpha = score;
            best_out = m;
            best_move_nodes = nodes - before;
            update_pv(0, m);
            if (score >= beta) break;
        }
    }
    root_legal_moves = moves;
    iter_nodes = nodes - start_nodes;
    if (aborted) return best_score;

    const uint8_t bound = best_score >= beta ? TT_LOWER : best_score > orig_alpha ? TT_EXACT : TT_UPPER;
    tt.store(pos.zobrist_hash, best_out, TranspositionTable::score_to_tt(best_score, 0), depth, bound);
    return best_score;
}

// prev is the move that led here, null after a null move. excluded is the TT
// move during a singular search.
int Search::negamax(int depth, int alpha, int beta, int ply, bool pv_node, Move prev, bool allow_null,
                    Move excluded) {
    pv_len[ply] = 0;
    if (should_abort()) return 0;

    if (pos.is_repetition() || pos.is_insufficient_material()) return 0;
    const bool in_check = pos.in_check();
    // Checkmate on the 100th halfmove still wins.
    if (pos.halfmove >= 100 && (!in_check || MoveGen::has_legal_move(pos))) return 0;

    if (depth <= 0) return quiescence(alpha, beta, ply, Q_MAX_PLY, pv_node);
    if (ply >= MAX_PLY) return static_eval();
    nodes++;
    if (pv_node) seldepth = std::max(seldepth, ply + 1);

    // Mate distance pruning
    alpha = std::max(alpha, -(MATE - ply));
    beta = std::min(beta, MATE - ply - 1);
    if (alpha >= beta) return alpha;

    if (in_check) depth++;  // check extension

    Move tt_move{};
    int tt_score = 0, tt_depth = 0;
    const TTEntry* tte = excluded.is_null() ? tt.probe(pos.zobrist_hash) : nullptr;
    uint8_t tt_bound = TT_EXACT;
    if (tte) {
        tt_move = tte->move;
        tt_score = TranspositionTable::score_from_tt(tte->score, ply);
        tt_depth = tte->depth;
        tt_bound = tte->bound();
        if (!pv_node && tte->depth >= depth
            && (tt_bound == TT_EXACT || (tt_bound == TT_LOWER ? tt_score >= beta : tt_score <= alpha)))
            return tt_score;
    }

    // Tablebases. Cursed wins and blessed losses count as draws. Without a
    // cutoff the result still bounds the score.
    int tb_floor = -INFINITE, tb_cap = INFINITE;
    if (excluded.is_null() && pos.halfmove == 0 && syzygy::largest()) {
        const int wdl = syzygy::probe_wdl(pos);
        if (wdl != syzygy::FAILED) {
            const int s = wdl == syzygy::WIN ? TB_WIN - ply : wdl == syzygy::LOSS ? -TB_WIN + ply : 0;
            const uint8_t b = s > 0 ? TT_LOWER : s < 0 ? TT_UPPER : TT_EXACT;
            if (b == TT_EXACT || (b == TT_LOWER ? s >= beta : s <= alpha)) {
                tt.store(pos.zobrist_hash, NULL_MOVE, TranspositionTable::score_to_tt(s, ply), depth + 6, b);
                return s;
            }
            (b == TT_LOWER ? tb_floor : tb_cap) = s;
        }
    }

    // Stored at PV nodes too, or the improving check reads stale values.
    const int raw_eval = in_check ? NO_EVAL : static_eval();
    eval_stack[ply] = raw_eval;
    const bool improving = !in_check && ply >= 2
        && (eval_stack[ply - 2] == NO_EVAL || raw_eval > eval_stack[ply - 2]);
    // Use the TT score when its bound allows.
    int eval = raw_eval;
    if (tte && !in_check && std::abs(tt_score) < MATE_BOUND
        && (tt_bound == TT_EXACT || (tt_bound == TT_LOWER ? tt_score > eval : tt_score < eval)))
        eval = tt_score;

    if (!pv_node && !in_check && excluded.is_null() && std::abs(beta) < MATE_BOUND) {
        // Reverse futility pruning
        if (depth <= 6 && eval - RFP_MARGIN * (depth - improving) >= beta) return eval;

        // Razoring
        if (depth <= 2 && eval + RAZOR_MARGIN * depth <= alpha)
            return quiescence(alpha, beta, ply, Q_MAX_PLY, pv_node);

        // Null move pruning, not in pawn endings.
        if (allow_null && depth >= 3 && eval >= beta && pos.non_pawn_pieces(pos.side_to_move)) {
            const int r = 3 + depth / 4 + std::min((eval - beta) / 200, 3);
            move_key[ply] = -1;
            const Undo u = pos.make_null();
            pos.record_barrier();
            const int score = -negamax(depth - 1 - r, -beta, -beta + 1, ply + 1, false, NULL_MOVE, false);
            pos.pop_hash();
            pos.unmake_null(u);
            if (aborted) return 0;
            if (score >= beta) return score >= MATE_BOUND ? beta : score;
        }
    }

    // Internal iterative reduction
    if (depth >= 5 && tt_move.is_null() && !in_check && excluded.is_null()) depth--;

    MoveList ml;
    MoveGen::generate(pos, ml);
    int scores[256];
    score_moves(ml, scores, tt_move, ply, prev);

    const int orig_alpha = alpha;
    int best_score = -INFINITE, moves = 0, quiet_count = 0;
    Move best{};
    Move quiets[64], captures[32];
    int capture_count = 0;
    bool skip_quiets = false;

    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml.pick(i, scores);
        if (m == excluded) continue;
        const bool quiet = is_quiet(m);
        const int hist = quiet ? quiet_history(m, ply) : 0;

        // Shallow pruning, once we are not getting mated.
        if (!pv_node && !in_check && best_score > -MATE_BOUND) {
            if (quiet) {
                if (skip_quiets) continue;
                // Late move pruning
                if (depth <= 6 && moves >= (3 + depth * depth) / (improving ? 1 : 2)) {
                    skip_quiets = true;
                    continue;
                }
            } else if (depth <= 6 && scores[i] < ORDER_BAD / 2 && see(pos, m) < -90 * depth) {
                continue;
            }
        }

        // Singular extension: extend the TT move if nothing else comes close.
        int extension = 0;
        if (m == tt_move && depth >= 8 && excluded.is_null() && ply < 2 * root_depth
            && tt_depth >= depth - 3 && tt_bound != TT_UPPER && std::abs(tt_score) < MATE_BOUND) {
            const int s_beta = tt_score - 2 * depth;
            const int s = negamax((depth - 1) / 2, s_beta - 1, s_beta, ply, false, prev, false, m);
            if (aborted) return 0;
            if (s < s_beta) extension = 1;
            else if (s_beta >= beta) return s_beta;  // multi-cut
        }
        const int new_depth = depth - 1 + extension;

        move_key[ply] = key_of(m);
        Undo u;
        if (!make(m, u)) continue;
        moves++;
        const bool gives_check = pos.in_check();

        // Futility pruning. The margin goes into best_score to keep the
        // stored bound valid.
        if (quiet && !gives_check && !pv_node && !in_check && moves > 1 && depth <= 6
            && best_score > -MATE_BOUND && raw_eval + 100 + 70 * depth <= alpha) {
            best_score = std::max(best_score, raw_eval + 100 + 70 * depth);
            unmake(m, u);
            continue;
        }

        int score;
        if (moves == 1) {
            score = -negamax(new_depth, -beta, -alpha, ply + 1, pv_node, m);
        } else {
            int r = 0;
            if (depth >= 3 && moves > (pv_node ? 4 : 2) && quiet && !in_check) {
                r = lmr_reduction(depth, quiet_count + 1) + !improving - pv_node - gives_check
                  - hist / 8000;
                r = std::clamp(r, 0, depth - 2);
            }
            score = -negamax(new_depth - r, -alpha - 1, -alpha, ply + 1, false, m);
            if (r && score > alpha) score = -negamax(new_depth, -alpha - 1, -alpha, ply + 1, false, m);
            if (pv_node && score > alpha && score < beta)
                score = -negamax(new_depth, -beta, -alpha, ply + 1, true, m);
        }
        unmake(m, u);
        if (aborted) return 0;

        if (score > best_score) best_score = score;
        if (score > alpha) {
            alpha = score;
            best = m;
            if (pv_node) update_pv(ply, m);
            if (score >= beta) {
                if (quiet) record_cutoff(m, quiets, quiet_count, depth, ply, prev);
                record_captures(m, captures, capture_count, depth);
                break;
            }
        }
        if (quiet && quiet_count < 64) quiets[quiet_count++] = m;
        else if (m.is_tactical() && !m.is_promo() && capture_count < 32) captures[capture_count++] = m;
    }

    if (moves == 0) return !excluded.is_null() ? alpha : in_check ? -(MATE - ply) : 0;
    best_score = std::clamp(best_score, tb_floor, tb_cap);

    if (excluded.is_null()) {
        const uint8_t bound = best_score >= beta ? TT_LOWER : best_score > orig_alpha ? TT_EXACT : TT_UPPER;
        tt.store(pos.zobrist_hash, best, TranspositionTable::score_to_tt(best_score, ply), depth, bound);
    }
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
    auto update = [&](Move m, int b) {
        update_history(table[m.from()][m.to()], b);
        for (int back = 1; back <= 2; back++)
            if (const int base = cont_base(ply, back); base >= 0)
                update_history(cont_hist[base + key_of(m)], b);
    };
    update(best, bonus);
    for (int i = 0; i < tried_count; i++) update(tried[i], -bonus);
}

void Search::record_captures(Move best, const Move* tried, int tried_count, int depth) {
    const int bonus = std::min(16 * depth * depth + 32 * depth, 2000);
    if (best.is_tactical() && !best.is_promo()) update_history(capture_history(best), bonus);
    for (int i = 0; i < tried_count; i++) update_history(capture_history(tried[i]), -bonus);
}

// Captures and promotions, or all moves in check.
int Search::quiescence(int alpha, int beta, int ply, int q_ply, bool pv_node) {
    pv_len[ply] = 0;
    if (should_abort()) return 0;
    nodes++;
    if (pv_node) seldepth = std::max(seldepth, ply + 1);
    if (pos.is_insufficient_material()) return 0;
    if (ply >= MAX_PLY || q_ply <= 0) return static_eval();

    Move tt_move{};
    if (const TTEntry* tte = tt.probe(pos.zobrist_hash)) {
        tt_move = tte->move;
        const int s = TranspositionTable::score_from_tt(tte->score, ply);
        if (!pv_node && (tte->bound() == TT_EXACT || (tte->bound() == TT_LOWER ? s >= beta : s <= alpha)))
            return s;
    }

    const bool in_check = pos.in_check();
    const int orig_alpha = alpha;
    int best_score = -INFINITE, stand_pat = NO_EVAL;
    if (!in_check) {
        best_score = stand_pat = static_eval();
        if (stand_pat >= beta) return stand_pat;
        alpha = std::max(alpha, stand_pat);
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
            // Delta pruning
            if (!m.is_promo()) {
                const int victim = m.is_ep() ? PV_PAWN : PV[type_of(pos.get_piece(m.to()))];
                const int ceiling = stand_pat + victim + 200;
                if (ceiling <= alpha) {
                    best_score = std::max(best_score, ceiling);
                    continue;
                }
            }
            if (!see_not_losing(pos, m)) continue;
        }
        move_key[ply] = key_of(m);
        Undo u;
        if (!make(m, u)) continue;
        moves++;
        const int score = -quiescence(-beta, -alpha, ply + 1, q_ply - 1, pv_node && moves == 1);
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

void Search::score_moves(const MoveList& ml, int scores[], Move tt_move, int ply, Move prev) {
    const Move counter = prev.is_null() ? NULL_MOVE : countermove[prev.from()][prev.to()];
    for (int i = 0; i < ml.size(); i++) {
        const Move m = ml[i];
        if (m == tt_move) scores[i] = ORDER_TT;
        else if (m.is_promo())
            scores[i] = m.promo() == QUEEN && see(pos, m) >= 0 ? ORDER_PROMO : ORDER_BAD + PV[m.promo()];
        else if (m.is_tactical())
            scores[i] = (see_not_losing(pos, m) ? ORDER_CAPTURE : ORDER_BAD) + mvv_lva(pos, m)
                      + capture_history(m) / 8;
        else if (m == killers[ply][0]) scores[i] = ORDER_KILLER_1;
        else if (m == killers[ply][1]) scores[i] = ORDER_KILLER_2;
        else if (m == counter) scores[i] = ORDER_COUNTER;
        else scores[i] = quiet_history(m, ply);
    }
}

} // namespace ce
