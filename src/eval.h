#pragma once
#include "board.h"

namespace ce {

struct Evaluator {
    [[nodiscard]] static int evaluate(const Position& pos);
};

} // namespace ce
