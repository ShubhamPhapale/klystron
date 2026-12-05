#include "movegen.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

using namespace ce;

namespace {

constexpr const char* START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

int run_perft(int depth, const std::string& fen) {
    Position pos;
    if (depth < 0) { std::cerr << "perft: depth must be >= 0\n"; return 1; }
    if (!pos.set_fen(fen)) { std::cerr << "perft: invalid FEN\n"; return 1; }
    const auto start = std::chrono::steady_clock::now();
    const uint64_t nodes = MoveGen::perft(pos, depth);
    const int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    std::cout << "perft(" << depth << ") = " << nodes << " (" << ms << " ms)\n";
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    const std::string arg = argc > 1 ? argv[1] : "";
    if (arg == "--perft" || arg == "-p")
        return run_perft(argc > 2 ? std::atoi(argv[2]) : 5, argc > 3 ? argv[3] : START_FEN);
    std::cerr << "Usage: klystron --perft <depth> [fen]\n";
    return 1;
}
