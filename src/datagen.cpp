#include "datagen.h"
#include "search.h"
#include "uci.h"
#include <atomic>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cstdio>
#include <iostream>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

namespace ce {

namespace {

constexpr int OPENING_PLIES = 8;        // random moves, plus one half the time
constexpr int OPENING_MAX_SCORE = 1000; // drop openings that are already lost
constexpr int WIN_SCORE = 2000, WIN_PLIES = 4;
constexpr int DRAW_SCORE = 10, DRAW_PLIES = 10, DRAW_FROM_PLY = 80;
constexpr int MAX_GAME_PLIES = 400;
constexpr int RECORD_MAX_SCORE = 10000;

// Times the current position has occurred since the last irreversible move.
int occurrences(const Position& pos) {
    int count = 0;
    const int n = pos.hash_count < Position::HISTORY_SIZE ? pos.hash_count : Position::HISTORY_SIZE;
    for (int step = 1; step <= n; step++) {
        const int idx = (pos.hash_count - step) % Position::HISTORY_SIZE;
        if (pos.hash_history[idx] == pos.zobrist_hash) count++;
        if (pos.halfmove_history[idx] == 0) break;
    }
    return count;
}

struct Shared {
    Shared(const DatagenOptions& o, std::FILE* f) : opt(o), out(f) {}
    const DatagenOptions& opt;
    std::FILE* out;
    std::mutex out_mutex;
    std::atomic<uint64_t> written{0}, games{0};
    std::atomic<bool> done{false};
};

class Worker {
public:
    Worker(Shared& shared, const NNUE& net, bool use_net, uint64_t seed)
        : sh(shared), rng(seed), search(std::make_unique<Search>()) {
        search->set_tt_size(16);
        search->nnue.share(net);
        search->use_nnue = use_net;
        search->tm.timed_game = false;
        search->soft_node_limit = sh.opt.nodes;
        search->node_limit = sh.opt.nodes * 20;
    }

    void run() {
        while (!sh.done.load(std::memory_order_relaxed)) {
            std::string lines;
            const uint64_t n = play_game(lines);
            if (n == 0) continue;
            std::lock_guard lock(sh.out_mutex);
            if (sh.done.load()) break;
            std::fwrite(lines.data(), 1, lines.size(), sh.out);
            std::fflush(sh.out);
            sh.games++;
            if (sh.written.fetch_add(n) + n >= sh.opt.positions) sh.done = true;
        }
    }

private:
    Shared& sh;
    std::mt19937_64 rng;
    std::unique_ptr<Search> search;

    SearchResult think(const Position& pos) {
        search->pos = pos;
        search->clear_stop();
        search->tt.new_search();
        return search->search(Search::MAX_PLY, INT_MAX, INT_MAX, 0);
    }

    // Plays one game and appends its positions. Returns how many.
    uint64_t play_game(std::string& lines) {
        Position pos;
        pos.set_fen(UCIEngine::START_FEN);
        pos.record_hash();

        const int random_plies = OPENING_PLIES + static_cast<int>(rng() & 1);
        for (int i = 0; i < random_plies; i++) {
            MoveList ml;
            MoveGen::generate_legal(pos, ml);
            if (ml.size() == 0) return 0;
            pos.make_move(ml[static_cast<int>(rng() % static_cast<uint64_t>(ml.size()))]);
            pos.record_hash();
        }
        MoveList ml;
        MoveGen::generate_legal(pos, ml);
        if (ml.size() == 0) return 0;

        search->clear();
        search->tt.clear();
        if (std::abs(think(pos).score) > OPENING_MAX_SCORE) return 0;

        struct Entry { std::string fen; int score; };
        std::vector<Entry> entries;
        double result = 0.5;
        int win_run = 0, loss_run = 0, draw_run = 0;
        for (int ply = 0;; ply++) {
            MoveGen::generate_legal(pos, ml);
            if (ml.size() == 0) {
                if (pos.in_check()) result = pos.side_to_move == WHITE ? 0.0 : 1.0;
                break;
            }
            if (pos.halfmove >= 100 || pos.is_insufficient_material() || occurrences(pos) >= 3
                || ply >= MAX_GAME_PLIES)
                break;

            const SearchResult r = think(pos);
            const int white = pos.side_to_move == WHITE ? r.score : -r.score;
            const Move m = r.best_move;

            if (!pos.in_check() && !m.is_tactical() && !m.is_promo() && std::abs(r.score) <= RECORD_MAX_SCORE)
                entries.push_back({pos.to_fen(), white});

            // Adjudicate clear results.
            win_run = white >= WIN_SCORE ? win_run + 1 : 0;
            loss_run = white <= -WIN_SCORE ? loss_run + 1 : 0;
            draw_run = ply >= DRAW_FROM_PLY && std::abs(white) <= DRAW_SCORE ? draw_run + 1 : 0;
            if (win_run >= WIN_PLIES) { result = 1.0; break; }
            if (loss_run >= WIN_PLIES) { result = 0.0; break; }
            if (draw_run >= DRAW_PLIES) break;

            pos.make_move(m);
            pos.record_hash();
        }

        const char* res = result == 1.0 ? "1.0" : result == 0.0 ? "0.0" : "0.5";
        for (const Entry& e : entries)
            lines += e.fen + " | " + std::to_string(e.score) + " | " + res + "\n";
        return entries.size();
    }
};

} // namespace

int run_datagen(const DatagenOptions& opt) {
    if (opt.positions == 0 || opt.threads < 1 || opt.nodes == 0) {
        std::cerr << "datagen: positions, threads and nodes must be positive\n";
        return 1;
    }
    NNUE net(1);
    bool use_net = false;
    if (!opt.eval_file.empty()) {
        if (!net.load_file(opt.eval_file)) {
            std::cerr << "datagen: cannot load " << opt.eval_file << "\n";
            return 1;
        }
        use_net = true;
    } else {
        use_net = net.load_embedded();
    }

    std::FILE* out = std::fopen(opt.out_path.c_str(), "a");
    if (!out) {
        std::cerr << "datagen: cannot open " << opt.out_path << "\n";
        return 1;
    }
    const uint64_t seed = opt.seed ? opt.seed
        : static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    std::cout << "datagen: " << opt.positions << " positions, " << opt.threads << " threads, "
              << opt.nodes << " nodes, " << (use_net ? "network" : "HCE") << ", seed " << seed << std::endl;

    Shared shared(opt, out);
    std::vector<std::unique_ptr<Worker>> workers;
    std::seed_seq seq{seed};
    std::vector<uint64_t> seeds(static_cast<size_t>(opt.threads));
    seq.generate(seeds.begin(), seeds.end());
    for (int i = 0; i < opt.threads; i++)
        workers.push_back(std::make_unique<Worker>(shared, net, use_net, seeds[static_cast<size_t>(i)]));

    const auto start = std::chrono::steady_clock::now();
    std::vector<std::thread> threads;
    for (auto& w : workers) threads.emplace_back([&w] { w->run(); });

    auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
    while (!shared.done.load()) {
        for (int i = 0; i < 100 && !shared.done.load(); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const uint64_t n = shared.written.load();
        std::cout << "datagen: " << n << " positions, " << shared.games.load() << " games, "
                  << static_cast<uint64_t>(n / std::max(elapsed(), 1e-9)) << " pos/s" << std::endl;
    }
    for (auto& t : threads) t.join();
    std::fclose(out);
    std::cout << "datagen: done, " << shared.written.load() << " positions in "
              << static_cast<int>(elapsed()) << " s" << std::endl;
    return 0;
}

} // namespace ce
