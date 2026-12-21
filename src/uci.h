#pragma once
#include "search.h"
#include <iosfwd>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ce {

struct UCIEngine {
    static constexpr const char* VERSION = "3.0";
    static constexpr const char* START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    static constexpr int DEFAULT_HASH_MB = 256, MAX_HASH_MB = 65536, MAX_THREADS = 256;

    Search search;
    std::vector<std::unique_ptr<Search>> helpers;
    Position pos;

    UCIEngine();
    ~UCIEngine();

    void run();
    void handle_command(const std::string& cmd);

    void parse_position(std::istringstream& iss);
    void parse_setoption(std::istringstream& iss);

private:
    bool running = false;
    bool chess960 = false;
    std::thread search_thread;
    std::mutex out_mutex;

    void send(const std::string& text);
    void stop_search();
    void set_root(const std::string& fen);
    void apply_moves(std::istringstream& iss);
    void parse_go(std::istringstream& iss);
    void emit_info(const SearchResult& r);
    // Waits for stop after go infinite, and for stop or ponderhit after go ponder.
    void send_bestmove(Move best, Move reply, bool infinite);
    void set_threads(int n);
};

} // namespace ce
