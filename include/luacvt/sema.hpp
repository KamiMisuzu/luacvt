#pragma once

#include "luacvt/ast.hpp"

namespace luacvt {

class Sema {
public:
    void analyze(Chunk& chunk);
};

}  // namespace luacvt
