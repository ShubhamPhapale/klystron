#include "timeman.h"
#include "movegen.h"
#include <algorithm>

namespace ce {

void TimeManager::calculate(int wtime, int btime, int winc, int binc, int moves_to_go, int stm,
                      int& soft, int& hard, int move_overhead,
                      int non_pawn_mat, int ply_num) {
    int our_time = (stm == WHITE) ? wtime : btime;
    int our_inc  = (stm == WHITE) ? winc : binc;
    int opp_time = (stm == WHITE) ? btime : wtime;

    int margin = (move_overhead < 0) ? 0 : move_overhead;
    int avail = our_time - margin;
    if (avail <= 10) {
        hard = (avail > 1) ? avail : 1;
        soft = (hard < 3) ? hard : 3;
        return;
    }

    // How many moves the remaining time has to last.
    double horizon;
    if (moves_to_go > 0) {
        horizon = (double)moves_to_go;
    } else {
        int clamped_ply = (ply_num < 0) ? 0 : (ply_num > 56 ? 56 : ply_num);
        int est = 36 - clamped_ply / 4;  // 36 in opening -> 22 late
        if (non_pawn_mat >= 0 && non_pawn_mat < 1300) est -= 4;
        if (est < 18) est = 18;
        horizon = (double)est;
    }

    // Keep a little back for the endgame.
    int reserve;
    if (moves_to_go == 1) {
        reserve = std::min(30, avail / 15);
    } else if (our_inc > 0) {
        reserve = std::min(50, avail / 20);
    } else {
        reserve = std::min(250, avail / 12);
    }

    double usable = (double)(avail - reserve);
    if (usable < 10.0) usable = 10.0;

    double base = usable / horizon + (moves_to_go == 1 ? 0.0 : (double)our_inc * 0.75);

    // Spend a bit more when ahead on the clock.
    double opp_scale = 1.0;
    if (opp_time > 20 && our_time > 20) {
        double ratio = (double)our_time / (opp_time + 20.0);
        if (ratio > 1.15) {
            opp_scale = 1.0 + 0.25 * (ratio - 1.15);
            if (opp_scale > 1.25) opp_scale = 1.25;
        }
    }

    int soft_val, hard_val;
    if (moves_to_go == 1) {
        soft_val = (int)(avail * 0.55);
        hard_val = (int)(avail * 0.80);
    } else {
        soft_val = (int)(base * opp_scale);
        hard_val = std::max((soft_val * 5) / 2, soft_val + 30);
    }

    if (soft_val < 3) soft_val = 3;
    if (hard_val < soft_val + 15) hard_val = soft_val + 15;

    int max_soft = (our_inc > 0 || moves_to_go == 1) ? (int)(avail * 0.58) : (int)(avail * 0.36);
    int max_hard = (our_inc > 0 || moves_to_go == 1) ? (int)(avail * 0.80) : (int)(avail * 0.55);
    if (max_soft < 1) max_soft = 1;
    if (max_hard < 1) max_hard = 1;

    if (soft_val > max_soft) soft_val = max_soft;
    if (hard_val > max_hard) hard_val = max_hard;
    if (hard_val > avail) hard_val = avail;
    if (soft_val > hard_val) soft_val = hard_val;
    if (soft_val < 1) soft_val = 1;
    if (hard_val < 1) hard_val = 1;

    soft = soft_val;
    hard = hard_val;
}

double TimeManager::position_stretch(const Position& pos) {
    Position p = pos;
    MoveList ml;
    MoveGen::generate_legal(p, ml);
    int legal = ml.size(), caps = 0, checks = 0;
    for (int i = 0; i < legal; i++) {
        if (!ml[i].is_tactical() && !ml[i].is_promo()) continue;
        caps++;
        Undo u = p.make_move(ml[i]);
        if (p.in_check()) checks++;
        p.unmake_move(ml[i], u);
    }
    int mw = 0, mb = 0;
    for (int pt = PAWN; pt < KING; pt++) {
        mw += popcount(pos.bb[make_piece(WHITE, (PieceType)pt)]) * PV[pt];
        mb += popcount(pos.bb[make_piece(BLACK, (PieceType)pt)]) * PV[pt];
    }
    int imb = (mw > mb) ? (mw - mb) : (mb - mw);
    double f = 0.92;
    if (legal >= 30) f += 0.06;
    f += std::min(0.18, 0.025 * caps);
    f += std::min(0.16, 0.05 * checks);
    if (pos.in_check()) f += 0.15;
    if (imb >= 150 && imb <= 450) f += 0.08;
    else if (imb >= 900)          f -= 0.12;
    if (f < 0.85) f = 0.85;
    if (f > 1.38) f = 1.38;
    return f;
}

} // namespace ce
