#include "uci.h"
#include <algorithm>
#include <chrono>
#include <climits>
#include <iostream>
#include <sstream>

namespace ce {

UCIEngine::UCIEngine() {
    search.set_tt_size(DEFAULT_HASH_MB);
    search.clear();
    set_root(START_FEN);
}

UCIEngine::~UCIEngine() { stop_search(); }

void UCIEngine::send(const std::string& text) {
    std::lock_guard<std::mutex> lock(out_mutex);
    std::cout << text << '\n' << std::flush;
}

void UCIEngine::stop_search() {
    if (!search_thread.joinable()) return;
    search.stop();
    search_thread.join();
}

void UCIEngine::run() {
    running = true;
    for (std::string line; running && std::getline(std::cin, line); ) handle_command(line);
}

void UCIEngine::handle_command(const std::string& cmd) {
    std::istringstream iss(cmd);
    std::string command;
    iss >> command;

    if (command == "uci") {
        send("id name klystron\n"
             "id author Shubham Phapale\n"
             "option name Hash type spin default " + std::to_string(DEFAULT_HASH_MB)
             + " min 1 max " + std::to_string(MAX_HASH_MB) + "\n"
             "uciok");
    } else if (command == "isready") {
        send("readyok");
    } else if (command == "position") {
        stop_search();
        parse_position(iss);
    } else if (command == "go") {
        stop_search();
        parse_go(iss);
    } else if (command == "stop") {
        search.stop();  // the worker prints bestmove
    } else if (command == "setoption") {
        stop_search();
        parse_setoption(iss);
    } else if (command == "ucinewgame") {
        stop_search();
        search.clear();
        search.tt.clear();
        set_root(START_FEN);
    } else if (command == "quit") {
        stop_search();
        running = false;
    }
}

void UCIEngine::set_root(const std::string& fen) {
    if (!pos.set_fen(fen)) {
        std::cerr << "klystron: invalid FEN: " << fen << std::endl;
        pos.set_fen(START_FEN);
    }
    pos.record_hash();
}

void UCIEngine::parse_position(std::istringstream& iss) {
    std::string token, fen;
    iss >> token;
    if (token == "startpos") {
        fen = START_FEN;
        iss >> token;  // "moves", if present
    } else if (token == "fen") {
        while (iss >> token && token != "moves") fen += (fen.empty() ? "" : " ") + token;
    } else {
        return;
    }
    set_root(fen);
    if (token == "moves") apply_moves(iss);
}

// Stops at the first illegal move.
void UCIEngine::apply_moves(std::istringstream& iss) {
    for (std::string token; iss >> token; ) {
        MoveList ml;
        MoveGen::generate_legal(pos, ml);
        const Move* const begin = ml.moves;
        const Move* const end = begin + ml.size();
        const Move* const m = std::find_if(begin, end, [&](Move x) { return x.to_uci() == token; });
        if (m == end) {
            std::cerr << "klystron: illegal move in position: " << token << std::endl;
            return;
        }
        pos.make_move(*m);
        pos.record_hash();
    }
}

void UCIEngine::parse_go(std::istringstream& iss) {
    int movetime = 0, depth = 0;
    int wtime = 0, btime = 0, winc = 0, binc = 0;
    uint64_t node_limit = 0;
    bool infinite = false;

    for (std::string token; iss >> token; ) {
        if (token == "movetime") iss >> movetime;
        else if (token == "depth") iss >> depth;
        else if (token == "nodes") iss >> node_limit;
        else if (token == "wtime") iss >> wtime;
        else if (token == "btime") iss >> btime;
        else if (token == "winc") iss >> winc;
        else if (token == "binc") iss >> binc;
        else if (token == "infinite") infinite = true;
    }

    int soft = INT_MAX, hard = INT_MAX;
    const int our_time = pos.side_to_move == WHITE ? wtime : btime;
    const int our_inc = pos.side_to_move == WHITE ? winc : binc;
    if (movetime > 0) {
        soft = hard = movetime;
    } else if (our_time > 0) {
        // A thirtieth of the clock plus half the increment.
        hard = std::max(std::min(our_time / 30 + our_inc / 2, our_time / 2) - 50, 1);
        soft = std::max(hard / 2, 1);
    }

    // Set up everything before the worker starts. Clearing the stop flag here
    // means a stop right after go is not lost.
    search.pos = pos;
    search.node_limit = node_limit;
    search.on_iteration = [this](const SearchResult& r) { emit_info(r); };
    search.clear_stop();

    const int max_depth = depth > 0 ? depth : Search::MAX_PLY;
    search_thread = std::thread([this, max_depth, soft, hard, infinite] {
        const SearchResult res = search.search(max_depth, soft, hard);
        // go infinite waits for stop
        while (infinite && !search.stop_requested())
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        send("bestmove " + (res.best_move.is_null() ? "0000" : res.best_move.to_uci()));
    });
}

void UCIEngine::emit_info(const SearchResult& r) {
    const int ms = search.elapsed_ms();
    const uint64_t nps = ms > 0 ? r.nodes * 1000 / static_cast<uint64_t>(ms) : 0;
    const int abs_score = r.score < 0 ? -r.score : r.score;
    std::ostringstream out;
    out << "info depth " << r.depth << " seldepth " << r.seldepth << " score ";
    if (abs_score > TranspositionTable::MATE_BOUND) {
        const int moves = std::max((MATE - abs_score + 1) / 2, 1);  // plies -> full moves
        out << "mate " << (r.score > 0 ? moves : -moves);
    } else {
        out << "cp " << r.score;
    }
    out << " nodes " << r.nodes << " nps " << nps << " time " << ms << " pv";
    for (Move m : r.pv) out << ' ' << m.to_uci();
    send(out.str());
}

void UCIEngine::parse_setoption(std::istringstream& iss) {
    std::string token, name;
    int value = 0;
    iss >> token >> name >> token;  // "name <id> value"
    if (!(iss >> value)) return;
    if (name == "Hash") search.set_tt_size(std::clamp(value, 1, MAX_HASH_MB));
}

} // namespace ce
