#include "nnue.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#if defined(__AVX2__)
#include <immintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

// A default network, when the build names one, is linked into the binary so
// that the engine is a single file.
#if defined(KLYSTRON_NET)
#if defined(__APPLE__)
#define NET_SECTION ".section __TEXT,__const\n"
#define NET_SYMBOL(name) "_" name
#else
#define NET_SECTION ".section .rodata\n"
#define NET_SYMBOL(name) name
#endif
__asm__(NET_SECTION
        ".balign 64\n"
        ".globl " NET_SYMBOL("klystron_net") "\n" NET_SYMBOL("klystron_net") ":\n"
        ".incbin \"" KLYSTRON_NET "\"\n"
        ".globl " NET_SYMBOL("klystron_net_end") "\n" NET_SYMBOL("klystron_net_end") ":\n"
        ".byte 0\n"
        ".text\n");
extern "C" const char klystron_net[], klystron_net_end[];
#endif

namespace ce {

namespace {

// Size before bullet pads the file to a multiple of 64 bytes.
constexpr size_t NET_BYTES = (769 * NNUE::HIDDEN + NNUE::OUTPUTS * (2 * NNUE::HIDDEN + 1)) * sizeof(int16_t);

} // namespace

bool NNUE::load(const char* data, size_t size) {
    if (size < NET_BYTES || size > NET_BYTES + 63) return false;
    auto w = std::make_shared<Weights>();
    std::memcpy(w.get(), data, NET_BYTES);
    // evaluate() multiplies these by activations of up to 255 in int16.
    for (const auto& output : w->out_w)
        for (int16_t x : output)
            if (x < -128 || x > 128) return false;
    weights = std::move(w);
    return true;
}

bool NNUE::has_embedded() {
#if defined(KLYSTRON_NET)
    return true;
#else
    return false;
#endif
}

bool NNUE::load_embedded() {
#if defined(KLYSTRON_NET)
    return load(klystron_net, static_cast<size_t>(klystron_net_end - klystron_net));
#else
    return false;
#endif
}

bool NNUE::load_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::vector<char> data(NET_BYTES + 64);  // one more than any valid size
    in.read(data.data(), static_cast<std::streamsize>(data.size()));
    return load(data.data(), static_cast<size_t>(in.gcount()));
}

void NNUE::refresh(const Position& pos) {
    top = 0;
    for (int side = 0; side < 2; side++) {
        int16_t* v = stack[0].v[side];
        std::memcpy(v, weights->ft_b, sizeof(weights->ft_b));
        for (Bitboard b = pos.occupied(); b; ) {
            const int s = pop_lsb(b);
            const int16_t* f = weights->ft_w[feature(side, pos.get_piece(s), s)];
            for (int i = 0; i < HIDDEN; i++) v[i] = static_cast<int16_t>(v[i] + f[i]);
        }
    }
}

void NNUE::push(const Position& after, Move m, Piece captured) {
    const Accumulator& parent = stack[top];
    Accumulator& child = stack[++top];

    const Color us = opposite(after.side_to_move);
    const int from = m.from(), to = m.to();
    // Up to two pieces leave and two arrive.
    Piece sub_p[2], add_p[2];
    int sub_s[2], add_s[2], subs = 1, adds = 1;
    if (m.is_castle()) {
        const int king_to = Position::castle_king_to(from, to), rook_to = Position::castle_rook_to(from, to);
        sub_p[0] = make_piece(us, KING); sub_s[0] = from;
        sub_p[1] = make_piece(us, ROOK); sub_s[1] = to;
        add_p[0] = sub_p[0]; add_s[0] = king_to;
        add_p[1] = sub_p[1]; add_s[1] = rook_to;
        subs = adds = 2;
    } else {
        add_p[0] = after.get_piece(to); add_s[0] = to;
        sub_p[0] = m.is_promo() ? make_piece(us, PAWN) : add_p[0]; sub_s[0] = from;
        if (captured != NONE) {
            sub_p[1] = captured;
            sub_s[1] = m.is_ep() ? to ^ 8 : to;
            subs = 2;
        }
    }

    for (int side = 0; side < 2; side++) {
        const int16_t* in = parent.v[side];
        int16_t* __restrict out = child.v[side];
        auto col = [&](Piece p, int s) { return weights->ft_w[feature(side, p, s)]; };
        const int16_t *a0 = col(add_p[0], add_s[0]), *s0 = col(sub_p[0], sub_s[0]);
        if (subs == 1) {
            for (int i = 0; i < HIDDEN; i++) out[i] = static_cast<int16_t>(in[i] + a0[i] - s0[i]);
        } else if (adds == 1) {
            const int16_t* s1 = col(sub_p[1], sub_s[1]);
            for (int i = 0; i < HIDDEN; i++) out[i] = static_cast<int16_t>(in[i] + a0[i] - s0[i] - s1[i]);
        } else {
            const int16_t *a1 = col(add_p[1], add_s[1]), *s1 = col(sub_p[1], sub_s[1]);
            for (int i = 0; i < HIDDEN; i++)
                out[i] = static_cast<int16_t>(in[i] + a0[i] + a1[i] - s0[i] - s1[i]);
        }
    }
}

// Sum of clamp(v)^2 * w over one half of the hidden layer. clamp(v) * w fits
// in int16, which load() checks, so only the second product needs int32.
static int64_t screlu_dot(const int16_t* v, const int16_t* w) {
#if defined(__AVX2__)
    const __m256i zero = _mm256_setzero_si256(), qa = _mm256_set1_epi16(NNUE::QA);
    __m256i acc = _mm256_setzero_si256();
    for (int i = 0; i < NNUE::HIDDEN; i += 16) {
        const __m256i x = _mm256_min_epi16(_mm256_max_epi16(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(v + i)), zero), qa);
        const __m256i xw = _mm256_mullo_epi16(x, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(w + i)));
        acc = _mm256_add_epi32(acc, _mm256_madd_epi16(xw, x));
    }
    // The lanes fit in int32, their sum may not.
    alignas(32) int32_t lanes[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(lanes), acc);
    int64_t sum = 0;
    for (int32_t x : lanes) sum += x;
    return sum;
#elif defined(__ARM_NEON)
    const int16x8_t zero = vdupq_n_s16(0), qa = vdupq_n_s16(NNUE::QA);
    int32x4_t acc = vdupq_n_s32(0);
    for (int i = 0; i < NNUE::HIDDEN; i += 8) {
        const int16x8_t x = vminq_s16(vmaxq_s16(vld1q_s16(v + i), zero), qa);
        const int16x8_t xw = vmulq_s16(x, vld1q_s16(w + i));
        acc = vmlal_s16(acc, vget_low_s16(xw), vget_low_s16(x));
        acc = vmlal_high_s16(acc, xw, x);
    }
    return vaddlvq_s32(acc);
#else
    int64_t sum = 0;
    for (int i = 0; i < NNUE::HIDDEN; i++) {
        const int x = std::clamp<int>(v[i], 0, NNUE::QA);
        sum += x * x * w[i];
    }
    return sum;
#endif
}

int NNUE::evaluate(const Position& pos) const {
    const Accumulator& acc = stack[top];
    const int k = output(pos);
    const int64_t sum = screlu_dot(acc.v[pos.side_to_move], weights->out_w[k])
                      + screlu_dot(acc.v[opposite(pos.side_to_move)], weights->out_w[k] + HIDDEN);
    const int64_t out = (sum / QA + weights->out_b[k]) * SCALE / (QA * QB);
    return static_cast<int>(std::clamp<int64_t>(out, -20000, 20000));  // clear of mate scores
}

} // namespace ce
