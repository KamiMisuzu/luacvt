#pragma once

#include <string>

namespace luacvt {

struct CompileOptions {
    std::string input_path;
    std::string output_path;
    std::string project_dir;
    std::string entry_name;
    bool dump_tokens = false;
    bool dump_ast = false;
    bool dump_ir = false;
};

class Compiler {
public:
    int run(const CompileOptions& options);
};

}  // namespace luacvt
