#include "luacvt/compiler.hpp"

#include "luacvt/codegen.hpp"
#include "luacvt/common.hpp"
#include "luacvt/ir.hpp"
#include "luacvt/lexer.hpp"
#include "luacvt/parser.hpp"
#include "luacvt/sema.hpp"
#include "luacvt/token.hpp"
#include "luacvt/typeinfer.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace luacvt {
namespace {

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open input: " + path);
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void write_file(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        throw std::runtime_error("cannot open output: " + path);
    }
    out << content;
}

std::string path_utf8(const fs::path& path) {
    const auto u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

std::string basename_of(const std::string& path) {
    return path_utf8(fs::path(path).filename());
}

Chunk compile_source(const std::string& source, const std::string& path, int first_id, int* next_id,
                     const CompileOptions& options) {
    Lexer lexer(source);
    std::vector<Token> tokens = lexer.tokenize_all();

    if (options.dump_tokens) {
        std::cout << "-- " << path << "\n";
        for (const auto& tok : tokens) {
            std::cout << tok.loc.line << ":" << tok.loc.column << "  "
                      << token_kind_name(tok.kind);
            if (!tok.lexeme.empty()) std::cout << "  " << tok.lexeme;
            std::cout << "\n";
        }
    }

    Parser parser(tokens, first_id);
    Chunk chunk = parser.parse_chunk();
    if (next_id) *next_id = parser.next_function_id();
    Sema sema;
    sema.analyze(chunk);
    TypeInfer infer;
    infer.analyze(chunk);

    if (options.dump_ast) {
        std::cout << "-- " << path << "\n" << dump_ast(chunk);
    }

    if (options.dump_ir) {
        IRModule ir = lower_to_ir(chunk);
        std::cout << "-- " << path << "\n" << dump_ir(ir);
    }
    return chunk;
}

int run_project(const CompileOptions& options) {
    fs::path dir = fs::absolute(options.project_dir);
    if (!fs::is_directory(dir)) {
        throw std::runtime_error("project dir not found: " + options.project_dir);
    }
    std::string entry = options.entry_name;
    if (entry.empty()) entry = options.input_path;
    if (entry.empty()) {
        throw std::runtime_error("project build needs --entry <file.lua>");
    }
    entry = basename_of(entry);

    std::vector<fs::path> files;
    for (const auto& item : fs::directory_iterator(dir)) {
        if (item.is_regular_file() && item.path().extension() == ".lua") {
            files.push_back(item.path());
        }
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        throw std::runtime_error("no .lua files in project dir");
    }

    std::vector<Chunk> chunks;
    std::vector<std::string> names;
    chunks.reserve(files.size());
    names.reserve(files.size());
    int next_id = 0;
    bool found_entry = false;
    for (const auto& file : files) {
        std::string name = path_utf8(file.filename());
        try {
            chunks.push_back(compile_source(read_file(file.string()), file.string(), next_id, &next_id, options));
        } catch (const CompileError& err) {
            throw CompileError(err.loc(), file.string() + ":" + err.what());
        }
        names.push_back(name);
        if (name == entry) found_entry = true;
    }
    if (!found_entry) {
        throw std::runtime_error("entry not found in project: " + entry);
    }

    if ((options.dump_tokens || options.dump_ast || options.dump_ir) && options.output_path.empty()) {
        return 0;
    }

    std::vector<CodeGenModule> modules;
    modules.reserve(chunks.size());
    for (size_t i = 0; i < chunks.size(); ++i) {
        modules.push_back(CodeGenModule{&chunks[i], names[i]});
    }
    CodeGen codegen;
    std::string c_source = codegen.emit_project(modules, entry, path_utf8(dir));
    if (options.output_path.empty()) {
        std::cout << c_source;
    } else {
        write_file(options.output_path, c_source);
    }
    return 0;
}

}  // namespace

int Compiler::run(const CompileOptions& options) {
    try {
        if (!options.project_dir.empty()) {
            return run_project(options);
        }

        std::string source = read_file(options.input_path);
        int next_id = 0;
        Chunk chunk = compile_source(source, options.input_path, 0, &next_id, options);

        if ((options.dump_tokens || options.dump_ast || options.dump_ir) && options.output_path.empty()) {
            return 0;
        }

        CodeGen codegen;
        std::string c_source = codegen.emit(chunk, options.input_path);
        if (options.output_path.empty()) {
            std::cout << c_source;
        } else {
            write_file(options.output_path, c_source);
        }
        return 0;
    } catch (const CompileError& err) {
        std::cerr << (options.project_dir.empty() ? options.input_path : options.project_dir)
                  << ":" << err.what() << "\n";
        return 1;
    } catch (const std::exception& err) {
        std::cerr << err.what() << "\n";
        return 1;
    }
}

}  // namespace luacvt
