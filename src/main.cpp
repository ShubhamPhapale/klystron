#include "movegen.h"
#include "uci.h"
#include <chrono>
#include <cstdlib>
#include <memory>
#include <iostream>
#include <string>

using namespace ce;

namespace {

int64_t elapsed_ms(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - since).count();
}

uint64_t per_second(uint64_t n, int64_t ms) { return ms > 0 ? n * 1000 / static_cast<uint64_t>(ms) : 0; }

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
    if (arg == "--perft" || arg == "-p")
        return run_perft(argc > 2 ? std::atoi(argv[2]) : 5, argc > 3 ? argv[3] : UCIEngine::START_FEN);
    if (!arg.empty()) {
        const bool help = arg == "--help" || arg == "-h";
        (help ? std::cout : std::cerr)
            << "Usage:\n"
               "  klystron                        UCI mode\n"
               "  klystron --perft <depth> [fen]  move-generation node count\n";
        return help ? 0 : 1;
    }
    auto engine = std::make_unique<UCIEngine>();
    engine->run();
    return 0;
}
