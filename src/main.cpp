#include "luacvt/compiler.hpp"

#include <iostream>
#include <string>

namespace {

void print_usage() {
    std::cerr
        << "LuaCvt - transpile Lua source to C source\n"
        << "Usage:\n"
        << "  luacvt <input.lua> [-o output.c] [--dump-tokens] [--dump-ast] [--dump-ir]\n"
        << "  luacvt --project <dir> --entry <file.lua> [-o output.c]\n";
}

}  // namespace

int main(int argc, char** argv) {
    luacvt::CompileOptions options;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage();
            return 0;
        }
        if (arg == "-o") {
            if (i + 1 >= argc) {
                print_usage();
                return 1;
            }
            options.output_path = argv[++i];
            continue;
        }
        if (arg == "--project") {
            if (i + 1 >= argc) {
                print_usage();
                return 1;
            }
            options.project_dir = argv[++i];
            continue;
        }
        if (arg == "--entry") {
            if (i + 1 >= argc) {
                print_usage();
                return 1;
            }
            options.entry_name = argv[++i];
            continue;
        }
        if (arg == "--dump-tokens") {
            options.dump_tokens = true;
            continue;
        }
        if (arg == "--dump-ast") {
            options.dump_ast = true;
            continue;
        }
        if (arg == "--dump-ir") {
            options.dump_ir = true;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            std::cerr << "unknown option: " << arg << "\n";
            return 1;
        }
        if (options.input_path.empty()) {
            options.input_path = arg;
            continue;
        }
        std::cerr << "unexpected argument: " << arg << "\n";
        return 1;
    }

    if (options.project_dir.empty() && options.input_path.empty()) {
        print_usage();
        return 1;
    }
    return luacvt::Compiler().run(options);
}
