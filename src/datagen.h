#pragma once
#include <cstdint>
#include <string>

namespace ce {

struct DatagenOptions {
    std::string out_path;
    uint64_t positions = 0;     // stop after writing this many
    int threads = 1;
    uint64_t nodes = 5000;      // soft node limit per move
    std::string eval_file;      // empty: the built-in network, or the HCE
    uint64_t seed = 0;          // 0: from the clock
};

// Self-play games for training a network. Each line is
// "<fen> | <score> | <result>", with the score in centipawns and the result
// 1.0, 0.5 or 0.0, both from White's side.
int run_datagen(const DatagenOptions& opt);

} // namespace ce
