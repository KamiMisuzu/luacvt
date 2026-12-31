#include "luacvt/compiler.hpp"

#include <iostream>
#include <string>

namespace {

void print_usage() {
    std::cerr
        << "LuaCvt - compile Lua 5.4 source to C, exe, or dll\n"
        << "Usage:\n"
        << "  luacvt <input.lua> [-o output.c] [--dump-tokens] [--dump-ast] [--dump-ir]\n"
        << "  luacvt --project <dir> --entry <file.lua> [-o output.c]\n"
        << "  luacvt build <input.lua> [-o output.exe] [--dll] [--keep-c] [--cc clang] [--host host.c]\n"
        << "  luacvt build --project <dir> --entry <file.lua> [-o output.exe] [--dll] [--keep-c]\n";
}

}  // namespace

int main(int argc, char** argv) {
    luacvt::CompileOptions options;
    options.program_path = argc > 0 ? argv[0] : "";
    int start = 1;
    if (argc > 1 && std::string(argv[1]) == "build") {
        options.build = true;
        start = 2;
    }
    for (int i = start; i < argc; ++i) {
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
        if (arg == "--cc") {
            if (i + 1 >= argc) {
                print_usage();
                return 1;
            }
            options.cc = argv[++i];
            continue;
        }
        if (arg == "--host") {
            if (i + 1 >= argc) {
                print_usage();
                return 1;
            }
            options.host_path = argv[++i];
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
        if (arg == "--dll") {
            options.dll = true;
            continue;
        }
        if (arg == "--keep-c") {
            options.keep_c = true;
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
    if ((options.dll || options.keep_c || !options.cc.empty() || !options.host_path.empty()) && !options.build) {
        std::cerr << "--dll, --keep-c, --cc and --host require 'luacvt build'\n";
        return 1;
    }
    return luacvt::Compiler().run(options);
}
