#include "datagen.h"
#include "movegen.h"
#include "uci.h"
#include <chrono>
#include <cstdlib>
#include <memory>
#include <iostream>
#include <string>

using namespace ce;

namespace {

constexpr const char* BENCH_FENS[] = {
    UCIEngine::START_FEN,
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "r1bq1rk1/ppp2ppp/2np1n2/2b1p3/2B1P3/2NP1N2/PPP2PPP/R1BQ1RK1 w - - 0 7",
    "r1bqkb1r/pp1n1ppp/2p1pn2/3p4/2PP4/2N1PN2/PP3PPP/R1BQKB1R w KQkq - 0 6",
    "2rq1rk1/pb1n1ppp/1p2pn2/8/2BP4/P1N1PN2/1P3PPP/2RQ1RK1 b - - 0 14",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "4rrk1/pp3ppp/2p2n2/8/2PP4/1P4P1/P4PBP/R3R1K1 w - - 0 20",
    "8/5pk1/6p1/3b3p/3P1K1P/4B1P1/5P2/8 b - - 0 45",
};
constexpr int BENCH_DEPTH = 13;

int64_t elapsed_ms(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - since).count();
}

uint64_t per_second(uint64_t n, int64_t ms) { return ms > 0 ? n * 1000 / static_cast<uint64_t>(ms) : 0; }

int run_bench() {
    constexpr int NO_LIMIT_MS = 3'600'000;
    auto search = std::make_unique<Search>();
    search->set_tt_size(UCIEngine::DEFAULT_HASH_MB);
    search->nnue.load_embedded();
    uint64_t total = 0;
    const auto start = std::chrono::steady_clock::now();
    for (const char* fen : BENCH_FENS) {
        search->clear();
        search->tt.clear();
        search->pos.set_fen(fen);
        search->pos.record_hash();
        const SearchResult r = search->search(BENCH_DEPTH, NO_LIMIT_MS, NO_LIMIT_MS);
        total += r.nodes;
        std::cout << "score " << r.score << "  nodes " << r.nodes << "  best " << r.best_move.to_uci()
                  << "  " << fen << "\n";
    }
    const int64_t ms = elapsed_ms(start);
    std::cout << "\nDepth: " << BENCH_DEPTH << "\nTotal nodes: " << total
              << "\nTime: " << ms << " ms\nNPS: " << per_second(total, ms) << "\n";
    return 0;
}

int run_perft(int depth, const std::string& fen) {
    Position pos;
    if (depth < 0) { std::cerr << "perft: depth must be >= 0\n"; return 1; }
    if (!pos.set_fen(fen)) { std::cerr << "perft: invalid FEN\n"; return 1; }
    const auto start = std::chrono::steady_clock::now();
    const uint64_t nodes = MoveGen::perft(pos, depth);
    const int64_t ms = elapsed_ms(start);
    std::cout << "perft(" << depth << ") = " << nodes << " (" << ms << " ms, "
              << per_second(nodes, ms) << " nps)\n";
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    const std::string arg = argc > 1 ? argv[1] : "";
    if (arg == "bench" || arg == "--bench" || arg == "-b") return run_bench();
    if (arg == "--perft" || arg == "-p")
        return run_perft(argc > 2 ? std::atoi(argv[2]) : 5, argc > 3 ? argv[3] : UCIEngine::START_FEN);
    if (arg == "datagen" && argc >= 4) {
        DatagenOptions opt;
        opt.out_path = argv[2];
        opt.positions = std::strtoull(argv[3], nullptr, 10);
        if (argc > 4) opt.threads = std::atoi(argv[4]);
        if (argc > 5) opt.nodes = std::strtoull(argv[5], nullptr, 10);
        if (argc > 6) opt.eval_file = argv[6];
        return run_datagen(opt);
    }
    if (!arg.empty()) {
        const bool help = arg == "--help" || arg == "-h";
        (help ? std::cout : std::cerr)
            << "Usage:\n"
               "  klystron                        UCI mode\n"
               "  klystron bench                  fixed-depth benchmark\n"
               "  klystron --perft <depth> [fen]  move-generation node count\n"
               "  klystron datagen <file> <positions> [threads] [nodes] [network]\n"
               "                                  self-play positions for training\n";
        return help ? 0 : 1;
    }
    auto engine = std::make_unique<UCIEngine>();
    engine->run();
    return 0;
}
