#include "attacks.h"
#include "board.h"
#include "movegen.h"
#include "eval.h"
#include "search.h"
#include "nnue.h"
#include "see.h"
#include "uci.h"
#include <iostream>
#include <string>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <random>
#include <vector>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <thread>

using namespace ce;

static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) void name()
#define RUN_TEST(name) do { \
    std::cout << "  " #name "... "; \
    try { name(); std::cout << "PASS\n"; tests_passed++; } \
    catch (const std::exception& e) { std::cout << "FAIL: " << e.what() << "\n"; tests_failed++; } \
    catch (...) { std::cout << "FAIL (unknown)\n"; tests_failed++; } \
} while(0)

#define ASSERT_EQ(a, b) do { \
    auto _a = (a); auto _b = (b); \
    if (!(_a == _b)) { \
        std::ostringstream _oss; \
        _oss << "ASSERT_EQ failed: " << #a << " != " << #b; \
        throw std::runtime_error(_oss.str()); \
    } \
} while(0)

#define ASSERT_FALSE(x) do { \
    if (x) { \
        std::ostringstream _oss; \
        _oss << "ASSERT_FALSE failed: " << #x; \
        throw std::runtime_error(_oss.str()); \
    } \
} while(0)
#define ASSERT_TRUE(x) do { \
    if (!(x)) { \
        std::string msg = std::string("ASSERT_TRUE failed: ") + #x; \
        throw std::runtime_error(msg); \
    } \
} while(0)

// ===== Board Tests =====

TEST(test_fen_parse_startpos) {
    Position pos;
    bool ok = pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    ASSERT_TRUE(ok);
    ASSERT_EQ(pos.side_to_move, WHITE);
    ASSERT_EQ(pos.castling, ALL_CASTLE);
    ASSERT_EQ(pos.get_piece(SQ_E1), WHITE_KING);
    ASSERT_EQ(pos.get_piece(SQ_E8), BLACK_KING);
    ASSERT_EQ(pos.get_piece(SQ_A1), WHITE_ROOK);
    ASSERT_EQ(pos.get_piece(SQ_H8), BLACK_ROOK);
    ASSERT_EQ(pos.get_piece(SQ_E2), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_E7), BLACK_PAWN);
}

TEST(test_fen_roundtrip) {
    const char* fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 1 2",
        "rnbqk2r/pppppppp/5n2/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1",
        "4k3/8/8/8/8/8/8/4K2R w - - 0 1",
    };
    for (auto fen : fens) {
        Position pos;
        pos.set_fen(fen);
        std::string out = pos.to_fen();
        ASSERT_EQ(out, std::string(fen));
    }
}

TEST(test_make_unmake) {
    Position pos;
    pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");

    Move m = Move::dbl(SQ_E2, SQ_E4);
    Undo u = pos.make_move(m);
    ASSERT_EQ(pos.get_piece(SQ_E4), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_E2), NONE);
    ASSERT_EQ(pos.side_to_move, BLACK);
    ASSERT_EQ(pos.ep_square, SQ_E3);

    pos.unmake_move(m, u);
    ASSERT_EQ(pos.get_piece(SQ_E2), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_E4), NONE);
    ASSERT_EQ(pos.side_to_move, WHITE);
    ASSERT_EQ(pos.ep_square, NO_SQ);
}

TEST(test_make_unmake_capture) {
    Position pos;
    pos.set_fen("rnbqkbnr/ppp1pppp/8/3p4/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2");

    Move m = Move::capture(SQ_E4, SQ_D5);
    Undo u = pos.make_move(m);
    ASSERT_EQ(pos.get_piece(SQ_D5), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_E4), NONE);
    ASSERT_EQ(u.captured, BLACK_PAWN);

    pos.unmake_move(m, u);
    ASSERT_EQ(pos.get_piece(SQ_E4), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_D5), BLACK_PAWN);
}

TEST(test_castling) {
    Position pos;
    pos.set_fen("r3k2r/pppppppp/8/8/8/8/PPPPPPPP/R3K2R w KQkq - 0 1");

    Move m = Move::castle(SQ_E1, SQ_H1);
    ASSERT_EQ(m.to_uci(), std::string("e1g1"));
    ASSERT_EQ(m.to_uci(true), std::string("e1h1"));
    Undo u = pos.make_move(m);
    ASSERT_EQ(pos.get_piece(SQ_G1), WHITE_KING);
    ASSERT_EQ(pos.get_piece(SQ_F1), WHITE_ROOK);
    ASSERT_EQ(pos.get_piece(SQ_E1), NONE);
    ASSERT_EQ(pos.get_piece(SQ_H1), NONE);

    pos.unmake_move(m, u);
    ASSERT_EQ(pos.get_piece(SQ_E1), WHITE_KING);
    ASSERT_EQ(pos.get_piece(SQ_H1), WHITE_ROOK);
}

TEST(test_promotion) {
    Position pos;
    pos.set_fen("8/P7/8/8/8/8/8/K6k w - - 0 1");

    Move m = Move::promo(SQ_A7, SQ_A8, QUEEN);
    Undo u = pos.make_move(m);
    ASSERT_EQ(pos.get_piece(SQ_A8), WHITE_QUEEN);
    ASSERT_EQ(pos.get_piece(SQ_A7), NONE);

    pos.unmake_move(m, u);
    ASSERT_EQ(pos.get_piece(SQ_A7), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_A8), NONE);
}

TEST(test_en_passant) {
    Position pos;
    pos.set_fen("8/8/8/3pP3/8/8/8/4K2k w - d6 0 1");

    Move m = Move::ep(SQ_E5, SQ_D6);
    Undo u = pos.make_move(m);
    ASSERT_EQ(pos.get_piece(SQ_D6), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_D5), NONE);
    ASSERT_EQ(u.captured, BLACK_PAWN);

    pos.unmake_move(m, u);
    ASSERT_EQ(pos.get_piece(SQ_E5), WHITE_PAWN);
    ASSERT_EQ(pos.get_piece(SQ_D5), BLACK_PAWN);
}

// ===== Move Generation Tests (Perft) =====

TEST(test_perft_startpos) {
    Position pos;
    pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");

    ASSERT_EQ(MoveGen::perft(pos, 1), (uint64_t)20);
    ASSERT_EQ(MoveGen::perft(pos, 2), (uint64_t)400);
    ASSERT_EQ(MoveGen::perft(pos, 3), (uint64_t)8902);
    ASSERT_EQ(MoveGen::perft(pos, 4), (uint64_t)197281);
}

TEST(test_perft_kiwipete) {
    Position pos;
    pos.set_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");

    ASSERT_EQ(MoveGen::perft(pos, 1), (uint64_t)48);
    ASSERT_EQ(MoveGen::perft(pos, 2), (uint64_t)2039);
    ASSERT_EQ(MoveGen::perft(pos, 3), (uint64_t)97862);
}

TEST(test_perft_position3) {
    Position pos;
    pos.set_fen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");

    ASSERT_EQ(MoveGen::perft(pos, 1), (uint64_t)14);
    ASSERT_EQ(MoveGen::perft(pos, 2), (uint64_t)191);
    ASSERT_EQ(MoveGen::perft(pos, 3), (uint64_t)2812);
    ASSERT_EQ(MoveGen::perft(pos, 4), (uint64_t)43238);
}

TEST(test_perft_position4) {
    Position pos;
    pos.set_fen("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1");

    ASSERT_EQ(MoveGen::perft(pos, 1), (uint64_t)6);
    ASSERT_EQ(MoveGen::perft(pos, 2), (uint64_t)264);
    ASSERT_EQ(MoveGen::perft(pos, 3), (uint64_t)9467);
}

// ===== Evaluation Tests =====

TEST(test_eval_material) {
    Position pos;
    pos.set_fen("4k3/8/8/8/8/8/8/4K2Q w - - 0 1");
    int score = Evaluator::evaluate(pos);
    ASSERT_TRUE(score > 500);
}

TEST(test_eval_symmetry) {
    Position pos;
    pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    int score = Evaluator::evaluate(pos);
    ASSERT_TRUE(score > -20 && score < 30);
}

// ===== Search Tests =====

// Qa8#.
TEST(test_search_finds_mate) {
    Position pos;
    pos.set_fen("4k3/8/4K3/8/8/8/8/Q7 w - - 0 1");

    Search search;
    search.set_tt_size(4);
    search.pos = pos;
    SearchResult res = search.search(5, 5000, 5000);

    ASSERT_TRUE(res.score >= MATE_SCORE - 10);
    ASSERT_TRUE(!res.best_move.is_null());
    ASSERT_EQ(res.best_move.to_uci(), "a1a8");
}

TEST(test_search_avoids_checkmate) {
    Position pos;
    pos.set_fen("4k3/8/8/8/8/8/1q6/4K3 w - - 0 1");

    Search search;
    search.set_tt_size(4);
    search.pos = pos;
    SearchResult res = search.search(5, 5000, 5000);

    ASSERT_TRUE(res.score < 0);
    ASSERT_TRUE(!res.best_move.is_null());
}

// ===== Zobrist Tests =====

TEST(test_zobrist_consistency) {
    Position pos1, pos2;
    pos1.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    pos2.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    ASSERT_EQ(pos1.zobrist_hash, pos2.zobrist_hash);
}

TEST(test_zobrist_changes_on_move) {
    Position pos;
    pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    Bitboard h1 = pos.zobrist_hash;

    Move m = Move::dbl(SQ_E2, SQ_E4);
    Undo u = pos.make_move(m);
    ASSERT_TRUE(pos.zobrist_hash != h1);

    pos.unmake_move(m, u);
    ASSERT_EQ(pos.zobrist_hash, h1);
}

// The incremental hash equals one computed from the resulting FEN.
TEST(test_zobrist_incremental_matches_fen) {
    struct Case { const char* fen; Move m; };
    Case cases[] = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", Move::dbl(SQ_E2, SQ_E4)},
        {"rnbqkbnr/ppp1pppp/8/3p4/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2", Move::capture(SQ_E4, SQ_D5)},
        {"rnbqkbnr/pppppppp/8/8/8/5N2/PPPPPPPP/RNBQKB1R b KQkq - 1 1", Move::quiet(SQ_F6, SQ_E4)},
        {"rnbqkbnr/ppp1pppp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3", Move::ep(SQ_E5, SQ_D6)},
    };
    for (auto& c : cases) {
        Position pos;
        ASSERT_TRUE(pos.set_fen(c.fen));
        Undo u = pos.make_move(c.m);
        std::string fen_after = pos.to_fen();
        Position ref;
        ASSERT_TRUE(ref.set_fen(fen_after));
        ASSERT_EQ(pos.zobrist_hash, ref.zobrist_hash);
        pos.unmake_move(c.m, u);
    }
}

// ===== SEE Tests =====

// Rxa2 wins a free pawn.
TEST(test_see_favorable_no_recapture) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("7k/8/8/8/8/8/p7/R2K4 w - - 0 1"));
    Move m = Move::capture(SQ_A1, SQ_A2);
    ASSERT_EQ(see(pos, m), 100);
}

// Rxa2 Rxa2 is even.
TEST(test_see_even_trade) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("r6k/8/8/8/8/8/r7/R2K4 w - - 0 1"));
    Move m = Move::capture(SQ_A1, SQ_A2);
    ASSERT_EQ(see(pos, m), 0);
}

// Rxa2 wins a pawn but loses the rook.
TEST(test_see_unfavorable) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("7k/8/8/r7/8/8/p7/R2K4 w - - 0 1"));
    Move m = Move::capture(SQ_A1, SQ_A2);
    ASSERT_EQ(see(pos, m), -400);
}

// Queen minus pawn.
TEST(test_see_promotion) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("7k/8/8/8/8/8/P7/2K5 w - - 0 1"));
    Move m = Move::promo(SQ_A7, SQ_A8, QUEEN);
    ASSERT_EQ(see(pos, m), 800);
}

TEST(test_see_knight_wins_queen) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("7k/8/8/8/8/q7/2N5/4K3 w - - 0 1"));
    Move m = Move::capture(SQ_C2, SQ_A3);
    ASSERT_EQ(see(pos, m), 900);
}

// c5xb4 is the only recapture, and it can only happen once.
TEST(test_see_occ_mask_pawn) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("8/8/8/2p5/1p6/P7/8/4K2k w - - 0 1"));
    Move m = Move::capture(SQ_A3, SQ_B4);
    ASSERT_EQ(see(pos, m), 0);
}

// The pawn on e5 shuts the rook on e4 out of the exchange.
TEST(test_see_ray_direction) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("4k3/8/4r3/4P3/4r3/8/8/4R1K1 w - - 0 1"));
    Move m = Move::capture(SQ_E1, SQ_E6);
    ASSERT_EQ(see(pos, m), 500);
}

// a8=Q Rxa8 loses a queen for a pawn and a promotion.
TEST(test_see_promo_value) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("5r1k/P7/8/8/8/8/8/4K3 w - - 0 1"));
    Move m = Move::promo(SQ_A7, SQ_A8, QUEEN);
    ASSERT_EQ(see(pos, m), -100);
}

// Black declines Nxd8 because of cxd8=Q, so White just wins the knight.
TEST(test_see_recapture_promotes) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("3n4/2P5/4n3/8/8/8/k7/3QK3 w - - 0 1"));
    ASSERT_EQ(see(pos, Move::capture(SQ_D1, SQ_D8)), 320);
}

// Moving the white pawn from a4 to c3 makes the a5 pawn passed.
TEST(test_eval_black_passed_pawn) {
    Position pos_passed;
    ASSERT_TRUE(pos_passed.set_fen("4k3/8/8/p7/8/2P5/8/3K4 b - - 0 1"));
    int eval_passed = Evaluator::evaluate(pos_passed);
    Position pos_blocked;
    ASSERT_TRUE(pos_blocked.set_fen("4k3/8/8/p7/P7/8/8/2K5 b - - 0 1"));
    int eval_blocked = Evaluator::evaluate(pos_blocked);
    ASSERT_TRUE(eval_passed != eval_blocked);
}

// KB v KB is only a dead draw when the bishops share a color.
TEST(test_board_same_color_bishop) {
    Position pos_same;
    ASSERT_TRUE(pos_same.set_fen("7k/8/5b2/8/8/8/3B4/K7 w - - 0 1"));
    ASSERT_TRUE(pos_same.is_insufficient_material());
    Position pos_opp;
    ASSERT_TRUE(pos_opp.set_fen("7k/8/5b2/8/8/8/2B5/K7 w - - 0 1"));
    ASSERT_TRUE(!pos_opp.is_insufficient_material());
    // Two knights, or a minor each, can still mate.
    for (const char* fen : {"kn6/8/1K6/3N4/8/8/8/8 w - - 0 1", "7k/8/8/8/8/8/3B4/KN6 w - - 0 1",
                            "7k/8/8/8/8/8/8/KNN5 w - - 0 1"}) {
        Position p;
        ASSERT_TRUE(p.set_fen(fen));
        ASSERT_TRUE(!p.is_insufficient_material());
    }
    Position bishops;
    ASSERT_TRUE(bishops.set_fen("7k/8/5b2/8/8/8/3B4/K1B5 w - - 0 1"));
    ASSERT_TRUE(bishops.is_insufficient_material());
}


// Quiescence has to see quiet promotions.
TEST(test_movegen_quiet_promo) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("7k/P7/8/8/8/8/8/4K3 w - - 0 1"));
    MoveList ml;
    MoveGen::generate_captures(pos, ml);
    bool found_promo = false;
    for (int i = 0; i < ml.size(); i++) {
        if (ml[i].is_promo() && ml[i].from() == SQ_A7 && ml[i].to() == SQ_A8) {
            found_promo = true; break;
        }
    }
    ASSERT_TRUE(found_promo);
}

TEST(test_movegen_ep_captures) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("rnbqkbnr/ppp1pppp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 2"));
    MoveList caps;
    MoveGen::generate_captures(pos, caps);
    bool found_ep = false;
    for (int i = 0; i < caps.size(); i++) {
        if (caps[i].is_ep() && caps[i].from() == SQ_E5 && caps[i].to() == SQ_D6) {
            found_ep = true; break;
        }
    }
    ASSERT_TRUE(found_ep);
}

TEST(test_tt_roundtrip) {
    TranspositionTable tt;
    tt.resize(1);  // 1 MB
    Position pos;
    ASSERT_TRUE(pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"));
    Bitboard key = pos.zobrist_hash;
    uint8_t flags[] = { TT_EXACT, TT_LOWER, TT_UPPER };
    for (int f = 0; f < 3; f++) {
        tt.store(key, Move::quiet(SQ_E2, SQ_E4), -150 + f, 12, flags[f]);
        TTEntry* e = tt.probe(key);
        ASSERT_TRUE(e != nullptr);
        ASSERT_EQ(e->key, key);
        ASSERT_EQ(e->flags & 0x03, flags[f]);
        ASSERT_EQ(e->depth, 12);
        ASSERT_EQ(e->score, -150 + f);
    }
    int gen_before = tt.generation;
    tt.new_search();
    ASSERT_EQ(tt.generation, gen_before + 1);
    tt.store(key, Move::quiet(SQ_D2, SQ_D4), 200, 15, TT_LOWER);
    TTEntry* e2 = tt.probe(key);
    ASSERT_TRUE(e2 != nullptr);
    ASSERT_EQ(e2->flags & 0x03, TT_LOWER);
    ASSERT_EQ(e2->depth, 15);
    ASSERT_EQ(e2->score, 200);
}

// En passant is a capture, so it resets the halfmove clock.
TEST(test_apply_moves_ep_halfmove) {
    UCIEngine eng;
    std::istringstream iss("fen rnbqkbnr/ppp1pppp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 3 2 moves e5d6");
    eng.parse_position(iss);
    ASSERT_EQ(eng.pos.halfmove, 0);
    ASSERT_EQ(eng.pos.get_piece(SQ_D6), WHITE_PAWN);
    ASSERT_EQ(eng.pos.get_piece(SQ_D5), NONE);
}

TEST(test_chess960_castling) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("rk4r1/8/8/8/8/8/8/RK4R1 w AGag - 0 1"));
    ASSERT_EQ(pos.to_fen(), std::string("rk4r1/8/8/8/8/8/8/RK4R1 w GAga - 0 1"));
    const std::string before = pos.to_fen();
    const Bitboard hash = pos.zobrist_hash;

    // Queenside: the king goes to c1 and the rook to d1.
    const Move m = Move::castle(SQ_B1, SQ_A1);
    ASSERT_EQ(m.to_uci(true), std::string("b1a1"));
    ASSERT_EQ(m.to_uci(), std::string("b1c1"));
    const Undo u = pos.make_move(m);
    ASSERT_EQ(pos.get_piece(SQ_C1), WHITE_KING);
    ASSERT_EQ(pos.get_piece(SQ_D1), WHITE_ROOK);
    ASSERT_EQ(pos.get_piece(SQ_A1), NONE);
    ASSERT_EQ(pos.get_piece(SQ_B1), NONE);
    ASSERT_EQ(pos.to_fen(), std::string("rk4r1/8/8/8/8/8/8/2KR2R1 b ga - 1 1"));
    const Bitboard after = pos.zobrist_hash;
    pos.compute_zobrist();
    ASSERT_EQ(pos.zobrist_hash, after);

    pos.unmake_move(m, u);
    ASSERT_EQ(pos.to_fen(), before);
    ASSERT_EQ(pos.zobrist_hash, hash);
}

TEST(test_perft_chess960) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("bqnb1rkr/pp3ppp/3ppn2/2p5/5P2/P2P4/NPP1P1PP/BQ1BNRKR w HFhf - 2 9"));
    ASSERT_EQ(MoveGen::perft(pos, 1), (uint64_t)21);
    ASSERT_EQ(MoveGen::perft(pos, 2), (uint64_t)528);
    ASSERT_EQ(MoveGen::perft(pos, 3), (uint64_t)12189);
    ASSERT_TRUE(pos.set_fen("2nnrbkr/p1qppppp/8/1ppb4/6PP/3PP3/PPP2P2/BQNNRBKR w HEhe - 1 9"));
    ASSERT_EQ(MoveGen::perft(pos, 3), (uint64_t)18002);
    ASSERT_TRUE(pos.set_fen("rk4r1/8/8/8/8/8/8/RK4R1 w AGag - 0 1"));
    ASSERT_EQ(MoveGen::perft(pos, 3), (uint64_t)10065);
}

// With UCI_Chess960 on, castling is sent as king takes rook.
TEST(test_uci_chess960_moves) {
    UCIEngine eng;
    std::istringstream opt("name UCI_Chess960 value true");
    eng.parse_setoption(opt);
    std::istringstream iss("fen rk4r1/8/8/8/8/8/8/RK4R1 w AGag - 0 1 moves b1a1 b8a8");
    eng.parse_position(iss);
    ASSERT_EQ(eng.pos.get_piece(SQ_C1), WHITE_KING);
    ASSERT_EQ(eng.pos.get_piece(SQ_C8), BLACK_KING);
    ASSERT_EQ(eng.pos.get_piece(SQ_D8), BLACK_ROOK);
    ASSERT_EQ(eng.pos.castling, 0);
}

// A random network in bullet's layout, written to a file.
std::vector<int16_t> write_random_net(const std::string& path, uint64_t seed) {
    std::mt19937_64 rng(seed);
    auto pick = [&](int lo, int hi) { return static_cast<int16_t>(lo + static_cast<int>(rng() % static_cast<uint64_t>(hi - lo + 1))); };
    constexpr int H = NNUE::HIDDEN;
    std::vector<int16_t> w;
    for (int i = 0; i < 768 * H + H; i++) w.push_back(pick(-60, 60));
    for (int i = 0; i < NNUE::OUTPUTS * 2 * H; i++) w.push_back(pick(-127, 127));
    for (int i = 0; i < NNUE::OUTPUTS; i++) w.push_back(pick(-2000, 2000));
    std::vector<int16_t> padded = w;
    while (padded.size() * 2 % 64) padded.push_back(0);
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(padded.data()),
                                               static_cast<std::streamsize>(padded.size() * 2));
    return w;
}

// The network's output computed from scratch, without SIMD.
int reference_eval(const std::vector<int16_t>& w, const Position& pos) {
    constexpr int H = NNUE::HIDDEN;
    const int k = NNUE::output(pos);
    int64_t sum = 0;
    for (int half = 0; half < 2; half++) {
        const int side = half == 0 ? pos.side_to_move : opposite(pos.side_to_move);
        for (int i = 0; i < H; i++) {
            int v = w[static_cast<size_t>(768 * H + i)];
            for (int s = 0; s < 64; s++)
                if (pos.get_piece(s) != NONE) v += w[static_cast<size_t>(NNUE::feature(side, pos.get_piece(s), s) * H + i)];
            const int x = std::clamp(v, 0, NNUE::QA);
            sum += static_cast<int64_t>(x) * x * w[static_cast<size_t>(769 * H + (2 * k + half) * H + i)];
        }
    }
    const int64_t out = (sum / NNUE::QA + w[static_cast<size_t>(769 * H + NNUE::OUTPUTS * 2 * H + k)]) * NNUE::SCALE / (NNUE::QA * NNUE::QB);
    return static_cast<int>(std::clamp<int64_t>(out, -20000, 20000));
}

TEST(test_nnue_load) {
    const std::string path = "klystron-test-net.bin";
    write_random_net(path, 1);
    NNUE net(8);
    ASSERT_TRUE(net.load_file(path));
    std::remove(path.c_str());
    ASSERT_FALSE(net.load_file("klystron-no-such-net.bin"));
    ASSERT_TRUE(net.loaded());  // a failed load keeps the network
}

TEST(test_nnue_incremental_matches_refresh) {
    const std::string path = "klystron-test-net.bin";
    const std::vector<int16_t> w = write_random_net(path, 2);
    NNUE inc(512), full(1);
    ASSERT_TRUE(inc.load_file(path));
    full.share(inc);
    std::remove(path.c_str());

    const char* fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "rk4r1/8/8/8/8/8/8/RK4R1 w GAga - 0 1",
        "bqnb1rkr/pp3ppp/3ppn2/2p5/5P2/P2P4/NPP1P1PP/BQ1BNRKR w HFhf - 2 9",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "n1n5/PPPk4/8/8/8/8/4Kppp/5N1N b - - 0 1",
    };
    std::mt19937_64 rng(3);
    int checked = 0;
    for (const char* fen : fens) {
        for (int game = 0; game < 8; game++) {
            Position pos;
            ASSERT_TRUE(pos.set_fen(fen));
            inc.refresh(pos);
            std::vector<std::pair<Move, Undo>> line;
            for (int ply = 0; ply < 60; ply++) {
                MoveList ml;
                MoveGen::generate_legal(pos, ml);
                if (ml.size() == 0) break;
                const Move m = ml[static_cast<int>(rng() % static_cast<uint64_t>(ml.size()))];
                const Undo u = pos.make_move(m);
                inc.push(pos, m, u.captured);
                line.push_back({m, u});
                full.refresh(pos);
                ASSERT_TRUE(std::memcmp(&inc.current(), &full.current(), sizeof(NNUE::Accumulator)) == 0);
                ASSERT_EQ(inc.evaluate(pos), reference_eval(w, pos));
                checked++;
            }
            // Going back restores each earlier accumulator.
            while (!line.empty()) {
                pos.unmake_move(line.back().first, line.back().second);
                inc.pop();
                line.pop_back();
                full.refresh(pos);
                ASSERT_TRUE(std::memcmp(&inc.current(), &full.current(), sizeof(NNUE::Accumulator)) == 0);
            }
        }
    }
    ASSERT_TRUE(checked > 2000);
}

// A search with the network leaves its stack at the root, and UseNNUE off
// goes back to the HCE.
TEST(test_nnue_in_search) {
    const std::string path = "klystron-test-net.bin";
    write_random_net(path, 4);
    UCIEngine eng;
    std::istringstream opt("name EvalFile value " + path);
    eng.parse_setoption(opt);
    std::remove(path.c_str());
    ASSERT_TRUE(eng.search.nnue_active());
    eng.search.pos.set_fen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    const SearchResult r = eng.search.search(6, 1 << 30, 1 << 30);
    ASSERT_FALSE(r.best_move.is_null());
    // Every push in the search was popped: the stack is back at the root.
    NNUE fresh(1);
    fresh.share(eng.search.nnue);
    fresh.refresh(eng.search.pos);
    ASSERT_TRUE(std::memcmp(&eng.search.nnue.current(), &fresh.current(), sizeof(NNUE::Accumulator)) == 0);

    std::istringstream off("name UseNNUE value false");
    eng.parse_setoption(off);
    ASSERT_FALSE(eng.search.nnue_active());
    ASSERT_EQ(eng.search.static_eval(), std::clamp(Evaluator::evaluate(eng.search.pos), -Search::EVAL_CLAMP, Search::EVAL_CLAMP));
}

TEST(test_is_repetition) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"));
    pos.record_hash();
    const char* moves[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
    for (int i = 0; i < 4; i++) {
        MoveList ml;
        MoveGen::generate_legal(pos, ml);
        for (int j = 0; j < ml.size(); j++) {
            if (ml[j].to_uci() == moves[i]) {
                Undo u = pos.make_move(ml[j]); (void)u;
                pos.record_hash();
                break;
            }
        }
    }
    ASSERT_TRUE(pos.is_repetition());
}

// Going back to the position after a2a3 is not a repetition of the start.
TEST(test_is_repetition_irreversible) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"));
    pos.record_hash();
    const char* moves[] = {"a2a3", "g1f3", "g8f6", "f3g1", "f6g8"};
    for (int i = 0; i < 5; i++) {
        MoveList ml;
        MoveGen::generate_legal(pos, ml);
        for (int j = 0; j < ml.size(); j++) {
            if (ml[j].to_uci() == moves[i]) {
                Undo u = pos.make_move(ml[j]); (void)u;
                pos.record_hash();
                break;
            }
        }
    }
    ASSERT_FALSE(pos.is_repetition());
}

// Every rank must add up to eight squares.
TEST(test_fen_rank_width) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("4k3/8/8/8/8/8/4K3/8 w - - 0 1"));
    ASSERT_FALSE(pos.set_fen("4k3/7/8/8/8/8/4K3/8 w - - 0 1"));
    ASSERT_FALSE(pos.set_fen("4k3/8/8/8/8/8/4K3/85 w - - 0 1"));
    ASSERT_FALSE(pos.set_fen("4k3/8/8/8/8/8/4K3/7 w - - 0 1"));
    ASSERT_FALSE(pos.set_fen("4k3/8/8/8/8/8/4K3/81 w - - 0 1"));
}

TEST(test_tm_increment_and_movestogo1) {
    int soft = 0, hard = 0;
    TimeManager::calculate(1000, 1000, 1000, 1000, 0, WHITE, soft, hard, 100);
    ASSERT_TRUE(soft >= 400);
    ASSERT_TRUE(hard <= 900);
    ASSERT_TRUE(soft <= hard);

    TimeManager::calculate(10000, 10000, 0, 0, 1, WHITE, soft, hard, 100);
    ASSERT_TRUE(soft >= 4000);
    ASSERT_TRUE(hard <= 9900);
    ASSERT_TRUE(soft <= hard);
}

// The budget never exceeds what is left after the overhead.
TEST(test_tm_low_clock_and_overhead) {
    int soft = 0, hard = 0;
    TimeManager::calculate(4000, 4000, 0, 0, 0, WHITE, soft, hard, 5000);
    ASSERT_EQ(soft, 1);
    ASSERT_EQ(hard, 1);

    TimeManager::calculate(25, 25, 0, 0, 0, WHITE, soft, hard, 20);
    ASSERT_TRUE(hard <= 5);
    ASSERT_TRUE(soft <= hard);

    TimeManager::calculate(31, 31, 0, 0, 0, WHITE, soft, hard, 20);
    ASSERT_TRUE(hard <= 11);
    ASSERT_TRUE(soft <= hard);
}

TEST(test_tm_horizon_and_stretch) {
    int soft_open = 0, hard_open = 0, soft_eg = 0, hard_eg = 0;
    TimeManager::calculate(10000, 10000, 0, 0, 0, WHITE, soft_open, hard_open, 100, 6200, 0);
    TimeManager::calculate(10000, 10000, 0, 0, 0, WHITE, soft_eg, hard_eg, 100, 800, 60);
    ASSERT_TRUE(soft_eg > soft_open);

    Position p_imb;
    ASSERT_TRUE(p_imb.set_fen("4k3/8/8/8/8/8/8/QQQQK3 w - - 0 1"));
    double st = TimeManager::position_stretch(p_imb);
    ASSERT_TRUE(st >= 0.85 && st <= 1.38);
}

// Only the hard limit may interrupt an iteration.
TEST(test_tm_should_abort_ignores_soft) {
    TimeManager tm;
    tm.start();
    tm.soft_time = 0;
    tm.hard_time = 5000;
    tm.set_min_depth_done(true);
    ASSERT_FALSE(tm.should_abort());
    tm.hard_time = 0;
    ASSERT_TRUE(tm.should_abort());
}

// Rxf1 is forced, so it should be played at once.
TEST(test_tm_forced_single_move) {
    Search s;
    s.set_tt_size(4);
    ASSERT_TRUE(s.pos.set_fen("7k/8/8/8/8/8/6PP/R4r1K w - - 0 1"));
    s.tm.timed_game = true;
    SearchResult res = s.search(20, 5000, 5000, 100);
    ASSERT_EQ(res.best_move.to_uci(), "a1f1");
    ASSERT_TRUE(res.depth <= 4);
}

// ===== Attack tables =====

// Slow but obviously correct slider attacks.
static Bitboard walk_rays(int s, Bitboard occ, const int (&dirs)[4][2]) {
    Bitboard out = 0;
    for (auto& d : dirs) {
        int f = file_of(s) + d[0], r = rank_of(s) + d[1];
        while (f >= 0 && f < 8 && r >= 0 && r < 8) {
            const Bitboard b = sq_bb(sq(f, r));
            out |= b;
            if (occ & b) break;
            f += d[0]; r += d[1];
        }
    }
    return out;
}

TEST(test_slider_attacks_match_ray_walk) {
    static constexpr int LINES[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    static constexpr int DIAGS[4][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    uint64_t x = 0x9E3779B97F4A7C15ULL;
    auto rnd = [&x] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; };
    for (int i = 0; i < 2000; i++) {
        const Bitboard occ = i % 2 ? rnd() : rnd() & rnd();  // dense and sparse boards
        for (int s = 0; s < 64; s++) {
            ASSERT_EQ(rook_attacks(s, occ), walk_rays(s, occ, LINES));
            ASSERT_EQ(bishop_attacks(s, occ), walk_rays(s, occ, DIAGS));
        }
    }
}

// ===== Position invariants =====

static const char* const VARIED_FENS[] = {
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
    "rnbqkbnr/ppp1pppp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3",
    "8/5pk1/6p1/3b3p/3P1K1P/4B1P1/5P2/8 b - - 0 45",
    "4k3/P6p/8/8/8/8/p6P/4K3 w - - 0 1",
};

// Same position with colors swapped and the board flipped.
static Position mirrored(const Position& p) {
    Position m;
    for (int s = 0; s < 64; s++) m.set_piece(s ^ 56, flip_color(p.get_piece(s)));
    m.side_to_move = opposite(p.side_to_move);
    m.compute_zobrist();
    return m;
}

// Walk the whole tree to `depth`, checking every incremental field.
static void check_tree(Position& pos, int depth) {
    Position ref = pos;
    ref.compute_zobrist();
    ASSERT_EQ(pos.zobrist_hash, ref.zobrist_hash);
    const Position m = mirrored(pos);
    ASSERT_EQ(Evaluator::evaluate(pos), Evaluator::evaluate(m));
    if (depth == 0) return;
    const std::string fen = pos.to_fen();
    MoveList ml;
    MoveGen::generate_legal(pos, ml);
    for (int i = 0; i < ml.size(); i++) {
        const Undo u = pos.make_move(ml[i]);
        check_tree(pos, depth - 1);
        pos.unmake_move(ml[i], u);
        ASSERT_EQ(pos.to_fen(), fen);
        ASSERT_EQ(pos.zobrist_hash, ref.zobrist_hash);
    }
}

// Hash, unmake and eval symmetry over castling, EP, captures and promotions.
TEST(test_tree_invariants) {
    for (const char* fen : VARIED_FENS) {
        Position pos;
        ASSERT_TRUE(pos.set_fen(fen));
        check_tree(pos, 2);
    }
}

// EP only changes the hash when a capture is possible.
TEST(test_ep_hash_only_if_capturable) {
    Position a, b;
    ASSERT_TRUE(a.set_fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1"));
    ASSERT_TRUE(b.set_fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1"));
    ASSERT_EQ(a.zobrist_hash, b.zobrist_hash);
    ASSERT_TRUE(a.set_fen("4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1"));
    ASSERT_TRUE(b.set_fen("4k3/8/8/8/3pP3/8/8/4K3 b - - 0 1"));
    ASSERT_TRUE(a.zobrist_hash != b.zobrist_hash);
}

TEST(test_null_move_restores) {
    Position pos;
    ASSERT_TRUE(pos.set_fen("4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 1"));
    const std::string fen = pos.to_fen();
    const Bitboard h = pos.zobrist_hash;
    const Undo u = pos.make_null();
    ASSERT_EQ(pos.ep_square, NO_SQ);
    Position ref = pos;
    ref.compute_zobrist();
    ASSERT_EQ(pos.zobrist_hash, ref.zobrist_hash);
    pos.unmake_null(u);
    ASSERT_EQ(pos.to_fen(), fen);
    ASSERT_EQ(pos.zobrist_hash, h);
}

TEST(test_fen_sanitizing) {
    Position pos;
    // Rights without a rook at home are dropped; the rest survive.
    ASSERT_TRUE(pos.set_fen("4k2r/8/8/8/8/8/8/R3K3 w KQkq - 0 1"));
    ASSERT_EQ(pos.castling, (1 << CASTLE_WQ) | (1 << CASTLE_BK));
    // EP square with no pushed pawn behind it.
    ASSERT_TRUE(pos.set_fen("4k3/8/8/4P3/8/8/8/4K3 w - d6 0 1"));
    ASSERT_EQ(pos.ep_square, NO_SQ);
    // Side not to move in check, and a pawn on the last rank.
    ASSERT_FALSE(pos.set_fen("4k3/4R3/8/8/8/8/8/4K3 w - - 0 1"));
    ASSERT_FALSE(pos.set_fen("P3k3/8/8/8/8/8/8/4K3 w - - 0 1"));
    // Counters that would overflow, and more pieces than a game can have.
    ASSERT_FALSE(pos.set_fen("4k3/8/8/8/8/8/8/4K3 w - - 2147483647 1"));
    ASSERT_FALSE(pos.set_fen("4k3/8/QQQQQQQQ/8/QQQQQQQQ/8/8/4K3 w - - 0 1"));
}

// ===== Evaluation terms =====

static int eval_fen(const char* fen) {
    Position pos;
    if (!pos.set_fen(fen)) throw std::runtime_error(std::string("bad test FEN: ") + fen);
    return Evaluator::evaluate(pos);
}

TEST(test_eval_phase) {
    Position pos;
    ASSERT_TRUE(pos.set_fen(UCIEngine::START_FEN));
    ASSERT_EQ(Evaluator::game_phase(pos), 24);
    ASSERT_TRUE(pos.set_fen("4k3/pppppppp/8/8/8/8/PPPPPPPP/4K3 w - - 0 1"));
    ASSERT_EQ(Evaluator::game_phase(pos), 0);
    ASSERT_TRUE(pos.set_fen("qqqqk3/8/8/8/8/8/8/4KQQQ b - - 0 1"));
    ASSERT_EQ(Evaluator::game_phase(pos), 24);  // clamped
}

// A pawn worth 0 mg and 24 eg: the score is exactly 24 - phase.
TEST(test_eval_taper_is_linear) {
    auto w = std::make_unique<EvalWeights>();  // all other terms zero
    w->material[PAWN] = {0, 24};
    const char* fens[] = {
        "4k3/8/8/8/8/8/P7/4K3 w - - 0 1",     "4k1n1/8/8/8/8/8/P7/4K3 w - - 0 1",
        "r3k3/8/8/8/8/8/P7/4K3 w - - 0 1",    "r3k1n1/8/8/8/8/8/P7/4K3 w - - 0 1",
        "q3k3/8/8/8/8/8/P7/4K3 w - - 0 1",    "qr2k1n1/8/8/8/8/8/P7/4K1NR w - - 0 1",
        "rnbqkbnr/8/8/8/8/8/P7/RNBQKBNR w - - 0 1",
    };
    for (const char* fen : fens) {
        Position pos;
        ASSERT_TRUE(pos.set_fen(fen));
        ASSERT_EQ(Evaluator::evaluate(pos, *w), 24 - Evaluator::game_phase(pos));
    }
}

TEST(test_eval_pawn_sets) {
    Position pos;
    // White a2, d4, e3, h5; black d5, f5, h7. d4/e3 support each other.
    ASSERT_TRUE(pos.set_fen("4k3/7p/8/3p1p1P/3P4/4P3/P7/4K3 w - - 0 1"));
    ASSERT_EQ(Evaluator::isolated_pawns(pos, WHITE), sq_bb(SQ_A2) | sq_bb(SQ_H5));
    ASSERT_EQ(Evaluator::passed_pawns(pos, WHITE), sq_bb(SQ_A2));
    ASSERT_EQ(Evaluator::passed_pawns(pos, BLACK), EMPTY_BB);
    ASSERT_EQ(Evaluator::isolated_pawns(pos, BLACK), sq_bb(SQ_D5) | sq_bb(SQ_F5) | sq_bb(SQ_H7));
    // e3's only neighbour is ahead on d4, and black controls its stop square e4.
    ASSERT_EQ(Evaluator::backward_pawns(pos, WHITE), sq_bb(SQ_E3));
    // A neighbour beside the pawn can still support it: not backward.
    ASSERT_TRUE(pos.set_fen("4k3/8/8/3p4/8/3PP3/8/4K3 w - - 0 1"));
    ASSERT_EQ(Evaluator::backward_pawns(pos, WHITE), EMPTY_BB);
}

TEST(test_eval_draw_scaling) {
    Position pos;
    // Opposite-colored bishops with pawns: halved.
    ASSERT_TRUE(pos.set_fen("4kb2/8/8/8/8/8/PP6/4KB2 w - - 0 1"));
    ASSERT_EQ(Evaluator::draw_scale(pos, WHITE), 32);
    // Same-colored bishops, or any other piece on the board: not scaled.
    ASSERT_TRUE(pos.set_fen("2b1k3/8/8/8/8/8/PP6/4KB2 w - - 0 1"));
    ASSERT_EQ(Evaluator::draw_scale(pos, WHITE), 64);
    ASSERT_TRUE(pos.set_fen("4kb1r/8/8/8/8/8/PP6/4KB1R w - - 0 1"));
    ASSERT_EQ(Evaluator::draw_scale(pos, WHITE), 64);
    // Two knights cannot force mate; rook against bishop is usually drawn.
    ASSERT_EQ(std::abs(eval_fen("4k3/8/8/8/8/8/8/1N2K1N1 w - - 0 1")) < 150, true);
    ASSERT_EQ(std::abs(eval_fen("4kb2/8/8/8/8/8/8/R3K3 w - - 0 1")) < 100, true);
}

// KQK and KRK: better as the lone king nears the edge and ours comes closer.
TEST(test_eval_mop_up) {
    ASSERT_TRUE(eval_fen("k7/8/8/8/3K4/8/8/7R w - - 0 1") > eval_fen("8/8/8/3k4/8/3K4/8/7R w - - 0 1"));
    ASSERT_TRUE(eval_fen("7k/8/5K2/8/8/8/8/Q7 b - - 0 1") < 0);
    ASSERT_TRUE(eval_fen("4k3/8/4K3/8/8/8/8/R7 w - - 0 1") > eval_fen("4k3/8/8/8/8/8/4K3/R7 w - - 0 1"));
}

TEST(test_eval_trapped_bishop) {
    auto w = std::make_unique<EvalWeights>();
    w->trapped_bishop = {-100, -100};
    auto eval = [&](const char* fen) {
        Position pos;
        if (!pos.set_fen(fen)) throw std::runtime_error(fen);
        return Evaluator::evaluate(pos, *w);
    };
    ASSERT_EQ(eval("4k3/B1p4p/1p6/8/8/8/P7/4K3 w - - 0 1"), -100);
    ASSERT_EQ(eval("4k3/B1p4p/8/1p6/8/8/P7/4K3 w - - 0 1"), 0);
    ASSERT_EQ(eval("4k3/p7/8/8/8/6P1/P4P1b/4K3 w - - 0 1"), 100);  // black's, on h2
}

// ===== TT replacement =====

TEST(test_tt_bucket_replacement) {
    TranspositionTable tt;
    tt.resize(1);
    const Bitboard step = tt.clusters.size();  // same cluster, different key
    auto key = [&](int i) { return step * static_cast<Bitboard>(i + 1) + 7; };
    auto has = [&](int i) { return tt.probe(key(i)) != nullptr; };
    const Move m = Move::quiet(SQ_E2, SQ_E4);

    const int depths[4] = {9, 3, 7, 5};
    for (int i = 0; i < 4; i++) tt.store(key(i), m, i, depths[i], TT_EXACT);
    for (int i = 0; i < 4; i++) ASSERT_TRUE(has(i));  // all four slots are used

    tt.store(key(4), m, 4, 4, TT_EXACT);              // full: evicts depth 3
    ASSERT_TRUE(has(4) && !has(1) && has(0) && has(2) && has(3));

    // After a new search, stale entries go before fresh ones however deep.
    tt.new_search();
    tt.store(key(5), m, 5, 1, TT_EXACT);              // evicts stale depth 4
    tt.store(key(6), m, 6, 1, TT_EXACT);              // evicts stale depth 5
    ASSERT_TRUE(has(5) && has(6) && has(0) && has(2) && !has(3) && !has(4));

    // Re-storing a key updates it in place, and a null move keeps the old one.
    tt.store(key(0), NULL_MOVE, 42, 2, TT_UPPER);
    ASSERT_EQ(tt.probe(key(0))->score, 42);
    ASSERT_TRUE(tt.probe(key(0))->move == m);
    ASSERT_TRUE(has(2) && has(5) && has(6));
}

// A mate found at one ply must read back correctly from another.
TEST(test_tt_mate_scores) {
    const int at_ply_5 = MATE - 9;  // mate 4 plies below ply 5
    const int stored = TranspositionTable::score_to_tt(at_ply_5, 5);
    ASSERT_EQ(TranspositionTable::score_from_tt(stored, 3), MATE - 7);
    ASSERT_EQ(TranspositionTable::score_from_tt(TranspositionTable::score_to_tt(-at_ply_5, 5), 3), -(MATE - 7));
    ASSERT_EQ(TranspositionTable::score_to_tt(250, 5), 250);
}

// ===== Search heuristics =====

TEST(test_history_gravity_bounds) {
    int h = 0;
    for (int i = 0; i < 1000; i++) { Search::update_history(h, 2000); ASSERT_TRUE(h <= Search::HIST_MAX); }
    ASSERT_TRUE(h > Search::HIST_MAX * 3 / 4);
    for (int i = 0; i < 1000; i++) { Search::update_history(h, -2000); ASSERT_TRUE(h >= -Search::HIST_MAX); }
    ASSERT_TRUE(h < -Search::HIST_MAX * 3 / 4);
}

TEST(test_lmr_table_monotone) {
    ASSERT_EQ(Search::lmr_reduction(1, 1), 0);
    for (int d = 2; d < 64; d++)
        for (int n = 2; n < 64; n++) {
            ASSERT_TRUE(Search::lmr_reduction(d, n) >= Search::lmr_reduction(d - 1, n));
            ASSERT_TRUE(Search::lmr_reduction(d, n) >= Search::lmr_reduction(d, n - 1));
        }
}

static std::unique_ptr<Search> make_search(const char* fen) {
    auto s = std::make_unique<Search>();
    s->set_tt_size(4);
    s->clear();
    if (!s->pos.set_fen(fen)) throw std::runtime_error(std::string("bad test FEN: ") + fen);
    s->pos.record_hash();
    return s;
}

// Tactics survive the pruning, the PV is legal and the position is restored.
TEST(test_search_pruning_smoke) {
    struct Case { const char* fen; const char* best; };
    const Case cases[] = {
        {"2rr3k/pp3pp1/1nnqbN1p/3pN3/2pP4/2P3Q1/PPB4P/R4RK1 w - - 0 1", "g3g6"},  // WAC.001
        {"r1b1kb1r/pppp1ppp/5q2/4n3/3KP3/2N3PN/PPP4P/R1BQ1B1R b kq - 0 1", "f8c5"},  // mate in 3
        {"5rk1/1ppb3p/p1pb4/6q1/3P1p1r/2P1R2P/PP1BQ1P1/5RKN w - - 0 1", "e3g3"},  // WAC.003
    };
    for (const Case& c : cases) {
        auto s = make_search(c.fen);
        s->node_limit = 1'500'000;  // a budget, not a depth: pruning trades depth for speed
        const SearchResult r = s->search(Search::MAX_PLY, 60000, 60000);
        ASSERT_EQ(r.best_move.to_uci(), std::string(c.best));
        ASSERT_EQ(s->pos.to_fen(), std::string(c.fen));
        ASSERT_EQ(s->pos.hash_count, 1);
        Position p = s->pos;
        for (Move m : r.pv) {
            MoveList ml;
            MoveGen::generate_legal(p, ml);
            bool legal = false;
            for (int i = 0; i < ml.size(); i++) legal |= ml[i] == m;
            ASSERT_TRUE(legal);
            p.make_move(m);
        }
    }
}

TEST(test_search_fills_ordering_tables) {
    auto s = make_search(VARIED_FENS[1]);
    (void)s->search(8, 20000, 20000);
    int counters = 0, hist[2] = {0, 0};
    for (auto& row : s->countermove)
        for (Move m : row)
            if (!m.is_null()) { counters++; ASSERT_FALSE(m.is_tactical() || m.is_promo()); }
    for (int c = 0; c < 2; c++)
        for (auto& row : s->history[c])
            for (int h : row) { hist[c] += h != 0; ASSERT_TRUE(std::abs(h) <= Search::HIST_MAX); }
    ASSERT_TRUE(counters > 0 && hist[WHITE] > 0 && hist[BLACK] > 0);
}

TEST(test_search_game_over_roots) {
    auto mated = make_search("R5k1/5ppp/8/8/8/8/8/4K3 b - - 0 1");
    ASSERT_EQ(mated->search(3, 1000, 1000).score, -MATE);
    auto stale = make_search("7k/5Q2/8/8/8/8/8/4K3 b - - 0 1");
    const SearchResult r = stale->search(3, 1000, 1000);
    ASSERT_EQ(r.score, 0);
    ASSERT_TRUE(r.best_move.is_null());
}

// A stop before the search starts still gets a legal move.
TEST(test_search_honors_early_stop) {
    auto s = make_search(UCIEngine::START_FEN);
    s->stop();
    const SearchResult r = s->search(Search::MAX_PLY, 5000, 5000);
    ASSERT_EQ(r.depth, 1);
    ASSERT_FALSE(r.best_move.is_null());
}

// KN v KN: Nc7 is mate, not a draw.
TEST(test_search_minor_mate) {
    auto s = make_search("kn6/8/1K6/3N4/8/8/8/8 w - - 0 1");
    const SearchResult r = s->search(4, 5000, 5000);
    ASSERT_EQ(r.best_move.to_uci(), std::string("d5c7"));
    ASSERT_EQ(r.score, MATE - 1);
}

TEST(test_setoption_names) {
    auto e = std::make_unique<UCIEngine>();
    std::istringstream hash("name Hash value 2");
    e->parse_setoption(hash);
    ASSERT_EQ(e->search.tt.clusters.size(), size_t(2 * 1024 * 1024 / 64));
    e->search.tt.store(42, NULL_MOVE, 7, 3, TT_EXACT);
    std::istringstream clear("name Clear Hash");
    e->parse_setoption(clear);
    ASSERT_TRUE(e->search.tt.probe(42) == nullptr);
    std::istringstream overhead("name MoveOverhead value 250");
    e->parse_setoption(overhead);
    ASSERT_EQ(e->search.tm.move_overhead, 250);
    std::istringstream threads("name Threads value 3");
    e->parse_setoption(threads);
    ASSERT_EQ(e->helpers.size(), size_t(2));
    ASSERT_TRUE(&e->helpers[0]->tt == &e->search.tt);
}

TEST(test_search_node_limit) {
    auto s = make_search(UCIEngine::START_FEN);
    s->node_limit = 5000;
    const SearchResult r = s->search(Search::MAX_PLY, 60000, 60000);
    ASSERT_TRUE(r.nodes <= 5001);
}

// The limits wait for ponderhit, then end the search at once if it ran past them.
TEST(test_search_ponder) {
    auto s = make_search(UCIEngine::START_FEN);
    s->set_pondering(true);
    SearchResult r;
    std::atomic<bool> done{false};
    std::thread worker([&] { r = s->search(Search::MAX_PLY, 20, 50); done = true; });
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    const bool early = done;
    s->ponderhit();
    worker.join();
    ASSERT_FALSE(early);
    ASSERT_FALSE(s->pondering());
    ASSERT_FALSE(r.best_move.is_null());
    ASSERT_TRUE(r.pv.size() > 1);
}

// The move waits for ponderhit or stop, even when the search has ended.
TEST(test_uci_ponder) {
    UCIEngine eng;
    std::ostringstream out;
    struct Redirect {
        std::streambuf* old;
        ~Redirect() { std::cout.rdbuf(old); }
    } redirect{std::cout.rdbuf(out.rdbuf())};
    const auto pause = [] { std::this_thread::sleep_for(std::chrono::milliseconds(300)); };
    const auto answers = [&] {
        eng.handle_command("setoption name Ponder value true");  // joins the worker
        const std::string text = out.str();
        out.str("");
        size_t n = 0;
        for (size_t at = text.find("bestmove"); at != std::string::npos; at = text.find("bestmove", at + 1)) n++;
        return n;
    };
    eng.handle_command("go ponder depth 2");
    pause();
    eng.handle_command("ponderhit");
    pause();
    ASSERT_EQ(answers(), size_t(1));
    eng.handle_command("go ponder wtime 1000 btime 1000");
    eng.handle_command("stop");
    ASSERT_EQ(answers(), size_t(1));
    eng.handle_command("go depth 2");
    pause();
    ASSERT_EQ(answers(), size_t(1));
}

int main() {
    std::cout << "Chess Engine Tests\n";
    std::cout << "==================\n\n";

    std::cout << "Board:\n";
    RUN_TEST(test_fen_parse_startpos);
    RUN_TEST(test_fen_roundtrip);
    RUN_TEST(test_make_unmake);
    RUN_TEST(test_make_unmake_capture);
    RUN_TEST(test_castling);
    RUN_TEST(test_promotion);
    RUN_TEST(test_en_passant);

    std::cout << "\nMove Generation (Perft):\n";
    RUN_TEST(test_perft_startpos);
    RUN_TEST(test_perft_kiwipete);
    RUN_TEST(test_perft_position3);
    RUN_TEST(test_perft_position4);

    std::cout << "\nEvaluation:\n";
    RUN_TEST(test_eval_material);
    RUN_TEST(test_eval_symmetry);

    std::cout << "\nSearch:\n";
    RUN_TEST(test_search_finds_mate);
    RUN_TEST(test_search_avoids_checkmate);

    std::cout << "\nSEE (Static Exchange Evaluation):\n";
    RUN_TEST(test_see_favorable_no_recapture);
    RUN_TEST(test_see_even_trade);
    RUN_TEST(test_see_unfavorable);
    RUN_TEST(test_see_promotion);
    RUN_TEST(test_see_knight_wins_queen);
    RUN_TEST(test_see_occ_mask_pawn);
    RUN_TEST(test_see_ray_direction);
    RUN_TEST(test_see_promo_value);
    RUN_TEST(test_see_recapture_promotes);

    std::cout << "\nEvaluation (passed pawns):\n";
    RUN_TEST(test_eval_black_passed_pawn);

    std::cout << "\nBoard (insufficient material):\n";
    RUN_TEST(test_board_same_color_bishop);

    std::cout << "\nMovegen (quiet promotions):\n";
    RUN_TEST(test_movegen_quiet_promo);

    std::cout << "\nMovegen (EP) + TT + Apply:\n";
    RUN_TEST(test_movegen_ep_captures);
    RUN_TEST(test_tt_roundtrip);
    RUN_TEST(test_apply_moves_ep_halfmove);

    std::cout << "\nRepetition + FEN width:\n";
    RUN_TEST(test_chess960_castling);
    RUN_TEST(test_perft_chess960);
    RUN_TEST(test_uci_chess960_moves);
    RUN_TEST(test_nnue_load);
    RUN_TEST(test_nnue_incremental_matches_refresh);
    RUN_TEST(test_nnue_in_search);
    RUN_TEST(test_is_repetition);
    RUN_TEST(test_is_repetition_irreversible);
    RUN_TEST(test_fen_rank_width);

    std::cout << "\nTime Management:\n";
    RUN_TEST(test_tm_increment_and_movestogo1);
    RUN_TEST(test_tm_low_clock_and_overhead);
    RUN_TEST(test_tm_horizon_and_stretch);
    RUN_TEST(test_tm_should_abort_ignores_soft);
    RUN_TEST(test_tm_forced_single_move);

    std::cout << "\nZobrist:\n";
    RUN_TEST(test_zobrist_consistency);
    RUN_TEST(test_zobrist_changes_on_move);
    RUN_TEST(test_zobrist_incremental_matches_fen);

    std::cout << "\nAttack tables + position invariants:\n";
    RUN_TEST(test_slider_attacks_match_ray_walk);
    RUN_TEST(test_tree_invariants);
    RUN_TEST(test_ep_hash_only_if_capturable);
    RUN_TEST(test_null_move_restores);
    RUN_TEST(test_fen_sanitizing);

    std::cout << "\nEvaluation terms:\n";
    RUN_TEST(test_eval_phase);
    RUN_TEST(test_eval_taper_is_linear);
    RUN_TEST(test_eval_pawn_sets);
    RUN_TEST(test_eval_draw_scaling);
    RUN_TEST(test_eval_mop_up);
    RUN_TEST(test_eval_trapped_bishop);

    std::cout << "\nTT replacement:\n";
    RUN_TEST(test_tt_bucket_replacement);
    RUN_TEST(test_tt_mate_scores);

    std::cout << "\nSearch heuristics:\n";
    RUN_TEST(test_history_gravity_bounds);
    RUN_TEST(test_lmr_table_monotone);
    RUN_TEST(test_search_pruning_smoke);
    RUN_TEST(test_search_fills_ordering_tables);
    RUN_TEST(test_search_game_over_roots);
    RUN_TEST(test_search_honors_early_stop);
    RUN_TEST(test_search_node_limit);
    RUN_TEST(test_search_ponder);
    RUN_TEST(test_uci_ponder);
    RUN_TEST(test_setoption_names);
    RUN_TEST(test_search_minor_mate);

    std::cout << "\n==================\n";
    std::cout << tests_passed << " passed, " << tests_failed << " failed\n";

    return tests_failed > 0 ? 1 : 0;
}
