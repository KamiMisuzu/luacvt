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
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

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
    fs::path out_path(path);
    if (out_path.has_parent_path()) {
        fs::create_directories(out_path.parent_path());
    }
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

std::string display_path(const fs::path& path) {
    std::error_code ec;
    fs::path abs = fs::absolute(path, ec);
    if (ec) return path_utf8(path);
    fs::path rel = fs::relative(abs, fs::current_path(), ec);
    if (!ec && !rel.empty()) {
        std::string text = path_utf8(rel);
        if (text.rfind("..", 0) != 0) return text;
    }
    return path_utf8(path.filename());
}

std::string module_name(const fs::path& dir, const fs::path& file) {
    std::error_code ec;
    fs::path rel = fs::relative(file, dir, ec);
    if (ec) return path_utf8(file.filename());
    return path_utf8(rel.generic_string());
}

bool entry_matches(const std::string& name, const std::string& entry) {
    if (name == entry) return true;
    return basename_of(name) == basename_of(entry);
}

fs::path executable_dir(const std::string& program_path) {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return fs::path(buf).parent_path();
    }
#endif
    if (!program_path.empty()) {
        std::error_code ec;
        fs::path p = fs::absolute(program_path, ec);
        if (!ec) return p.parent_path();
    }
    return fs::current_path();
}

bool has_runtime(const fs::path& root) {
    return fs::exists(root / "runtime" / "include" / "lcrt.h") &&
           fs::exists(root / "runtime" / "src" / "lcrt.c");
}

fs::path find_runtime_root(const CompileOptions& options) {
    if (const char* env = std::getenv("LUACVT_ROOT")) {
        fs::path root(env);
        if (has_runtime(root)) return fs::absolute(root);
    }
    fs::path exe_dir = executable_dir(options.program_path);
    for (fs::path cur = exe_dir; !cur.empty(); cur = cur.parent_path()) {
        if (has_runtime(cur)) return cur;
        if (cur == cur.parent_path()) break;
    }
    if (has_runtime(fs::current_path())) return fs::current_path();
    throw std::runtime_error("cannot find runtime/; set LUACVT_ROOT to the LuaCvt directory");
}

std::string find_c_compiler(const CompileOptions& options) {
    if (!options.cc.empty()) return options.cc;
    if (const char* env = std::getenv("LUACVT_CC")) {
        if (env[0]) return env;
    }
#ifdef _WIN32
    const char* names[] = {"clang.exe", "gcc.exe", "cc.exe"};
#else
    const char* names[] = {"clang", "gcc", "cc"};
#endif
    for (const char* name : names) {
#ifdef _WIN32
        char found[MAX_PATH];
        if (SearchPathA(nullptr, name, nullptr, MAX_PATH, found, nullptr)) {
            return found;
        }
#else
        std::string cmd = std::string("command -v ") + name + " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) == 0) return name;
#endif
    }
    throw std::runtime_error("need clang or gcc on PATH to build native output");
}

std::string quote_arg(const std::string& text) {
    std::string out = "\"";
    for (char c : text) {
        if (c == '"') out += "\\\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

bool compiler_is_clang(const std::string& cc) {
    std::string name = path_utf8(fs::path(cc).filename());
    for (char& c : name) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return name.find("clang") != std::string::npos;
}

void run_cc(const std::string& cmd) {
    std::cerr << "+ " << cmd << "\n";
#ifdef _WIN32
    std::string wrapped = "cmd /S /C \"" + cmd + "\"";
    int rc = std::system(wrapped.c_str());
#else
    int rc = std::system(cmd.c_str());
#endif
    if (rc != 0) throw std::runtime_error("native compile failed");
}

bool runtime_newer_than(const fs::path& root, const fs::path& dll) {
    if (!fs::exists(dll)) return true;
    auto dll_time = fs::last_write_time(dll);
    const char* files[] = {
        "lcrt.c", "lcrt_lib.c", "lcrt_tablib.c", "lcrt_pat.c", "lcrt_pack.c",
        "lcrt_eval.c", "lcrt_luaapi.c", "lcrt_host.c",
    };
    const char* official[] = {
        "ltablib.c", "lstrlib.c", "lmathlib.c", "lutf8lib.c",
        "loslib.c", "lbaselib.c",
    };
    for (const char* name : files) {
        fs::path src = root / "runtime" / "src" / name;
        if (fs::exists(src) && fs::last_write_time(src) > dll_time) return true;
    }
    for (const char* name : official) {
        fs::path src = root / "third_party" / "lua-5.4.7" / "src" / name;
        if (fs::exists(src) && fs::last_write_time(src) > dll_time) return true;
    }
    const char* headers[] = {"lua.h", "lauxlib.h", "lualib.h", "luaconf.h", "lcrt.h", "lprefix.h"};
    for (const char* name : headers) {
        fs::path hdr = root / "runtime" / "include" / name;
        if (fs::exists(hdr) && fs::last_write_time(hdr) > dll_time) return true;
    }
    return false;
}

fs::path ensure_lua54_dll(const CompileOptions& options, const fs::path& root, const std::string& cc) {
    (void)options;
    fs::path dll = root / "bin" / "lua54.dll";
    fs::path implib = root / "bin" / "liblua54.a";
    fs::create_directories(root / "bin");
    if (fs::exists(dll) && fs::exists(implib) && !runtime_newer_than(root, dll)) return dll;
    std::ostringstream cmd;
    cmd << quote_arg(cc) << " -std=c99 -O2 -shared -DLCRT_LUAAPI_BUILD -Wl,--export-all-symbols"
        << " -I " << quote_arg(path_utf8(root / "runtime" / "include"))
        << " -I " << quote_arg(path_utf8(root / "runtime" / "src"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_lib.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_tablib.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_pat.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_pack.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_eval.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_luaapi.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_host.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "ltablib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lstrlib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lmathlib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lutf8lib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "loslib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lbaselib.c"))
        << " -o " << quote_arg(path_utf8(dll))
        << " -Wl,--out-implib," << quote_arg(path_utf8(implib));
    run_cc(cmd.str());
    return dll;
}

void compile_native(const CompileOptions& options, const fs::path& c_path, const fs::path& out_path) {
    fs::path root = find_runtime_root(options);
    std::string cc = find_c_compiler(options);
    fs::path host = options.host_path.empty() ? (root / "runtime" / "src" / "lcrt_host.c")
                                              : fs::path(options.host_path);
    if (!fs::exists(host)) {
        throw std::runtime_error("host file not found: " + path_utf8(host));
    }
    if (out_path.has_parent_path()) {
        fs::create_directories(out_path.parent_path());
    }

    std::ostringstream cmd;
    cmd << quote_arg(cc) << " -std=c99 -O2";
    if (compiler_is_clang(cc)) cmd << " -flto";
    if (options.dll) cmd << " -shared -DLUACVT_MODULE";
#ifdef _WIN32
    else cmd << " -Wl,--export-all-symbols";
    fs::path lua_dll = ensure_lua54_dll(options, root, cc);
#endif
    cmd << " -I " << quote_arg(path_utf8(root / "runtime" / "include"))
        << " -I " << quote_arg(path_utf8(root / "runtime" / "src"))
        << " " << quote_arg(path_utf8(c_path));
#ifdef _WIN32
    if (options.host_path.empty()) {
        cmd << " " << quote_arg(path_utf8(root / "bin" / "liblua54.a"));
    } else {
        cmd << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt.c"))
            << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_lib.c"))
            << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_tablib.c"))
            << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_pat.c"))
            << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_pack.c"))
            << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_eval.c"))
            << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_luaapi.c"))
            << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "ltablib.c"))
            << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lstrlib.c"))
            << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lmathlib.c"))
            << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lutf8lib.c"))
            << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "loslib.c"))
            << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lbaselib.c"))
            << " " << quote_arg(path_utf8(host));
    }
#else
    cmd << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_lib.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_tablib.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_pat.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_pack.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_eval.c"))
        << " " << quote_arg(path_utf8(root / "runtime" / "src" / "lcrt_luaapi.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "ltablib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lstrlib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lmathlib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lutf8lib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "loslib.c"))
        << " " << quote_arg(path_utf8(root / "third_party" / "lua-5.4.7" / "src" / "lbaselib.c"))
        << " " << quote_arg(path_utf8(host));
#endif
#ifdef _WIN32
    if (!options.host_path.empty()) {
        try {
            if (read_file(path_utf8(host)).find("windows.h") != std::string::npos) {
                cmd << " -lgdi32 -luser32";
            }
        } catch (const std::exception&) {
        }
    }
#endif
    cmd << " -o " << quote_arg(path_utf8(out_path));

    run_cc(cmd.str());
#ifdef _WIN32
    if (options.host_path.empty() && out_path.has_parent_path()) {
        std::error_code ec;
        fs::copy_file(lua_dll, out_path.parent_path() / "lua54.dll",
                      fs::copy_options::overwrite_existing, ec);
    } else if (options.host_path.empty()) {
        std::error_code ec;
        fs::copy_file(lua_dll, fs::path("lua54.dll"), fs::copy_options::overwrite_existing, ec);
    }
#endif
}

std::string default_output_name(const CompileOptions& options, const std::string& stem) {
#ifdef _WIN32
    return stem + (options.dll ? ".dll" : ".exe");
#else
    return options.dll ? ("lib" + stem + ".so") : stem;
#endif
}

int emit_or_build(const CompileOptions& options, const std::string& c_source, const std::string& stem) {
    if (!options.build) {
        if (options.output_path.empty()) {
            std::cout << c_source;
        } else {
            write_file(options.output_path, c_source);
        }
        return 0;
    }

    fs::path out_path = options.output_path.empty()
                            ? fs::path(default_output_name(options, stem))
                            : fs::path(options.output_path);
    fs::path c_path = options.keep_c ? fs::path(out_path).replace_extension(".c")
                                     : fs::path(out_path).replace_extension(".luacvt.c");
    write_file(path_utf8(c_path), c_source);
    compile_native(options, c_path, out_path);
    if (!options.keep_c) {
        std::error_code ec;
        fs::remove(c_path, ec);
    }
    std::cerr << "built " << path_utf8(out_path) << "\n";
    return 0;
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

    std::vector<fs::path> files;
    for (const auto& item : fs::recursive_directory_iterator(dir)) {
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
    std::string matched_entry;
    for (const auto& file : files) {
        std::string name = module_name(dir, file);
        std::string shown = display_path(file);
        try {
            chunks.push_back(compile_source(read_file(file.string()), shown, next_id, &next_id, options));
        } catch (const CompileError& err) {
            throw CompileError(err.loc(), shown + ":" + err.what());
        }
        names.push_back(name);
        if (entry_matches(name, entry)) {
            if (found_entry && matched_entry != name) {
                throw std::runtime_error("ambiguous project entry: " + entry);
            }
            found_entry = true;
            matched_entry = name;
        }
    }
    if (!found_entry) {
        throw std::runtime_error("entry not found in project: " + entry);
    }

    if ((options.dump_tokens || options.dump_ast || options.dump_ir) && options.output_path.empty() &&
        !options.build) {
        return 0;
    }

    std::vector<CodeGenModule> modules;
    modules.reserve(chunks.size());
    for (size_t i = 0; i < chunks.size(); ++i) {
        modules.push_back(CodeGenModule{&chunks[i], names[i]});
    }
    CodeGen codegen;
    std::string c_source = codegen.emit_project(modules, matched_entry, path_utf8(dir));
    std::string stem = fs::path(matched_entry).stem().string();
    return emit_or_build(options, c_source, stem);
}

}  // namespace

int Compiler::run(const CompileOptions& options) {
    try {
        if (!options.project_dir.empty()) {
            return run_project(options);
        }

        std::string source = read_file(options.input_path);
        std::string shown = display_path(options.input_path);
        int next_id = 0;
        Chunk chunk = compile_source(source, shown, 0, &next_id, options);

        if ((options.dump_tokens || options.dump_ast || options.dump_ir) && options.output_path.empty() &&
            !options.build) {
            return 0;
        }

        CodeGen codegen;
        std::string c_source = codegen.emit(chunk, shown);
        std::string stem = fs::path(options.input_path).stem().string();
        return emit_or_build(options, c_source, stem);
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
