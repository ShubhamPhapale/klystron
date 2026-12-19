#include "uci.h"
#include "syzygy.h"
#include <algorithm>
#include <chrono>
#include <climits>
#include <iostream>
#include <sstream>

namespace ce {

UCIEngine::UCIEngine() {
    search.set_tt_size(DEFAULT_HASH_MB);
    search.clear();
    search.nnue.load_embedded();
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
        send(std::string("id name Klystron ") + VERSION + "\n"
             "id author Shubham Phapale\n"
             "option name Hash type spin default " + std::to_string(DEFAULT_HASH_MB)
             + " min 1 max " + std::to_string(MAX_HASH_MB) + "\n"
             "option name MoveOverhead type spin default 100 min 0 max 10000\n"
             "option name Threads type spin default 1 min 1 max " + std::to_string(MAX_THREADS) + "\n"
             "option name Ponder type check default false\n"
             "option name Clear Hash type button\n"
             "option name SyzygyPath type string default <empty>\n"
             "option name UCI_Chess960 type check default false\n"
             "option name UseNNUE type check default true\n"
             "option name EvalFile type string default <embedded>\n"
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
    } else if (command == "ponderhit") {
        search.ponderhit();
    } else if (command == "setoption") {
        stop_search();
        parse_setoption(iss);
    } else if (command == "ucinewgame") {
        stop_search();
        search.clear();
        for (auto& h : helpers) h->clear();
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
        const Move* const m = std::find_if(begin, end, [&](Move x) { return x.to_uci(chess960) == token; });
        if (m == end) {
            std::cerr << "klystron: illegal move in position: " << token << std::endl;
            return;
        }
        pos.make_move(*m);
        pos.record_hash();
    }
}

void UCIEngine::parse_go(std::istringstream& iss) {
    const auto go_start = std::chrono::high_resolution_clock::now();
    int movetime = 0, depth = 0, moves_to_go = 0;
    int wtime = 0, btime = 0, winc = 0, binc = 0;
    uint64_t node_limit = 0;
    bool infinite = false, ponder = false, is_clock = false;

    for (std::string token; iss >> token; ) {
        if (token == "movetime") iss >> movetime;
        else if (token == "depth") iss >> depth;
        else if (token == "nodes") iss >> node_limit;
        else if (token == "movestogo") iss >> moves_to_go;
        else if (token == "wtime") { iss >> wtime; is_clock = true; }
        else if (token == "btime") { iss >> btime; is_clock = true; }
        else if (token == "winc") iss >> winc;
        else if (token == "binc") iss >> binc;
        else if (token == "infinite") infinite = true;
        else if (token == "ponder") ponder = true;
    }

    const int overhead = search.tm.move_overhead;
    int soft = INT_MAX, hard = INT_MAX;
    if (movetime > 0) {
        is_clock = false;
        soft = hard = movetime;
    } else if (is_clock) {
        int non_pawn_mat = 0;
        for (int pt = KNIGHT; pt < KING; pt++) non_pawn_mat += popcount(pos.piece_type_bb[pt]) * PV[pt];
        const int ply_num = (pos.fullmove - 1) * 2 + pos.side_to_move;
        TimeManager::calculate(wtime, btime, winc, binc, moves_to_go, pos.side_to_move,
                               soft, hard, overhead, non_pawn_mat, ply_num);
        const int our_time = pos.side_to_move == WHITE ? wtime : btime;
        hard = std::clamp(hard, 1, std::max(our_time - overhead, 1));
        soft = std::clamp(static_cast<int>(soft * TimeManager::position_stretch(pos)), 1, hard);
    }

    // Clearing the stop flag before the worker starts means a stop right after
    // go is not lost.
    search.clear_stop();
    search.set_pondering(ponder);

    // In the tablebases the root move is known. go infinite still searches,
    // since it may not answer before stop.
    int wdl = syzygy::DRAW;
    if (const Move tb = infinite ? NULL_MOVE : syzygy::probe_root(pos, wdl); !tb.is_null()) {
        const int score = wdl == syzygy::WIN ? Search::TB_WIN : wdl == syzygy::LOSS ? -Search::TB_WIN : 0;
        send("info depth 1 score cp " + std::to_string(score) + " nodes 0 pv " + tb.to_uci(chess960));
        search_thread = std::thread([this, tb] { send_bestmove(tb, NULL_MOVE, false); });
        return;
    }

    search.pos = pos;
    search.node_limit = node_limit;
    search.tm.start_time = go_start;
    search.tm.timed_game = is_clock;
    search.on_iteration = [this](const SearchResult& r) { emit_info(r); };
    search.tt.new_search();
    for (auto& h : helpers) {
        h->pos = pos;
        h->nnue.share(search.nnue);
        h->use_nnue = search.use_nnue;
        h->tm.start_time = go_start;
        h->clear_stop();
    }

    const int max_depth = depth > 0 ? depth : Search::MAX_PLY;
    search_thread = std::thread([this, max_depth, soft, hard, overhead, infinite] {
        // Lazy SMP: helpers search the same root and only share the TT.
        std::vector<std::thread> workers;
        for (auto& h : helpers)
            workers.emplace_back([&h] { h->search(Search::MAX_PLY, INT_MAX, INT_MAX, 0, true); });
        const SearchResult res = search.search(max_depth, soft, hard, overhead, true);
        for (auto& h : helpers) h->stop();
        for (auto& w : workers) w.join();
        send_bestmove(res.best_move, res.pv.size() > 1 ? res.pv[1] : NULL_MOVE, infinite);
    });
}

void UCIEngine::send_bestmove(Move best, Move reply, bool infinite) {
    while ((infinite || search.pondering()) && !search.stop_requested())
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    std::string text = "bestmove " + (best.is_null() ? "0000" : best.to_uci(chess960));
    if (!reply.is_null()) text += " ponder " + reply.to_uci(chess960);
    send(text);
}

void UCIEngine::emit_info(const SearchResult& r) {
    const int ms = search.tm.elapsed_ms();
    uint64_t nodes = r.nodes;
    for (const auto& h : helpers) nodes += h->nodes_searched();
    const uint64_t nps = ms > 0 ? nodes * 1000 / static_cast<uint64_t>(ms) : 0;
    const int abs_score = r.score < 0 ? -r.score : r.score;
    std::ostringstream out;
    out << "info depth " << r.depth << " seldepth " << r.seldepth << " score ";
    if (abs_score > TranspositionTable::MATE_BOUND) {
        const int moves = std::max((MATE - abs_score + 1) / 2, 1);  // plies -> full moves
        out << "mate " << (r.score > 0 ? moves : -moves);
    } else {
        out << "cp " << r.score;
    }
    out << " nodes " << nodes << " nps " << nps << " time " << ms << " pv";
    for (Move m : r.pv) out << ' ' << m.to_uci(chess960);
    send(out.str());
}

// setoption name <name> [value <value>]; both may contain spaces.
void UCIEngine::parse_setoption(std::istringstream& iss) {
    std::string token, name, value;
    iss >> token;
    while (iss >> token && token != "value") name += (name.empty() ? "" : " ") + token;
    while (iss >> token) value += (value.empty() ? "" : " ") + token;

    int n = 0;
    const bool numeric = !value.empty() && (std::istringstream(value) >> n);
    if (name == "Hash" && numeric) search.set_tt_size(std::clamp(n, 1, MAX_HASH_MB));
    else if (name == "MoveOverhead" && numeric) search.tm.move_overhead = std::clamp(n, 0, 10000);
    else if (name == "Threads" && numeric) set_threads(std::clamp(n, 1, MAX_THREADS));
    else if (name == "Clear Hash") search.tt.clear();
    else if (name == "UCI_Chess960") chess960 = value == "true";
    else if (name == "UseNNUE" || name == "EvalFile") {
        if (name == "UseNNUE") search.use_nnue = value == "true";
        else if (value == "<embedded>" ? !search.nnue.load_embedded() && NNUE::has_embedded()
                                       : !search.nnue.load_file(value))
            send("info string Cannot load EvalFile " + value + ", keeping the current network");
        // Scores in the table came from the other evaluation.
        search.tt.clear();
    }
    else if (name == "SyzygyPath") {
        const int n_pieces = syzygy::init(value.empty() ? "<empty>" : value);
        send("info string Syzygy tables for up to " + std::to_string(n_pieces) + " pieces");
    }
}

void UCIEngine::set_threads(int n) {
    helpers.clear();
    for (int i = 1; i < n; i++) {
        helpers.push_back(std::make_unique<Search>(search.tt));
        helpers.back()->clear();
    }
}

} // namespace ce
