#pragma once

#include <string>

namespace luacvt {

struct CompileOptions {
    std::string input_path;
    std::string output_path;
    std::string project_dir;
    std::string entry_name;
    std::string program_path;
    std::string cc;
    std::string host_path;
    bool dump_tokens = false;
    bool dump_ast = false;
    bool dump_ir = false;
    bool build = false;
    bool dll = false;
    bool keep_c = false;
};

class Compiler {
public:
    int run(const CompileOptions& options);
};

}  // namespace luacvt
