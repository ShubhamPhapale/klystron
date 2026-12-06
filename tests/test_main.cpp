#include "attacks.h"
#include "board.h"
#include "movegen.h"
#include "eval.h"
#include "search.h"
#include "see.h"
#include "uci.h"
#include <iostream>
#include <string>
#include <sstream>
#include <chrono>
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

    Move m = Move::castle(SQ_E1, SQ_G1);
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

// KB v KB is only a dead draw when the bishops share a color.
TEST(test_board_same_color_bishop) {
    Position pos_same;
    ASSERT_TRUE(pos_same.set_fen("7k/8/5b2/8/8/8/3B4/K7 w - - 0 1"));
    ASSERT_TRUE(pos_same.is_insufficient_material());
    Position pos_opp;
    ASSERT_TRUE(pos_opp.set_fen("7k/8/5b2/8/8/8/2B5/K7 w - - 0 1"));
    ASSERT_TRUE(!pos_opp.is_insufficient_material());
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

// ===== Search heuristics =====

TEST(test_history_gravity_bounds) {
    int h = 0;
    for (int i = 0; i < 1000; i++) { Search::update_history(h, 2000); ASSERT_TRUE(h <= Search::HIST_MAX); }
    ASSERT_TRUE(h > Search::HIST_MAX * 3 / 4);
    for (int i = 0; i < 1000; i++) { Search::update_history(h, -2000); ASSERT_TRUE(h >= -Search::HIST_MAX); }
    ASSERT_TRUE(h < -Search::HIST_MAX * 3 / 4);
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

    std::cout << "\nBoard (insufficient material):\n";
    RUN_TEST(test_board_same_color_bishop);

    std::cout << "\nMovegen (quiet promotions):\n";
    RUN_TEST(test_movegen_quiet_promo);

    std::cout << "\nMovegen (EP) + TT + Apply:\n";
    RUN_TEST(test_movegen_ep_captures);

    std::cout << "\nRepetition + FEN width:\n";
    RUN_TEST(test_is_repetition);
    RUN_TEST(test_is_repetition_irreversible);
    RUN_TEST(test_fen_rank_width);

    std::cout << "\nZobrist:\n";
    RUN_TEST(test_zobrist_consistency);
    RUN_TEST(test_zobrist_changes_on_move);
    RUN_TEST(test_zobrist_incremental_matches_fen);

    std::cout << "\nAttack tables + position invariants:\n";
    RUN_TEST(test_slider_attacks_match_ray_walk);
    RUN_TEST(test_tree_invariants);
    RUN_TEST(test_ep_hash_only_if_capturable);
    RUN_TEST(test_fen_sanitizing);

    std::cout << "\nSearch heuristics:\n";
    RUN_TEST(test_history_gravity_bounds);

    std::cout << "\n==================\n";
    std::cout << tests_passed << " passed, " << tests_failed << " failed\n";

    return tests_failed > 0 ? 1 : 0;
}
