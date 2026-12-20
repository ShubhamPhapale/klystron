#pragma once
// A (768 -> HIDDEN)x2 -> OUTPUTS network with SCReLU, in bullet's quantised format.
// The number of pieces on the board picks the output.
// The hidden layer is updated per move, since a move changes at most four inputs.
#include "board.h"
#include <memory>
#include <string>
#include <vector>

namespace ce {

struct NNUE {
    static constexpr int HIDDEN = 256, OUTPUTS = 8;
    static constexpr int QA = 255, QB = 64;
    static constexpr int SCALE = 350;  // training uses 400

    struct alignas(64) Weights {
        int16_t ft_w[768][HIDDEN];  // one column per input
        int16_t ft_b[HIDDEN];
        int16_t out_w[OUTPUTS][2 * HIDDEN];  // side to move first
        int16_t out_b[OUTPUTS];
    };
    struct alignas(64) Accumulator { int16_t v[2][HIDDEN]; };  // one row per perspective

    explicit NNUE(int max_ply) : stack(static_cast<size_t>(max_ply)) {}

    // False, and the current network kept, if the data is not a network.
    bool load_embedded();
    bool load_file(const std::string& path);
    static bool has_embedded();
    // Helper threads use the main thread's weights.
    void share(const NNUE& other) { weights = other.weights; }
    void unload() { weights.reset(); }
    [[nodiscard]] bool loaded() const { return weights != nullptr; }

    void refresh(const Position& pos);  // restart the stack from this position
    // Follow move m, given the position after it and the piece it captured.
    void push(const Position& after, Move m, Piece captured);
    void pop() { top--; }

    [[nodiscard]] int evaluate(const Position& pos) const;  // centipawns, side to move's view
    [[nodiscard]] const Accumulator& current() const { return stack[top]; }

    // Input index of piece p on s. Each side sees its own pieces first and the
    // board from its own end.
    static int feature(int perspective, Piece p, int s) {
        return (color_of(p) ^ perspective) * 384 + type_of(p) * 64 + (perspective == WHITE ? s : s ^ 56);
    }

    // Bullet's MaterialCount: equal ranges of the piece count.
    static int output(const Position& pos) {
        return (popcount(pos.occupied()) - 2) / ((32 + OUTPUTS - 1) / OUTPUTS);
    }

private:
    bool load(const char* data, size_t size);

    std::shared_ptr<const Weights> weights;
    std::vector<Accumulator> stack;
    size_t top = 0;
};

} // namespace ce
