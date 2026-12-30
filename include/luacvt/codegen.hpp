#pragma once

#include "luacvt/ast.hpp"

#include <string>
#include <utility>
#include <vector>

namespace luacvt {

struct CodeGenModule {
    const Chunk* chunk = nullptr;
    std::string name;
};

class CodeGen {
public:
    std::string emit(const Chunk& chunk, const std::string& source_name = "chunk");
    std::string emit_project(const std::vector<CodeGenModule>& modules,
                             const std::string& entry_name,
                             const std::string& script_dir);
};

}  // namespace luacvt
