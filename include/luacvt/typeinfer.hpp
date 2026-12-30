#pragma once

#include "luacvt/ast.hpp"

namespace luacvt {

class TypeInfer {
public:
    void analyze(Chunk& chunk);
};

}  // namespace luacvt
