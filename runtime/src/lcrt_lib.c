#include "lcrt_internal.h"

#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#endif

static LcrtValue builtin(LcrtState* S, LcrtCFunc f) {
    return lcrt_closure(S, f, 0, NULL);
}

static void set_global_fn(LcrtState* S, const char* name, LcrtCFunc f) {
    lcrt_setglobal(S, name, builtin(S, f));
}

static void set_field_fn(LcrtState* S, LcrtValue table, const char* name, LcrtCFunc f) {
    lcrt_settable(S, table, lcrt_string(S, name), builtin(S, f));
}

static LcrtValue arg(LcrtValue* args, int nargs, int i) {
    return i < nargs ? args[i] : lcrt_nil();
}

static long long check_int(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_INTEGER) return v.as.i;
    if (v.type == LCRT_FLOAT) return (long long)v.as.n;
    if (v.type == LCRT_STRING) return strtoll(v.as.s->data, NULL, 0);
    lcrt_error(S, "integer expected");
    return 0;
}

static double check_num(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_FLOAT) return v.as.n;
    if (v.type == LCRT_INTEGER) return (double)v.as.i;
    if (v.type == LCRT_STRING) return strtod(v.as.s->data, NULL);
    lcrt_error(S, "number expected");
    return 0;
}

static const char* check_str(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_STRING) return v.as.s->data;
    if (lcrt_is_number(v)) return lcrt_tostring(S, v);
    lcrt_error(S, "string expected");
    return "";
}

static LcrtRet rt_print(LcrtState* S, LcrtValue* args, int nargs) {
    lcrt_print(S, args, nargs);
    return lcrt_ret0();
}

static LcrtRet rt_type(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_string(S, lcrt_typename(arg(args, nargs, 0))));
}

static LcrtRet rt_tostring(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    LcrtValue mt = lcrt_getmeta(S, v);
    if (mt.type == LCRT_TABLE) {
        LcrtValue mm = lcrt_gettable(S, mt, lcrt_string(S, "__tostring"));
        if (mm.type == LCRT_FUNCTION) {
            LcrtValue a[1] = {v};
            return lcrt_ret1(lcrt_call(S, mm, a, 1));
        }
    }
    if (v.type == LCRT_TABLE || v.type == LCRT_FUNCTION || v.type == LCRT_THREAD) {
        char tmp[64];
        snprintf(tmp, sizeof(tmp), "%s: %p", lcrt_typename(v),
                 v.type == LCRT_TABLE ? (void*)v.as.t : v.type == LCRT_FUNCTION ? (void*)v.as.f : (void*)v.as.th);
        return lcrt_ret1(lcrt_string(S, tmp));
    }
    return lcrt_ret1(lcrt_string(S, lcrt_tostring(S, v)));
}

static LcrtRet rt_tonumber(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (lcrt_is_number(v) && nargs < 2) return lcrt_ret1(v);
    if (v.type == LCRT_STRING) {
        int base = nargs > 1 ? (int)check_int(S, args[1]) : 10;
        if (nargs > 1) return lcrt_ret1(lcrt_integer(strtoll(v.as.s->data, NULL, base)));
        char* end = NULL;
        if (!strchr(v.as.s->data, '.') && !strchr(v.as.s->data, 'e') && !strchr(v.as.s->data, 'E') &&
            !strchr(v.as.s->data, 'p') && !strchr(v.as.s->data, 'P')) {
            long long i = strtoll(v.as.s->data, &end, 10);
            if (end && *end == '\0') return lcrt_ret1(lcrt_integer(i));
        }
        double n = strtod(v.as.s->data, &end);
        if (end && end != v.as.s->data) return lcrt_ret1(lcrt_float(n));
    }
    return lcrt_ret1(lcrt_nil());
}

static LcrtRet rt_assert(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || !lcrt_truthy(args[0])) {
        lcrt_error_value(S, nargs > 1 ? args[1] : lcrt_string(S, "assertion failed!"));
    }
    return lcrt_retn(args, nargs);
}

static LcrtRet rt_error(LcrtState* S, LcrtValue* args, int nargs) {
    lcrt_error_value(S, nargs > 0 ? args[0] : lcrt_string(S, "error"));
    return lcrt_ret0();
}

static LcrtRet rt_pcall(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1) lcrt_error(S, "pcall needs a function");
    return lcrt_pcall(S, args[0], args + 1, nargs - 1);
}

static LcrtRet rt_xpcall(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 2) lcrt_error(S, "xpcall needs function and handler");
    LcrtRet r = lcrt_pcall(S, args[0], args + 2, nargs - 2);
    if (r.n > 0 && r.v[0].type == LCRT_BOOL && !r.v[0].as.b) {
        LcrtValue herr[1] = {r.v[1]};
        LcrtValue msg = lcrt_call(S, args[1], herr, 1);
        r.v[1] = msg;
    }
    return r;
}

static LcrtRet rt_select(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1) lcrt_error(S, "select needs an index");
    if (args[0].type == LCRT_STRING && args[0].as.s->len == 1 && args[0].as.s->data[0] == '#') {
        return lcrt_ret1(lcrt_integer(nargs - 1));
    }
    long long i = check_int(S, args[0]);
    if (i < 0) i = nargs + i;
    if (i < 1) lcrt_error(S, "index out of range");
    if (i >= nargs) return lcrt_ret0();
    return lcrt_retn(args + i, nargs - (int)i);
}

static LcrtRet rt_next(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_TABLE) lcrt_error(S, "table expected");
    /* Walk raw pairs. */
    LcrtValue key = nargs > 1 ? args[1] : lcrt_nil();
    /* Use raw iteration via gettable would skip; implement via repeated raw access is hard.
       Reuse next by scanning with a helper in gettable internals: call raw by reconstructing. */
    /* Fallback: use pairs stored through a public scan: */
    LcrtValue t = args[0];
    /* We don't expose pairs; implement next using a linear scan through rawget of keys collected. */
    /* Collect keys first. */
    LcrtValue keys[256];
    LcrtValue vals[256];
    int n = 0;
    /* Access internals through successive next is unavailable; use table length + hash walk via a tiny C trick:
       iterate integer keys then other keys by probing is incomplete. Instead, expose via raw pairs:
       We add a private scan by reading with lcrt_rawget after enumerating using a local copy. */
    (void)t;
    /* Simpler approach: keep next in core. For now, iterate array part then fail over. */
    if (key.type == LCRT_NIL) {
        for (long long i = 1; n < 256; ++i) {
            LcrtValue v = lcrt_rawget(args[0], lcrt_integer(i));
            if (v.type == LCRT_NIL) break;
            LcrtValue out[2] = {lcrt_integer(i), v};
            return lcrt_retn(out, 2);
        }
    } else if (key.type == LCRT_INTEGER) {
        LcrtValue v = lcrt_rawget(args[0], lcrt_integer(key.as.i + 1));
        if (v.type != LCRT_NIL) {
            LcrtValue out[2] = {lcrt_integer(key.as.i + 1), v};
            return lcrt_retn(out, 2);
        }
    }
    (void)keys;
    (void)vals;
    (void)S;
    return lcrt_ret1(lcrt_nil());
}

/* Better next: we need pair walk. Add a core helper. */
LcrtRet lcrt_next(LcrtState* S, LcrtValue table, LcrtValue key);

static LcrtRet rt_next2(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1) lcrt_error(S, "table expected");
    return lcrt_next(S, args[0], nargs > 1 ? args[1] : lcrt_nil());
}

static LcrtRet rt_pairs(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue out[3] = {builtin(S, rt_next2), arg(args, nargs, 0), lcrt_nil()};
    return lcrt_retn(out, 3);
}

static LcrtRet rt_inext(LcrtState* S, LcrtValue* args, int nargs) {
    long long i = check_int(S, arg(args, nargs, 1)) + 1;
    LcrtValue v = lcrt_gettable(S, arg(args, nargs, 0), lcrt_integer(i));
    if (v.type == LCRT_NIL) return lcrt_ret1(lcrt_nil());
    LcrtValue out[2] = {lcrt_integer(i), v};
    return lcrt_retn(out, 2);
}

static LcrtRet rt_ipairs(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue out[3] = {builtin(S, rt_inext), arg(args, nargs, 0), lcrt_integer(0)};
    return lcrt_retn(out, 3);
}

static LcrtRet rt_getmetatable(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_getmeta(S, arg(args, nargs, 0)));
}

static LcrtRet rt_setmetatable(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_TABLE) lcrt_error(S, "table expected");
    lcrt_setmeta(S, args[0], nargs > 1 ? args[1] : lcrt_nil());
    return lcrt_ret1(args[0]);
}

static LcrtRet rt_rawequal(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    return lcrt_ret1(lcrt_bool(lcrt_rawequal(arg(args, nargs, 0), arg(args, nargs, 1))));
}

static LcrtRet rt_rawget(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    return lcrt_ret1(lcrt_rawget(arg(args, nargs, 0), arg(args, nargs, 1)));
}

static LcrtRet rt_rawset(LcrtState* S, LcrtValue* args, int nargs) {
    lcrt_rawset(S, arg(args, nargs, 0), arg(args, nargs, 1), arg(args, nargs, 2));
    return lcrt_ret1(args[0]);
}

static LcrtRet rt_rawlen(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (v.type == LCRT_STRING) return lcrt_ret1(lcrt_integer((long long)v.as.s->len));
    if (v.type == LCRT_TABLE) {
        long long n = 0;
        while (lcrt_rawget(v, lcrt_integer(n + 1)).type != LCRT_NIL) ++n;
        return lcrt_ret1(lcrt_integer(n));
    }
    lcrt_error(S, "rawlen expects table or string");
    return lcrt_ret0();
}

static LcrtRet rt_collectgarbage(LcrtState* S, LcrtValue* args, int nargs) {
    const char* opt = nargs > 0 && args[0].type == LCRT_STRING ? args[0].as.s->data : "collect";
    if (strcmp(opt, "collect") == 0 || strcmp(opt, "step") == 0) lcrt_gc(S);
    if (strcmp(opt, "count") == 0) return lcrt_ret1(lcrt_float((double)lcrt_gc_bytes(S) / 1024.0));
    return lcrt_ret1(lcrt_integer(0));
}

static LcrtRet rt_warn(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    for (int i = 0; i < nargs; ++i) fputs(check_str(S, args[i]), stderr);
    fputc('\n', stderr);
    return lcrt_ret0();
}

static int file_exists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static const char* find_luacvt(void) {
    if (file_exists("bin\\luacvt.exe")) return "bin\\luacvt.exe";
    if (file_exists("bin/luacvt.exe")) return "bin\\luacvt.exe";
    if (file_exists("luacvt.exe")) return "luacvt.exe";
    return "luacvt";
}

static LcrtRet load_source(LcrtState* S, const char* source, const char* name) {
    system("if not exist out mkdir out");
    FILE* lua = fopen("out/luacvt_load.lua", "wb");
    if (!lua) lcrt_error(S, "cannot write temp lua");
    fputs(source, lua);
    fclose(lua);
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "\"%s\" out\\luacvt_load.lua -o out\\luacvt_load.c", find_luacvt());
    if (system(cmd) != 0) lcrt_error(S, "load compile failed");
    snprintf(cmd, sizeof(cmd),
             "clang -std=c99 -O2 -flto -shared -DLUACVT_MODULE -I runtime/include -I runtime/src "
             "out/luacvt_load.c runtime/src/lcrt.c runtime/src/lcrt_lib.c runtime/src/lcrt_pat.c runtime/src/lcrt_pack.c runtime/src/lcrt_host.c "
             "-o out/luacvt_load.dll");
    if (system(cmd) != 0) lcrt_error(S, "load native compile failed");
    (void)name;
    return lcrt_ret0();
}

static LcrtRet run_compiled(LcrtState* S, const char* name, LcrtValue* args, int nargs) {
#ifdef _WIN32
    HMODULE mod = LoadLibraryA("out\\luacvt_load.dll");
    if (!mod) lcrt_error(S, "cannot load compiled chunk");
    LcrtRet (*entry)(LcrtState*, LcrtValue*, int) =
        (LcrtRet(*)(LcrtState*, LcrtValue*, int))GetProcAddress(mod, "luacvt_module_main");
    if (!entry) lcrt_error(S, "missing luacvt_module_main");
    lcrt_setsource(S, name);
    LcrtRet ran = entry(S, args, nargs);
    FreeLibrary(mod);
    return ran;
#else
    (void)args;
    (void)nargs;
    lcrt_error(S, "load is only implemented on Windows in this build");
    return lcrt_ret0();
#endif
}

static LcrtRet loaded_chunk_call(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue path = lcrt_upget(S, 0);
    LcrtValue name = lcrt_upget(S, 1);
#ifdef _WIN32
    HMODULE mod = LoadLibraryA(path.as.s->data);
    if (!mod) lcrt_error(S, "cannot load compiled chunk");
    LcrtRet (*entry)(LcrtState*, LcrtValue*, int) =
        (LcrtRet(*)(LcrtState*, LcrtValue*, int))GetProcAddress(mod, "luacvt_module_main");
    if (!entry) lcrt_error(S, "missing luacvt_module_main");
    FreeLibrary(mod);
    return run_compiled(S, name.as.s->data, args, nargs);
#else
    (void)args;
    (void)nargs;
    lcrt_error(S, "load is only implemented on Windows in this build");
    return lcrt_ret0();
#endif
}

static LcrtValue compile_to_function(LcrtState* S, const char* source, const char* name) {
    load_source(S, source, name);
    LcrtUpval* u0 = lcrt_upval_new(S, lcrt_string(S, "out\\luacvt_load.dll"));
    LcrtUpval* u1 = lcrt_upval_new(S, lcrt_string(S, name));
    LcrtUpval* ups[2] = {u0, u1};
    return lcrt_closure(S, loaded_chunk_call, 2, ups);
}

static LcrtRet rt_load(LcrtState* S, LcrtValue* args, int nargs) {
    const char* src = check_str(S, arg(args, nargs, 0));
    const char* name = nargs > 1 ? check_str(S, args[1]) : "=(load)";
    return lcrt_ret1(compile_to_function(S, src, name));
}

static char* read_all(LcrtState* S, const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) lcrt_error(S, "cannot open file");
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* buf = (char*)malloc((size_t)n + 1);
    fread(buf, 1, (size_t)n, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

static const char* path_basename(const char* path) {
    const char* base = path;
    for (const char* p = path; *p; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

static int path_is_abs(const char* path) {
    if (!path || !path[0]) return 0;
    if (path[0] == '/' || path[0] == '\\') return 1;
    return path[1] == ':';
}

static int file_readable(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static void resolve_script_path(LcrtState* S, const char* path, char* out, size_t n) {
    if (path_is_abs(path) || file_readable(path)) {
        snprintf(out, n, "%s", path);
        return;
    }
    const char* dir = lcrt_scriptdir(S);
    if (dir && dir[0]) {
        snprintf(out, n, "%s/%s", dir, path);
        if (file_readable(out)) return;
        snprintf(out, n, "%s\\%s", dir, path);
        if (file_readable(out)) return;
    }
    snprintf(out, n, "%s", path);
}

static LcrtValue modules_table(LcrtState* S) {
    LcrtValue reg = lcrt_registry(S);
    LcrtValue key = lcrt_string(S, "_luacvt_modules");
    LcrtValue t = lcrt_rawget(reg, key);
    if (t.type != LCRT_TABLE) {
        t = lcrt_newtable(S);
        lcrt_rawset(S, reg, key, t);
    }
    return t;
}

static int find_aot_module(LcrtState* S, const char* path, LcrtValue* out) {
    LcrtValue mods = modules_table(S);
    LcrtValue fn = lcrt_rawget(mods, lcrt_string(S, path));
    if (fn.type == LCRT_NIL) fn = lcrt_rawget(mods, lcrt_string(S, path_basename(path)));
    if (fn.type != LCRT_FUNCTION) return 0;
    *out = fn;
    return 1;
}

void lcrt_register(LcrtState* S, const char* name, LcrtCFunc f) {
    lcrt_setglobal(S, name, builtin(S, f));
}

void lcrt_set_scriptdir(LcrtState* S, const char* dir) {
    const char* env = getenv("LUACVT_SCRIPTDIR");
    const char* use = (env && env[0]) ? env : (dir ? dir : "");
    lcrt_rawset(S, lcrt_registry(S), lcrt_string(S, "_luacvt_scriptdir"), lcrt_string(S, use));
}

const char* lcrt_scriptdir(LcrtState* S) {
    LcrtValue v = lcrt_rawget(lcrt_registry(S), lcrt_string(S, "_luacvt_scriptdir"));
    if (v.type == LCRT_STRING) return v.as.s->data;
    const char* env = getenv("LUACVT_SCRIPTDIR");
    return env ? env : "";
}

void lcrt_register_module(LcrtState* S, const char* name, LcrtCFunc f) {
    LcrtValue mods = modules_table(S);
    LcrtValue fn = builtin(S, f);
    lcrt_rawset(S, mods, lcrt_string(S, name), fn);
    lcrt_rawset(S, mods, lcrt_string(S, path_basename(name)), fn);
}

static LcrtRet rt_loadfile(LcrtState* S, LcrtValue* args, int nargs) {
    const char* path = check_str(S, arg(args, nargs, 0));
    LcrtValue aot;
    if (find_aot_module(S, path, &aot)) return lcrt_ret1(aot);
    char resolved[1024];
    resolve_script_path(S, path, resolved, sizeof(resolved));
    char* buf = read_all(S, resolved);
    LcrtValue fn = compile_to_function(S, buf, resolved);
    free(buf);
    return lcrt_ret1(fn);
}

static LcrtRet rt_dofile(LcrtState* S, LcrtValue* args, int nargs) {
    const char* path = check_str(S, arg(args, nargs, 0));
    LcrtValue aot;
    if (find_aot_module(S, path, &aot)) return lcrt_call_ret(S, aot, NULL, 0);
    char resolved[1024];
    resolve_script_path(S, path, resolved, sizeof(resolved));
    char* buf = read_all(S, resolved);
    load_source(S, buf, resolved);
    free(buf);
    return run_compiled(S, resolved, NULL, 0);
}

static LcrtRet rt_debug_traceback(LcrtState* S, LcrtValue* args, int nargs) {
    const char* msg = nargs > 0 ? check_str(S, args[0]) : "";
    char buf[512];
    snprintf(buf, sizeof(buf), "%s\nstack traceback:\n\t%s:%d: in main chunk",
             msg, lcrt_getsource(S), lcrt_getline(S));
    return lcrt_ret1(lcrt_string(S, buf));
}

static LcrtRet rt_debug_getinfo(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    LcrtValue t = lcrt_newtable(S);
    lcrt_settable(S, t, lcrt_string(S, "source"), lcrt_string(S, lcrt_getsource(S)));
    lcrt_settable(S, t, lcrt_string(S, "currentline"), lcrt_integer(lcrt_getline(S)));
    lcrt_settable(S, t, lcrt_string(S, "what"), lcrt_string(S, "main"));
    return lcrt_ret1(t);
}

static LcrtRet rt_debug_getmetatable(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_getmeta(S, arg(args, nargs, 0)));
}

static LcrtRet rt_debug_setmetatable(LcrtState* S, LcrtValue* args, int nargs) {
    lcrt_setmeta(S, arg(args, nargs, 0), arg(args, nargs, 1));
    return lcrt_ret1(arg(args, nargs, 0));
}

static LcrtRet rt_debug_getregistry(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    return lcrt_ret1(lcrt_registry(S));
}

static LcrtRet rt_debug_getupvalue(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue f = arg(args, nargs, 0);
    int idx = (int)check_int(S, arg(args, nargs, 1));
    if (f.type != LCRT_FUNCTION || idx < 1 || idx > f.as.f->nup) return lcrt_ret1(lcrt_nil());
    LcrtValue out[2] = {lcrt_string(S, "(upvalue)"), f.as.f->up[idx - 1]->v};
    return lcrt_retn(out, 2);
}

static LcrtRet rt_debug_setupvalue(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue f = arg(args, nargs, 0);
    int idx = (int)check_int(S, arg(args, nargs, 1));
    if (f.type != LCRT_FUNCTION || idx < 1 || idx > f.as.f->nup) return lcrt_ret1(lcrt_nil());
    f.as.f->up[idx - 1]->v = arg(args, nargs, 2);
    return lcrt_ret1(lcrt_string(S, "(upvalue)"));
}

static LcrtRet rt_debug_upvalueid(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue f = arg(args, nargs, 0);
    int idx = (int)check_int(S, arg(args, nargs, 1));
    if (f.type != LCRT_FUNCTION || idx < 1 || idx > f.as.f->nup) return lcrt_ret1(lcrt_nil());
    char buf[32];
    snprintf(buf, sizeof(buf), "%p", (void*)f.as.f->up[idx - 1]);
    return lcrt_ret1(lcrt_string(S, buf));
}

static LcrtRet rt_debug_getlocal(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S; (void)args; (void)nargs;
    return lcrt_ret1(lcrt_nil());
}

static LcrtRet rt_debug_sethook(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S; (void)args; (void)nargs;
    return lcrt_ret0();
}

static LcrtRet rt_debug_gethook(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S; (void)args; (void)nargs;
    return lcrt_ret0();
}

static LcrtRet rt_str_pack(LcrtState* S, LcrtValue* args, int nargs) { return lcrt_str_pack(S, args, nargs); }
static LcrtRet rt_str_unpack(LcrtState* S, LcrtValue* args, int nargs) { return lcrt_str_unpack(S, args, nargs); }
static LcrtRet rt_str_packsize(LcrtState* S, LcrtValue* args, int nargs) { return lcrt_str_packsize(S, args, nargs); }

/* string */
static LcrtRet rt_str_len(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_integer((long long)strlen(check_str(S, arg(args, nargs, 0)))));
}

static LcrtRet rt_str_sub(LcrtState* S, LcrtValue* args, int nargs) {
    const char* s = check_str(S, arg(args, nargs, 0));
    long long len = (long long)strlen(s);
    long long i = nargs > 1 ? check_int(S, args[1]) : 1;
    long long j = nargs > 2 ? check_int(S, args[2]) : -1;
    if (i < 0) i = len + i + 1;
    if (j < 0) j = len + j + 1;
    if (i < 1) i = 1;
    if (j > len) j = len;
    if (i > j) return lcrt_ret1(lcrt_string(S, ""));
    return lcrt_ret1(lcrt_string_n(S, s + i - 1, (size_t)(j - i + 1)));
}

static LcrtRet rt_str_lower(LcrtState* S, LcrtValue* args, int nargs) {
    const char* s = check_str(S, arg(args, nargs, 0));
    size_t n = strlen(s);
    char* buf = (char*)malloc(n + 1);
    for (size_t i = 0; i < n; ++i) buf[i] = (char)((s[i] >= 'A' && s[i] <= 'Z') ? s[i] + 32 : s[i]);
    buf[n] = 0;
    LcrtValue v = lcrt_string_n(S, buf, n);
    free(buf);
    return lcrt_ret1(v);
}

static LcrtRet rt_str_upper(LcrtState* S, LcrtValue* args, int nargs) {
    const char* s = check_str(S, arg(args, nargs, 0));
    size_t n = strlen(s);
    char* buf = (char*)malloc(n + 1);
    for (size_t i = 0; i < n; ++i) buf[i] = (char)((s[i] >= 'a' && s[i] <= 'z') ? s[i] - 32 : s[i]);
    buf[n] = 0;
    LcrtValue v = lcrt_string_n(S, buf, n);
    free(buf);
    return lcrt_ret1(v);
}

static LcrtRet rt_str_rep(LcrtState* S, LcrtValue* args, int nargs) {
    const char* s = check_str(S, arg(args, nargs, 0));
    long long n = check_int(S, arg(args, nargs, 1));
    const char* sep = nargs > 2 ? check_str(S, args[2]) : "";
    if (n <= 0) return lcrt_ret1(lcrt_string(S, ""));
    size_t ls = strlen(s), lp = strlen(sep);
    size_t total = (size_t)n * ls + (size_t)(n - 1) * lp;
    char* buf = (char*)malloc(total + 1);
    char* p = buf;
    for (long long i = 0; i < n; ++i) {
        if (i) {
            memcpy(p, sep, lp);
            p += lp;
        }
        memcpy(p, s, ls);
        p += ls;
    }
    *p = 0;
    LcrtValue v = lcrt_string_n(S, buf, total);
    free(buf);
    return lcrt_ret1(v);
}

static LcrtRet rt_str_reverse(LcrtState* S, LcrtValue* args, int nargs) {
    const char* s = check_str(S, arg(args, nargs, 0));
    size_t n = strlen(s);
    char* buf = (char*)malloc(n + 1);
    for (size_t i = 0; i < n; ++i) buf[i] = s[n - 1 - i];
    buf[n] = 0;
    LcrtValue v = lcrt_string_n(S, buf, n);
    free(buf);
    return lcrt_ret1(v);
}

static LcrtRet rt_str_byte(LcrtState* S, LcrtValue* args, int nargs) {
    const char* s = check_str(S, arg(args, nargs, 0));
    long long len = (long long)strlen(s);
    long long i = nargs > 1 ? check_int(S, args[1]) : 1;
    long long j = nargs > 2 ? check_int(S, args[2]) : i;
    if (i < 0) i = len + i + 1;
    if (j < 0) j = len + j + 1;
    LcrtRet r = lcrt_ret0();
    for (long long k = i; k <= j && k >= 1 && k <= len && r.n < LCRT_MAXRET; ++k) {
        r.v[r.n++] = lcrt_integer((unsigned char)s[k - 1]);
    }
    return r;
}

static LcrtRet rt_str_char(LcrtState* S, LcrtValue* args, int nargs) {
    char* buf = (char*)malloc((size_t)nargs + 1);
    for (int i = 0; i < nargs; ++i) buf[i] = (char)check_int(S, args[i]);
    buf[nargs] = 0;
    LcrtValue v = lcrt_string_n(S, buf, (size_t)nargs);
    free(buf);
    return lcrt_ret1(v);
}

static LcrtRet rt_str_find(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_str_find_aux(S, args, nargs, 1);
}

static LcrtRet rt_str_match(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_str_find_aux(S, args, nargs, 0);
}

static LcrtRet rt_str_gmatch(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_str_gmatch(S, args, nargs);
}

static LcrtRet rt_str_format(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1) lcrt_error(S, "format string expected");
    const char* fmt = check_str(S, args[0]);
    char out[4096];
    size_t used = 0;
    int ai = 1;
    for (const char* p = fmt; *p && used + 1 < sizeof(out); ++p) {
        if (*p != '%') {
            out[used++] = *p;
            continue;
        }
        ++p;
        if (*p == '%') {
            out[used++] = '%';
            continue;
        }
        char spec[16];
        int si = 0;
        spec[si++] = '%';
        while (*p && strchr("+- #0", *p) && si < 12) spec[si++] = *p++;
        while (*p && *p >= '0' && *p <= '9' && si < 12) spec[si++] = *p++;
        if (*p == '.' && si < 12) {
            spec[si++] = *p++;
            while (*p && *p >= '0' && *p <= '9' && si < 12) spec[si++] = *p++;
        }
        char conv = *p;
        spec[si++] = conv;
        spec[si] = 0;
        char tmp[256];
        if (conv == 's') {
            snprintf(tmp, sizeof(tmp), spec, check_str(S, arg(args, nargs, ai++)));
        } else if (conv == 'd' || conv == 'i' || conv == 'x' || conv == 'X' || conv == 'o' || conv == 'u') {
            snprintf(tmp, sizeof(tmp), spec, check_int(S, arg(args, nargs, ai++)));
        } else if (conv == 'f' || conv == 'e' || conv == 'g' || conv == 'E' || conv == 'G') {
            snprintf(tmp, sizeof(tmp), spec, check_num(S, arg(args, nargs, ai++)));
        } else if (conv == 'c') {
            snprintf(tmp, sizeof(tmp), spec, (int)check_int(S, arg(args, nargs, ai++)));
        } else if (conv == 'q') {
            snprintf(tmp, sizeof(tmp), "\"%s\"", check_str(S, arg(args, nargs, ai++)));
        } else {
            tmp[0] = conv;
            tmp[1] = 0;
        }
        size_t n = strlen(tmp);
        if (used + n >= sizeof(out)) n = sizeof(out) - used - 1;
        memcpy(out + used, tmp, n);
        used += n;
    }
    out[used] = 0;
    return lcrt_ret1(lcrt_string(S, out));
}

static LcrtRet rt_str_gsub(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_str_gsub(S, args, nargs);
}

/* table */
static long long table_len(LcrtValue t) {
    long long n = 0;
    while (lcrt_rawget(t, lcrt_integer(n + 1)).type != LCRT_NIL) ++n;
    return n;
}

static LcrtRet rt_tab_insert(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    long long n = table_len(t);
    if (nargs == 2) {
        lcrt_settable(S, t, lcrt_integer(n + 1), args[1]);
    } else if (nargs >= 3) {
        long long pos = check_int(S, args[1]);
        for (long long i = n; i >= pos; --i) {
            lcrt_settable(S, t, lcrt_integer(i + 1), lcrt_rawget(t, lcrt_integer(i)));
        }
        lcrt_settable(S, t, lcrt_integer(pos), args[2]);
    }
    return lcrt_ret0();
}

static LcrtRet rt_tab_remove(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    long long n = table_len(t);
    long long pos = nargs > 1 ? check_int(S, args[1]) : n;
    LcrtValue v = lcrt_rawget(t, lcrt_integer(pos));
    for (long long i = pos; i < n; ++i) {
        lcrt_rawset(S, t, lcrt_integer(i), lcrt_rawget(t, lcrt_integer(i + 1)));
    }
    lcrt_rawset(S, t, lcrt_integer(n), lcrt_nil());
    return lcrt_ret1(v);
}

static LcrtRet rt_tab_concat(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    const char* sep = nargs > 1 ? check_str(S, args[1]) : "";
    long long i = nargs > 2 ? check_int(S, args[2]) : 1;
    long long j = nargs > 3 ? check_int(S, args[3]) : table_len(t);
    char* buf = (char*)malloc(1);
    size_t used = 0, cap = 1;
    buf[0] = 0;
    for (long long k = i; k <= j; ++k) {
        if (k > i) {
            size_t ls = strlen(sep);
            if (used + ls + 1 > cap) {
                cap = (used + ls + 1) * 2;
                buf = (char*)realloc(buf, cap);
            }
            memcpy(buf + used, sep, ls);
            used += ls;
        }
        const char* s = check_str(S, lcrt_gettable(S, t, lcrt_integer(k)));
        size_t ls = strlen(s);
        if (used + ls + 1 > cap) {
            cap = (used + ls + 1) * 2;
            buf = (char*)realloc(buf, cap);
        }
        memcpy(buf + used, s, ls);
        used += ls;
        buf[used] = 0;
    }
    LcrtValue v = lcrt_string(S, buf);
    free(buf);
    return lcrt_ret1(v);
}

static LcrtRet rt_tab_unpack(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    long long i = nargs > 1 ? check_int(S, args[1]) : 1;
    long long j = nargs > 2 ? check_int(S, args[2]) : table_len(t);
    LcrtRet r = lcrt_ret0();
    for (long long k = i; k <= j && r.n < LCRT_MAXRET; ++k) r.v[r.n++] = lcrt_gettable(S, t, lcrt_integer(k));
    return r;
}

static LcrtRet rt_tab_pack(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = lcrt_newtable(S);
    for (int i = 0; i < nargs; ++i) lcrt_rawset(S, t, lcrt_integer(i + 1), args[i]);
    lcrt_rawset(S, t, lcrt_string(S, "n"), lcrt_integer(nargs));
    return lcrt_ret1(t);
}

static LcrtRet rt_tab_move(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue a1 = arg(args, nargs, 0);
    long long f = check_int(S, arg(args, nargs, 1));
    long long e = check_int(S, arg(args, nargs, 2));
    long long t = check_int(S, arg(args, nargs, 3));
    LcrtValue a2 = nargs > 4 ? args[4] : a1;
    if (t > f) {
        for (long long i = e; i >= f; --i) lcrt_settable(S, a2, lcrt_integer(t + (i - f)), lcrt_gettable(S, a1, lcrt_integer(i)));
    } else {
        for (long long i = f; i <= e; ++i) lcrt_settable(S, a2, lcrt_integer(t + (i - f)), lcrt_gettable(S, a1, lcrt_integer(i)));
    }
    return lcrt_ret1(a2);
}

static int tab_less(LcrtState* S, LcrtValue a, LcrtValue b, LcrtValue cmp) {
    if (cmp.type == LCRT_FUNCTION) {
        LcrtValue args[2] = {a, b};
        return lcrt_truthy(lcrt_call(S, cmp, args, 2));
    }
    return lcrt_truthy(lcrt_lt(S, a, b));
}

static LcrtRet rt_tab_sort(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    LcrtValue cmp = arg(args, nargs, 1);
    long long n = table_len(t);
    for (long long i = 1; i <= n; ++i) {
        for (long long j = i + 1; j <= n; ++j) {
            LcrtValue a = lcrt_rawget(t, lcrt_integer(i));
            LcrtValue b = lcrt_rawget(t, lcrt_integer(j));
            if (tab_less(S, b, a, cmp)) {
                lcrt_rawset(S, t, lcrt_integer(i), b);
                lcrt_rawset(S, t, lcrt_integer(j), a);
            }
        }
    }
    return lcrt_ret0();
}

/* math */
static LcrtRet math1(LcrtState* S, LcrtValue* args, int nargs, double (*fn)(double)) {
    return lcrt_ret1(lcrt_float(fn(check_num(S, arg(args, nargs, 0)))));
}
static LcrtRet rt_math_abs(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (v.type == LCRT_INTEGER) return lcrt_ret1(lcrt_integer(v.as.i < 0 ? -v.as.i : v.as.i));
    return lcrt_ret1(lcrt_float(fabs(check_num(S, v))));
}
static LcrtRet rt_math_sin(LcrtState* S, LcrtValue* a, int n) { return math1(S, a, n, sin); }
static LcrtRet rt_math_cos(LcrtState* S, LcrtValue* a, int n) { return math1(S, a, n, cos); }
static LcrtRet rt_math_tan(LcrtState* S, LcrtValue* a, int n) { return math1(S, a, n, tan); }
static LcrtRet rt_math_asin(LcrtState* S, LcrtValue* a, int n) { return math1(S, a, n, asin); }
static LcrtRet rt_math_acos(LcrtState* S, LcrtValue* a, int n) { return math1(S, a, n, acos); }
static LcrtRet rt_math_exp(LcrtState* S, LcrtValue* a, int n) { return math1(S, a, n, exp); }
static LcrtRet rt_math_sqrt(LcrtState* S, LcrtValue* a, int n) { return math1(S, a, n, sqrt); }
static LcrtRet rt_math_floor(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (v.type == LCRT_INTEGER) return lcrt_ret1(v);
    return lcrt_ret1(lcrt_integer((long long)floor(check_num(S, v))));
}
static LcrtRet rt_math_ceil(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (v.type == LCRT_INTEGER) return lcrt_ret1(v);
    return lcrt_ret1(lcrt_integer((long long)ceil(check_num(S, v))));
}
static LcrtRet rt_math_atan(LcrtState* S, LcrtValue* args, int nargs) {
    double y = check_num(S, arg(args, nargs, 0));
    double x = nargs > 1 ? check_num(S, args[1]) : 1.0;
    return lcrt_ret1(lcrt_float(atan2(y, x)));
}
static LcrtRet rt_math_deg(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_float(check_num(S, arg(args, nargs, 0)) * (180.0 / 3.14159265358979323846)));
}
static LcrtRet rt_math_rad(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_float(check_num(S, arg(args, nargs, 0)) * (3.14159265358979323846 / 180.0)));
}
static LcrtRet rt_math_log(LcrtState* S, LcrtValue* args, int nargs) {
    double x = check_num(S, arg(args, nargs, 0));
    if (nargs > 1) return lcrt_ret1(lcrt_float(log(x) / log(check_num(S, args[1]))));
    return lcrt_ret1(lcrt_float(log(x)));
}
static LcrtRet rt_math_fmod(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_float(fmod(check_num(S, arg(args, nargs, 0)), check_num(S, arg(args, nargs, 1)))));
}
static LcrtRet rt_math_modf(LcrtState* S, LcrtValue* args, int nargs) {
    double i;
    double f = modf(check_num(S, arg(args, nargs, 0)), &i);
    LcrtValue out[2] = {lcrt_float(i), lcrt_float(f)};
    return lcrt_retn(out, 2);
}
static LcrtRet rt_math_max(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1) lcrt_error(S, "max needs arguments");
    LcrtValue m = args[0];
    for (int i = 1; i < nargs; ++i) if (lcrt_truthy(lcrt_lt(S, m, args[i]))) m = args[i];
    return lcrt_ret1(m);
}
static LcrtRet rt_math_min(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1) lcrt_error(S, "min needs arguments");
    LcrtValue m = args[0];
    for (int i = 1; i < nargs; ++i) if (lcrt_truthy(lcrt_lt(S, args[i], m))) m = args[i];
    return lcrt_ret1(m);
}
static LcrtRet rt_math_type(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (v.type == LCRT_INTEGER) return lcrt_ret1(lcrt_string(S, "integer"));
    if (v.type == LCRT_FLOAT) return lcrt_ret1(lcrt_string(S, "float"));
    return lcrt_ret1(lcrt_nil());
}
static LcrtRet rt_math_tointeger(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (v.type == LCRT_INTEGER) return lcrt_ret1(v);
    if (v.type == LCRT_FLOAT && floor(v.as.n) == v.as.n) return lcrt_ret1(lcrt_integer((long long)v.as.n));
    (void)S;
    return lcrt_ret1(lcrt_nil());
}
static LcrtRet rt_math_ult(LcrtState* S, LcrtValue* args, int nargs) {
    unsigned long long a = (unsigned long long)check_int(S, arg(args, nargs, 0));
    unsigned long long b = (unsigned long long)check_int(S, arg(args, nargs, 1));
    return lcrt_ret1(lcrt_bool(a < b));
}
static unsigned long long rng_state = 0x123456789abcdef0ULL;
static LcrtRet rt_math_randomseed(LcrtState* S, LcrtValue* args, int nargs) {
    rng_state = nargs > 0 ? (unsigned long long)check_int(S, args[0]) : (unsigned long long)time(NULL);
    LcrtValue out[2] = {lcrt_integer((long long)rng_state), lcrt_integer(0)};
    return lcrt_retn(out, 2);
}
static unsigned long long rng_next(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}
static LcrtRet rt_math_random(LcrtState* S, LcrtValue* args, int nargs) {
    unsigned long long r = rng_next();
    if (nargs == 0) return lcrt_ret1(lcrt_float((r >> 11) * (1.0 / 9007199254740992.0)));
    if (nargs == 1) {
        long long m = check_int(S, args[0]);
        if (m < 1) lcrt_error(S, "bad argument to random");
        return lcrt_ret1(lcrt_integer((long long)(r % (unsigned long long)m) + 1));
    }
    long long a = check_int(S, args[0]), b = check_int(S, args[1]);
    if (a > b) lcrt_error(S, "interval is empty");
    return lcrt_ret1(lcrt_integer(a + (long long)(r % (unsigned long long)(b - a + 1))));
}

/* io */
static LcrtValue g_file_meta;

static FILE* file_handle(LcrtState* S, LcrtValue v) {
    if (v.type != LCRT_TABLE) lcrt_error(S, "file expected");
    LcrtValue h = lcrt_rawget(v, lcrt_string(S, "__file"));
    if (h.type != LCRT_INTEGER || h.as.i == 0) lcrt_error(S, "attempt to use a closed file");
    return (FILE*)(intptr_t)h.as.i;
}

static LcrtValue make_file(LcrtState* S, FILE* fp, int owned) {
    LcrtValue t = lcrt_newtable(S);
    lcrt_rawset(S, t, lcrt_string(S, "__file"), lcrt_integer((long long)(intptr_t)fp));
    lcrt_rawset(S, t, lcrt_string(S, "__owned"), lcrt_bool(owned));
    lcrt_setmeta(S, t, g_file_meta);
    return t;
}

static LcrtRet file_read_from(LcrtState* S, FILE* fp, LcrtValue* args, int nargs, int first) {
    const char* fmt = nargs > first && args[first].type == LCRT_STRING ? args[first].as.s->data : "l";
    if (fmt[0] == '*') fmt++;
    if (fmt[0] == 'a') {
        size_t cap = 256, n = 0;
        char* buf = (char*)malloc(cap);
        int c;
        while ((c = fgetc(fp)) != EOF) {
            if (n + 1 >= cap) { cap *= 2; buf = (char*)realloc(buf, cap); }
            buf[n++] = (char)c;
        }
        LcrtValue v = lcrt_string_n(S, buf, n);
        free(buf);
        return lcrt_ret1(v);
    }
    if (fmt[0] == 'n') {
        double x;
        if (fscanf(fp, "%lf", &x) != 1) return lcrt_ret1(lcrt_nil());
        return lcrt_ret1(lcrt_float(x));
    }
    char buf[4096];
    if (!fgets(buf, sizeof(buf), fp)) return lcrt_ret1(lcrt_nil());
    size_t n = strlen(buf);
    if (fmt[0] != 'L' && n && buf[n - 1] == '\n') buf[--n] = 0;
    return lcrt_ret1(lcrt_string_n(S, buf, n));
}

static LcrtRet rt_file_read(LcrtState* S, LcrtValue* args, int nargs) {
    return file_read_from(S, file_handle(S, arg(args, nargs, 0)), args, nargs, 1);
}
static LcrtRet rt_file_write(LcrtState* S, LcrtValue* args, int nargs) {
    FILE* fp = file_handle(S, arg(args, nargs, 0));
    for (int i = 1; i < nargs; ++i) fputs(check_str(S, args[i]), fp);
    return lcrt_ret1(args[0]);
}
static LcrtRet rt_file_close(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue f = arg(args, nargs, 0);
    FILE* fp = file_handle(S, f);
    int owned = lcrt_truthy(lcrt_rawget(f, lcrt_string(S, "__owned")));
    int pop = lcrt_truthy(lcrt_rawget(f, lcrt_string(S, "__popen")));
    if (owned) {
#ifdef _WIN32
        if (pop) _pclose(fp); else fclose(fp);
#else
        if (pop) pclose(fp); else fclose(fp);
#endif
    }
    lcrt_rawset(S, f, lcrt_string(S, "__file"), lcrt_integer(0));
    return lcrt_ret1(lcrt_bool(1));
}
static LcrtRet rt_file_flush(LcrtState* S, LcrtValue* args, int nargs) {
    fflush(file_handle(S, arg(args, nargs, 0)));
    return lcrt_ret1(lcrt_bool(1));
}
static LcrtRet rt_file_seek(LcrtState* S, LcrtValue* args, int nargs) {
    FILE* fp = file_handle(S, arg(args, nargs, 0));
    const char* whence = nargs > 1 ? check_str(S, args[1]) : "cur";
    long off = nargs > 2 ? (long)check_int(S, args[2]) : 0;
    int w = SEEK_CUR;
    if (strcmp(whence, "set") == 0) w = SEEK_SET;
    else if (strcmp(whence, "end") == 0) w = SEEK_END;
    fseek(fp, off, w);
    return lcrt_ret1(lcrt_integer(ftell(fp)));
}
static LcrtRet rt_file_setvbuf(LcrtState* S, LcrtValue* args, int nargs) {
    FILE* fp = file_handle(S, arg(args, nargs, 0));
    const char* mode = nargs > 1 ? check_str(S, args[1]) : "full";
    int m = _IOFBF;
    if (strcmp(mode, "no") == 0) m = _IONBF;
    else if (strcmp(mode, "line") == 0) m = _IOLBF;
    setvbuf(fp, NULL, m, 0);
    return lcrt_ret1(lcrt_bool(1));
}
static LcrtRet file_lines_iter(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    LcrtValue f = lcrt_upget(S, 0);
    return file_read_from(S, file_handle(S, f), NULL, 0, 0);
}
static LcrtRet rt_file_lines(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtUpval* u = lcrt_upval_new(S, arg(args, nargs, 0));
    return lcrt_ret1(lcrt_closure(S, file_lines_iter, 1, &u));
}
static LcrtRet rt_file_tostring(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue f = arg(args, nargs, 0);
    LcrtValue h = lcrt_rawget(f, lcrt_string(S, "__file"));
    char buf[64];
    if (h.type != LCRT_INTEGER || h.as.i == 0) snprintf(buf, sizeof(buf), "file (closed)");
    else snprintf(buf, sizeof(buf), "file (%p)", (void*)(intptr_t)h.as.i);
    return lcrt_ret1(lcrt_string(S, buf));
}

static LcrtValue io_default(LcrtState* S, const char* name) {
    return lcrt_gettable(S, lcrt_getglobal(S, "io"), lcrt_string(S, name));
}

static LcrtRet rt_io_write(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue out = io_default(S, "stdout");
    LcrtValue* buf = (LcrtValue*)malloc(sizeof(LcrtValue) * (size_t)(nargs + 1));
    buf[0] = out;
    for (int i = 0; i < nargs; ++i) buf[i + 1] = args[i];
    LcrtRet r = rt_file_write(S, buf, nargs + 1);
    free(buf);
    return r;
}
static LcrtRet rt_io_read(LcrtState* S, LcrtValue* args, int nargs) {
    return file_read_from(S, file_handle(S, io_default(S, "stdin")), args, nargs, 0);
}
static LcrtRet rt_io_open(LcrtState* S, LcrtValue* args, int nargs) {
    const char* path = check_str(S, arg(args, nargs, 0));
    const char* mode = nargs > 1 ? check_str(S, args[1]) : "r";
    FILE* fp = fopen(path, mode);
    if (!fp) return lcrt_ret1(lcrt_nil());
    return lcrt_ret1(make_file(S, fp, 1));
}
static LcrtRet rt_io_close(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue f = nargs > 0 ? args[0] : io_default(S, "stdout");
    LcrtValue a[1] = {f};
    return rt_file_close(S, a, 1);
}
static LcrtRet rt_io_flush(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    LcrtValue a[1] = {io_default(S, "stdout")};
    return rt_file_flush(S, a, 1);
}
static LcrtRet rt_io_input(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs > 0) {
        LcrtValue f = args[0].type == LCRT_STRING ? lcrt_first(rt_io_open(S, args, 1)) : args[0];
        lcrt_settable(S, lcrt_getglobal(S, "io"), lcrt_string(S, "stdin"), f);
    }
    return lcrt_ret1(io_default(S, "stdin"));
}
static LcrtRet rt_io_output(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs > 0) {
        LcrtValue mode = lcrt_string(S, "w");
        LcrtValue openargs[2] = {args[0], mode};
        LcrtValue f = args[0].type == LCRT_STRING ? lcrt_first(rt_io_open(S, openargs, 2)) : args[0];
        lcrt_settable(S, lcrt_getglobal(S, "io"), lcrt_string(S, "stdout"), f);
    }
    return lcrt_ret1(io_default(S, "stdout"));
}
static LcrtRet rt_io_type(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue v = arg(args, nargs, 0);
    if (v.type != LCRT_TABLE) return lcrt_ret1(lcrt_nil());
    LcrtValue h = lcrt_rawget(v, lcrt_string(S, "__file"));
    if (h.type != LCRT_INTEGER) return lcrt_ret1(lcrt_nil());
    return lcrt_ret1(lcrt_string(S, h.as.i == 0 ? "closed file" : "file"));
}
static LcrtRet rt_io_tmpfile(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    FILE* fp = tmpfile();
    if (!fp) return lcrt_ret1(lcrt_nil());
    return lcrt_ret1(make_file(S, fp, 1));
}
static LcrtRet rt_io_popen(LcrtState* S, LcrtValue* args, int nargs) {
    const char* cmd = check_str(S, arg(args, nargs, 0));
    const char* mode = nargs > 1 ? check_str(S, args[1]) : "r";
#ifdef _WIN32
    FILE* fp = _popen(cmd, mode);
#else
    FILE* fp = popen(cmd, mode);
#endif
    if (!fp) return lcrt_ret1(lcrt_nil());
    LcrtValue f = make_file(S, fp, 1);
    lcrt_rawset(S, f, lcrt_string(S, "__popen"), lcrt_bool(1));
    return lcrt_ret1(f);
}
static LcrtRet io_lines_iter(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    LcrtValue f = lcrt_upget(S, 0);
    LcrtValue owned = lcrt_upget(S, 1);
    LcrtRet r = file_read_from(S, file_handle(S, f), NULL, 0, 0);
    if (r.n == 1 && r.v[0].type == LCRT_NIL && lcrt_truthy(owned)) {
        LcrtValue a[1] = {f};
        rt_file_close(S, a, 1);
    }
    return r;
}
static LcrtRet rt_io_lines(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue f;
    int owned = 0;
    if (nargs > 0) {
        LcrtValue openargs[1] = {args[0]};
        f = lcrt_first(rt_io_open(S, openargs, 1));
        owned = 1;
    } else {
        f = io_default(S, "stdin");
    }
    LcrtUpval* u0 = lcrt_upval_new(S, f);
    LcrtUpval* u1 = lcrt_upval_new(S, lcrt_bool(owned));
    LcrtUpval* ups[2] = {u0, u1};
    return lcrt_ret1(lcrt_closure(S, io_lines_iter, 2, ups));
}

/* os */
static LcrtRet rt_os_clock(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S; (void)args; (void)nargs;
    return lcrt_ret1(lcrt_float((double)clock() / (double)CLOCKS_PER_SEC));
}
static long long date_field(LcrtState* S, LcrtValue table, const char* key, int def, int required) {
    LcrtValue v = lcrt_gettable(S, table, lcrt_string(S, key));
    if (v.type == LCRT_NIL) {
        if (required) lcrt_error(S, "missing date field");
        return def;
    }
    return check_int(S, v);
}

static LcrtRet rt_os_time(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type == LCRT_NIL) {
        return lcrt_ret1(lcrt_integer((long long)time(NULL)));
    }
    if (args[0].type != LCRT_TABLE) lcrt_error(S, "table expected");
    struct tm ts;
    memset(&ts, 0, sizeof(ts));
    ts.tm_year = (int)date_field(S, args[0], "year", 0, 1) - 1900;
    ts.tm_mon = (int)date_field(S, args[0], "month", 0, 1) - 1;
    ts.tm_mday = (int)date_field(S, args[0], "day", 0, 1);
    ts.tm_hour = (int)date_field(S, args[0], "hour", 12, 0);
    ts.tm_min = (int)date_field(S, args[0], "min", 0, 0);
    ts.tm_sec = (int)date_field(S, args[0], "sec", 0, 0);
    ts.tm_isdst = -1;
    LcrtValue isdst = lcrt_gettable(S, args[0], lcrt_string(S, "isdst"));
    if (isdst.type == LCRT_BOOL) ts.tm_isdst = isdst.as.b;
    time_t t = mktime(&ts);
    if (t == (time_t)-1) lcrt_error(S, "time result cannot be represented");
    lcrt_settable(S, args[0], lcrt_string(S, "year"), lcrt_integer(ts.tm_year + 1900));
    lcrt_settable(S, args[0], lcrt_string(S, "month"), lcrt_integer(ts.tm_mon + 1));
    lcrt_settable(S, args[0], lcrt_string(S, "day"), lcrt_integer(ts.tm_mday));
    lcrt_settable(S, args[0], lcrt_string(S, "hour"), lcrt_integer(ts.tm_hour));
    lcrt_settable(S, args[0], lcrt_string(S, "min"), lcrt_integer(ts.tm_min));
    lcrt_settable(S, args[0], lcrt_string(S, "sec"), lcrt_integer(ts.tm_sec));
    lcrt_settable(S, args[0], lcrt_string(S, "wday"), lcrt_integer(ts.tm_wday + 1));
    lcrt_settable(S, args[0], lcrt_string(S, "yday"), lcrt_integer(ts.tm_yday + 1));
    lcrt_settable(S, args[0], lcrt_string(S, "isdst"), lcrt_bool(ts.tm_isdst));
    return lcrt_ret1(lcrt_integer((long long)t));
}
static LcrtRet rt_os_difftime(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_float(difftime((time_t)check_int(S, arg(args, nargs, 0)), (time_t)check_int(S, arg(args, nargs, 1)))));
}
static LcrtRet rt_os_date(LcrtState* S, LcrtValue* args, int nargs) {
    const char* fmt = nargs > 0 ? check_str(S, args[0]) : "%c";
    time_t t = nargs > 1 ? (time_t)check_int(S, args[1]) : time(NULL);
    if (fmt[0] == '!') {
        ++fmt;
    }
    struct tm* tm = localtime(&t);
    char buf[256];
    if (fmt[0] == '*' && fmt[1] == 't') {
        LcrtValue t = lcrt_newtable(S);
        lcrt_settable(S, t, lcrt_string(S, "year"), lcrt_integer(tm->tm_year + 1900));
        lcrt_settable(S, t, lcrt_string(S, "month"), lcrt_integer(tm->tm_mon + 1));
        lcrt_settable(S, t, lcrt_string(S, "day"), lcrt_integer(tm->tm_mday));
        lcrt_settable(S, t, lcrt_string(S, "hour"), lcrt_integer(tm->tm_hour));
        lcrt_settable(S, t, lcrt_string(S, "min"), lcrt_integer(tm->tm_min));
        lcrt_settable(S, t, lcrt_string(S, "sec"), lcrt_integer(tm->tm_sec));
        lcrt_settable(S, t, lcrt_string(S, "wday"), lcrt_integer(tm->tm_wday + 1));
        lcrt_settable(S, t, lcrt_string(S, "yday"), lcrt_integer(tm->tm_yday + 1));
        lcrt_settable(S, t, lcrt_string(S, "isdst"), lcrt_bool(tm->tm_isdst));
        return lcrt_ret1(t);
    }
    strftime(buf, sizeof(buf), fmt[0] == '*' ? "%c" : fmt, tm);
    return lcrt_ret1(lcrt_string(S, buf));
}
static LcrtRet rt_os_execute(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1) return lcrt_ret1(lcrt_bool(1));
    int rc = system(check_str(S, args[0]));
    LcrtRet r = lcrt_ret0();
    r.v[r.n++] = lcrt_bool(rc == 0);
    r.v[r.n++] = lcrt_string(S, "exit");
    r.v[r.n++] = lcrt_integer(rc);
    return r;
}
static LcrtRet rt_os_setlocale(LcrtState* S, LcrtValue* args, int nargs) {
    const char* loc = nargs > 0 && args[0].type == LCRT_STRING ? args[0].as.s->data : NULL;
    int cat = LC_ALL;
    if (nargs > 1 && args[1].type == LCRT_STRING) {
        const char* c = args[1].as.s->data;
        if (strcmp(c, "numeric") == 0) cat = LC_NUMERIC;
        else if (strcmp(c, "time") == 0) cat = LC_TIME;
        else if (strcmp(c, "ctype") == 0) cat = LC_CTYPE;
        else if (strcmp(c, "collate") == 0) cat = LC_COLLATE;
        else if (strcmp(c, "monetary") == 0) cat = LC_MONETARY;
    }
    const char* r = setlocale(cat, loc);
    return lcrt_ret1(r ? lcrt_string(S, r) : lcrt_nil());
}
static LcrtRet rt_os_tmpname(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    char buf[L_tmpnam];
    if (!tmpnam(buf)) lcrt_error(S, "unable to generate tmpname");
    return lcrt_ret1(lcrt_string(S, buf));
}
static LcrtRet rt_os_exit(LcrtState* S, LcrtValue* args, int nargs) {
    int code = 0;
    if (nargs > 0) {
        if (args[0].type == LCRT_BOOL) code = args[0].as.b ? 0 : 1;
        else code = (int)check_int(S, args[0]);
    }
    exit(code);
}
static LcrtRet rt_os_getenv(LcrtState* S, LcrtValue* args, int nargs) {
    const char* v = getenv(check_str(S, arg(args, nargs, 0)));
    return lcrt_ret1(v ? lcrt_string(S, v) : lcrt_nil());
}
static LcrtRet rt_os_remove(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_bool(remove(check_str(S, arg(args, nargs, 0))) == 0));
}
static LcrtRet rt_os_rename(LcrtState* S, LcrtValue* args, int nargs) {
    return lcrt_ret1(lcrt_bool(rename(check_str(S, arg(args, nargs, 0)), check_str(S, arg(args, nargs, 1))) == 0));
}

/* utf8 */
static LcrtRet rt_utf8_len(LcrtState* S, LcrtValue* args, int nargs) {
    const unsigned char* s = (const unsigned char*)check_str(S, arg(args, nargs, 0));
    long long n = 0;
    for (size_t i = 0; s[i];) {
        unsigned char c = s[i];
        if (c < 0x80) i += 1;
        else if ((c & 0xE0) == 0xC0) i += 2;
        else if ((c & 0xF0) == 0xE0) i += 3;
        else i += 4;
        ++n;
    }
    return lcrt_ret1(lcrt_integer(n));
}

static LcrtRet rt_utf8_char(LcrtState* S, LcrtValue* args, int nargs) {
    char buf[1024];
    size_t used = 0;
    for (int i = 0; i < nargs; ++i) {
        unsigned long cp = (unsigned long)check_int(S, args[i]);
        if (cp <= 0x7F) buf[used++] = (char)cp;
        else if (cp <= 0x7FF) {
            buf[used++] = (char)(0xC0 | (cp >> 6));
            buf[used++] = (char)(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
            buf[used++] = (char)(0xE0 | (cp >> 12));
            buf[used++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            buf[used++] = (char)(0x80 | (cp & 0x3F));
        } else {
            buf[used++] = (char)(0xF0 | (cp >> 18));
            buf[used++] = (char)(0x80 | ((cp >> 12) & 0x3F));
            buf[used++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            buf[used++] = (char)(0x80 | (cp & 0x3F));
        }
    }
    return lcrt_ret1(lcrt_string_n(S, buf, used));
}

static int utf8_decode(const unsigned char* s, size_t* i, unsigned long* cp) {
    unsigned char c = s[*i];
    if (c < 0x80) { *cp = c; *i += 1; return 1; }
    if ((c & 0xE0) == 0xC0) { *cp = c & 0x1F; *i += 2; }
    else if ((c & 0xF0) == 0xE0) { *cp = c & 0x0F; *i += 3; }
    else { *cp = c & 0x07; *i += 4; }
    return 1;
}

static LcrtRet rt_utf8_codepoint(LcrtState* S, LcrtValue* args, int nargs) {
    const unsigned char* s = (const unsigned char*)check_str(S, arg(args, nargs, 0));
    size_t len = strlen((const char*)s);
    long long i = nargs > 1 ? check_int(S, args[1]) : 1;
    long long j = nargs > 2 ? check_int(S, args[2]) : i;
    if (i < 0) i = (long long)len + i + 1;
    if (j < 0) j = (long long)len + j + 1;
    LcrtRet r = lcrt_ret0();
    size_t p = (size_t)(i < 1 ? 0 : i - 1);
    while (p < len && (long long)p < j && r.n < LCRT_MAXRET) {
        unsigned long cp = 0;
        size_t start = p;
        utf8_decode(s, &p, &cp);
        if (p > start + 1) {
            cp = s[start] & ((1 << (8 - (p - start))) - 1);
            for (size_t k = start + 1; k < p && k < len; ++k) cp = (cp << 6) | (s[k] & 0x3F);
        }
        r.v[r.n++] = lcrt_integer((long long)cp);
    }
    return r;
}

static LcrtRet rt_utf8_offset(LcrtState* S, LcrtValue* args, int nargs) {
    const unsigned char* s = (const unsigned char*)check_str(S, arg(args, nargs, 0));
    size_t len = strlen((const char*)s);
    long long n = check_int(S, arg(args, nargs, 1));
    long long i = nargs > 2 ? check_int(S, args[2]) : (n >= 0 ? 1 : (long long)len + 1);
    if (i < 0) i = (long long)len + i + 1;
    size_t p = (size_t)(i < 1 ? 0 : i - 1);
    if (n == 0) {
        while (p > 0 && (s[p] & 0xC0) == 0x80) p--;
    } else if (n > 0) {
        while (n > 1 && p < len) {
            unsigned long cp;
            utf8_decode(s, &p, &cp);
            n--;
        }
    } else {
        while (n < 0 && p > 0) {
            do { p--; } while (p > 0 && (s[p] & 0xC0) == 0x80);
            n++;
        }
    }
    return lcrt_ret1(lcrt_integer((long long)p + 1));
}

static LcrtRet utf8_codes_iter(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    LcrtValue src = lcrt_upget(S, 0);
    LcrtValue st = lcrt_upget(S, 1);
    const unsigned char* s = (const unsigned char*)src.as.s->data;
    size_t len = src.as.s->len;
    long long pos = lcrt_rawget(st, lcrt_integer(1)).as.i;
    if (pos < 1) pos = 1;
    size_t p = (size_t)pos - 1;
    if (p >= len) return lcrt_ret0();
    unsigned long cp = 0;
    size_t start = p;
    utf8_decode(s, &p, &cp);
    if (p > start + 1) {
        cp = s[start] & ((1 << (8 - (p - start))) - 1);
        for (size_t k = start + 1; k < p && k < len; ++k) cp = (cp << 6) | (s[k] & 0x3F);
    }
    lcrt_rawset(S, st, lcrt_integer(1), lcrt_integer((long long)p + 1));
    LcrtValue out[2] = {lcrt_integer((long long)start + 1), lcrt_integer((long long)cp)};
    return lcrt_retn(out, 2);
}

static LcrtRet rt_utf8_codes(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue st = lcrt_newtable(S);
    lcrt_rawset(S, st, lcrt_integer(1), lcrt_integer(1));
    LcrtUpval* u0 = lcrt_upval_new(S, arg(args, nargs, 0));
    LcrtUpval* u1 = lcrt_upval_new(S, st);
    LcrtUpval* ups[2] = {u0, u1};
    return lcrt_ret1(lcrt_closure(S, utf8_codes_iter, 2, ups));
}

/* coroutine - Windows fibers */
#ifdef _WIN32
static VOID CALLBACK co_fiber(PVOID param) {
    LcrtThread* th = (LcrtThread*)param;
    LcrtRet r = th->closure->f(th->S, th->resume_args, th->resume_nargs);
    th->yield = r;
    th->status = 3;
    SwitchToFiber(th->caller);
}

static LcrtRet rt_co_create(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_FUNCTION) lcrt_error(S, "coroutine.create needs a function");
    LcrtThread* th = (LcrtThread*)calloc(1, sizeof(LcrtThread));
    th->S = S;
    th->closure = args[0].as.f;
    th->status = 0;
    th->fiber = CreateFiber(0, co_fiber, th);
    lcrt_thread_register(S, th);
    LcrtValue v = lcrt_nil();
    v.type = LCRT_THREAD;
    v.as.th = th;
    return lcrt_ret1(v);
}

static LcrtRet rt_co_resume(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_THREAD) lcrt_error(S, "coroutine expected");
    LcrtThread* th = args[0].as.th;
    if (th->status == 3) {
        LcrtRet r = lcrt_ret0();
        r.v[r.n++] = lcrt_bool(0);
        r.v[r.n++] = lcrt_string(S, "cannot resume dead coroutine");
        return r;
    }
    static int fiber_ready = 0;
    if (!fiber_ready) {
        ConvertThreadToFiber(NULL);
        fiber_ready = 1;
    }
    th->resume_args = args + 1;
    th->resume_nargs = nargs - 1;
    th->caller = GetCurrentFiber();
    th->status = 1;
    LcrtThread* prev = lcrt_current_thread(S);
    lcrt_set_current_thread(S, th);
    SwitchToFiber(th->fiber);
    lcrt_set_current_thread(S, prev);
    LcrtRet out = lcrt_ret0();
    out.v[out.n++] = lcrt_bool(1);
    for (int i = 0; i < th->yield.n && out.n < LCRT_MAXRET; ++i) out.v[out.n++] = th->yield.v[i];
    return out;
}

static LcrtRet rt_co_yield(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtThread* th = lcrt_current_thread(S);
    if (!th) lcrt_error(S, "attempt to yield from outside a coroutine");
    th->yield = lcrt_retn(args, nargs);
    th->status = 0;
    SwitchToFiber(th->caller);
    return lcrt_retn(th->resume_args, th->resume_nargs);
}

static LcrtRet rt_co_status(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_THREAD) lcrt_error(S, "coroutine expected");
    int st = args[0].as.th->status;
    const char* name = st == 0 ? "suspended" : st == 1 ? "running" : st == 2 ? "normal" : "dead";
    return lcrt_ret1(lcrt_string(S, name));
}

static LcrtRet rt_co_running(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    if (!lcrt_current_thread(S)) return lcrt_ret1(lcrt_nil());
    LcrtValue v = lcrt_nil();
    v.type = LCRT_THREAD;
    v.as.th = lcrt_current_thread(S);
    LcrtValue out[2] = {v, lcrt_bool(0)};
    return lcrt_retn(out, 2);
}

static LcrtRet rt_co_isyieldable(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args; (void)nargs;
    return lcrt_ret1(lcrt_bool(lcrt_current_thread(S) != NULL));
}

static LcrtRet wrap_call(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue co = lcrt_upget(S, 0);
    LcrtValue rargs[LCRT_MAXRET];
    rargs[0] = co;
    for (int i = 0; i < nargs && i + 1 < LCRT_MAXRET; ++i) rargs[i + 1] = args[i];
    LcrtRet r = rt_co_resume(S, rargs, nargs + 1);
    if (r.n > 0 && r.v[0].type == LCRT_BOOL && !r.v[0].as.b) {
        lcrt_error_value(S, r.n > 1 ? r.v[1] : lcrt_string(S, "coroutine error"));
    }
    LcrtRet out = lcrt_ret0();
    for (int i = 1; i < r.n && out.n < LCRT_MAXRET; ++i) out.v[out.n++] = r.v[i];
    return out;
}

static LcrtRet rt_co_wrap(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtRet co = rt_co_create(S, args, nargs);
    LcrtUpval* u = lcrt_upval_new(S, co.v[0]);
    return lcrt_ret1(lcrt_closure(S, wrap_call, 1, &u));
}

static LcrtRet rt_co_close(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_THREAD) lcrt_error(S, "coroutine expected");
    args[0].as.th->status = 3;
    return lcrt_ret1(lcrt_bool(1));
}
#endif

static LcrtRet rt_require(LcrtState* S, LcrtValue* args, int nargs) {
    const char* name = check_str(S, arg(args, nargs, 0));
    LcrtValue pkg = lcrt_getglobal(S, "package");
    LcrtValue loaded = lcrt_gettable(S, pkg, lcrt_string(S, "loaded"));
    LcrtValue mod = lcrt_gettable(S, loaded, lcrt_string(S, name));
    if (mod.type != LCRT_NIL) return lcrt_ret1(mod);
    LcrtValue preload = lcrt_gettable(S, pkg, lcrt_string(S, "preload"));
    LcrtValue loader = lcrt_gettable(S, preload, lcrt_string(S, name));
    if (loader.type != LCRT_FUNCTION) {
        LcrtValue pathv = lcrt_gettable(S, pkg, lcrt_string(S, "path"));
        const char* path = pathv.type == LCRT_STRING ? pathv.as.s->data : "./?.lua";
        char file[512];
        file[0] = 0;
        const char* p = path;
        while (*p && !file[0]) {
            const char* sep = strchr(p, ';');
            size_t n = sep ? (size_t)(sep - p) : strlen(p);
            char tmpl[256];
            if (n >= sizeof(tmpl)) n = sizeof(tmpl) - 1;
            memcpy(tmpl, p, n);
            tmpl[n] = 0;
            char* q = strstr(tmpl, "?");
            if (q) {
                *q = 0;
                snprintf(file, sizeof(file), "%s%s%s", tmpl, name, q + 1);
                FILE* f = fopen(file, "rb");
                if (f) fclose(f);
                else file[0] = 0;
            }
            p = sep ? sep + 1 : p + n;
        }
        if (!file[0]) lcrt_error(S, "module not found");
        LcrtValue fargs[1] = {lcrt_string(S, file)};
        loader = lcrt_first(rt_loadfile(S, fargs, 1));
    }
    LcrtValue a[1] = {lcrt_string(S, name)};
    LcrtValue r = lcrt_call(S, loader, a, 1);
    if (r.type == LCRT_NIL) r = lcrt_bool(1);
    lcrt_settable(S, loaded, lcrt_string(S, name), r);
    return lcrt_ret1(r);
}

void lcrt_openlibs(LcrtState* S) {
    set_global_fn(S, "print", rt_print);
    set_global_fn(S, "type", rt_type);
    set_global_fn(S, "tostring", rt_tostring);
    set_global_fn(S, "tonumber", rt_tonumber);
    set_global_fn(S, "assert", rt_assert);
    set_global_fn(S, "error", rt_error);
    set_global_fn(S, "pcall", rt_pcall);
    set_global_fn(S, "xpcall", rt_xpcall);
    set_global_fn(S, "select", rt_select);
    set_global_fn(S, "pairs", rt_pairs);
    set_global_fn(S, "ipairs", rt_ipairs);
    set_global_fn(S, "next", rt_next2);
    set_global_fn(S, "getmetatable", rt_getmetatable);
    set_global_fn(S, "setmetatable", rt_setmetatable);
    set_global_fn(S, "rawequal", rt_rawequal);
    set_global_fn(S, "rawget", rt_rawget);
    set_global_fn(S, "rawset", rt_rawset);
    set_global_fn(S, "rawlen", rt_rawlen);
    set_global_fn(S, "collectgarbage", rt_collectgarbage);
    set_global_fn(S, "warn", rt_warn);
    set_global_fn(S, "load", rt_load);
    set_global_fn(S, "loadfile", rt_loadfile);
    set_global_fn(S, "dofile", rt_dofile);
    set_global_fn(S, "require", rt_require);

    lcrt_setglobal(S, "_G", lcrt_globals(S));
    lcrt_setglobal(S, "_VERSION", lcrt_string(S, "Lua 5.4"));

    LcrtValue string = lcrt_newtable(S);
    set_field_fn(S, string, "len", rt_str_len);
    set_field_fn(S, string, "sub", rt_str_sub);
    set_field_fn(S, string, "lower", rt_str_lower);
    set_field_fn(S, string, "upper", rt_str_upper);
    set_field_fn(S, string, "rep", rt_str_rep);
    set_field_fn(S, string, "reverse", rt_str_reverse);
    set_field_fn(S, string, "byte", rt_str_byte);
    set_field_fn(S, string, "char", rt_str_char);
    set_field_fn(S, string, "find", rt_str_find);
    set_field_fn(S, string, "match", rt_str_match);
    set_field_fn(S, string, "gmatch", rt_str_gmatch);
    set_field_fn(S, string, "format", rt_str_format);
    set_field_fn(S, string, "gsub", rt_str_gsub);
    set_field_fn(S, string, "pack", rt_str_pack);
    set_field_fn(S, string, "unpack", rt_str_unpack);
    set_field_fn(S, string, "packsize", rt_str_packsize);
    lcrt_setglobal(S, "string", string);
    LcrtValue smt = lcrt_newtable(S);
    lcrt_settable(S, smt, lcrt_string(S, "__index"), string);
    lcrt_setmeta(S, lcrt_string(S, ""), smt);

    LcrtValue table = lcrt_newtable(S);
    set_field_fn(S, table, "insert", rt_tab_insert);
    set_field_fn(S, table, "remove", rt_tab_remove);
    set_field_fn(S, table, "concat", rt_tab_concat);
    set_field_fn(S, table, "unpack", rt_tab_unpack);
    set_field_fn(S, table, "pack", rt_tab_pack);
    set_field_fn(S, table, "move", rt_tab_move);
    set_field_fn(S, table, "sort", rt_tab_sort);
    lcrt_setglobal(S, "table", table);

    LcrtValue math = lcrt_newtable(S);
    set_field_fn(S, math, "abs", rt_math_abs);
    set_field_fn(S, math, "sin", rt_math_sin);
    set_field_fn(S, math, "cos", rt_math_cos);
    set_field_fn(S, math, "tan", rt_math_tan);
    set_field_fn(S, math, "asin", rt_math_asin);
    set_field_fn(S, math, "acos", rt_math_acos);
    set_field_fn(S, math, "atan", rt_math_atan);
    set_field_fn(S, math, "exp", rt_math_exp);
    set_field_fn(S, math, "sqrt", rt_math_sqrt);
    set_field_fn(S, math, "floor", rt_math_floor);
    set_field_fn(S, math, "ceil", rt_math_ceil);
    set_field_fn(S, math, "deg", rt_math_deg);
    set_field_fn(S, math, "rad", rt_math_rad);
    set_field_fn(S, math, "log", rt_math_log);
    set_field_fn(S, math, "fmod", rt_math_fmod);
    set_field_fn(S, math, "modf", rt_math_modf);
    set_field_fn(S, math, "max", rt_math_max);
    set_field_fn(S, math, "min", rt_math_min);
    set_field_fn(S, math, "type", rt_math_type);
    set_field_fn(S, math, "tointeger", rt_math_tointeger);
    set_field_fn(S, math, "ult", rt_math_ult);
    set_field_fn(S, math, "random", rt_math_random);
    set_field_fn(S, math, "randomseed", rt_math_randomseed);
    lcrt_settable(S, math, lcrt_string(S, "pi"), lcrt_float(3.14159265358979323846));
    lcrt_settable(S, math, lcrt_string(S, "huge"), lcrt_float(HUGE_VAL));
    lcrt_settable(S, math, lcrt_string(S, "maxinteger"), lcrt_integer(LLONG_MAX));
    lcrt_settable(S, math, lcrt_string(S, "mininteger"), lcrt_integer(LLONG_MIN));
    lcrt_setglobal(S, "math", math);

    LcrtValue methods = lcrt_newtable(S);
    set_field_fn(S, methods, "read", rt_file_read);
    set_field_fn(S, methods, "write", rt_file_write);
    set_field_fn(S, methods, "close", rt_file_close);
    set_field_fn(S, methods, "flush", rt_file_flush);
    set_field_fn(S, methods, "seek", rt_file_seek);
    set_field_fn(S, methods, "lines", rt_file_lines);
    set_field_fn(S, methods, "setvbuf", rt_file_setvbuf);
    g_file_meta = lcrt_newtable(S);
    lcrt_gc_root(S, &g_file_meta);
    lcrt_settable(S, g_file_meta, lcrt_string(S, "__index"), methods);
    lcrt_settable(S, g_file_meta, lcrt_string(S, "__close"), builtin(S, rt_file_close));
    lcrt_settable(S, g_file_meta, lcrt_string(S, "__tostring"), builtin(S, rt_file_tostring));

    LcrtValue io = lcrt_newtable(S);
    set_field_fn(S, io, "write", rt_io_write);
    set_field_fn(S, io, "read", rt_io_read);
    set_field_fn(S, io, "open", rt_io_open);
    set_field_fn(S, io, "close", rt_io_close);
    set_field_fn(S, io, "flush", rt_io_flush);
    set_field_fn(S, io, "input", rt_io_input);
    set_field_fn(S, io, "output", rt_io_output);
    set_field_fn(S, io, "lines", rt_io_lines);
    set_field_fn(S, io, "type", rt_io_type);
    set_field_fn(S, io, "tmpfile", rt_io_tmpfile);
    set_field_fn(S, io, "popen", rt_io_popen);
    lcrt_settable(S, io, lcrt_string(S, "stdin"), make_file(S, stdin, 0));
    lcrt_settable(S, io, lcrt_string(S, "stdout"), make_file(S, stdout, 0));
    lcrt_settable(S, io, lcrt_string(S, "stderr"), make_file(S, stderr, 0));
    lcrt_setglobal(S, "io", io);

    LcrtValue os = lcrt_newtable(S);
    set_field_fn(S, os, "clock", rt_os_clock);
    set_field_fn(S, os, "time", rt_os_time);
    set_field_fn(S, os, "date", rt_os_date);
    set_field_fn(S, os, "difftime", rt_os_difftime);
    set_field_fn(S, os, "exit", rt_os_exit);
    set_field_fn(S, os, "getenv", rt_os_getenv);
    set_field_fn(S, os, "remove", rt_os_remove);
    set_field_fn(S, os, "rename", rt_os_rename);
    set_field_fn(S, os, "execute", rt_os_execute);
    set_field_fn(S, os, "setlocale", rt_os_setlocale);
    set_field_fn(S, os, "tmpname", rt_os_tmpname);
    lcrt_setglobal(S, "os", os);

    LcrtValue utf8 = lcrt_newtable(S);
    set_field_fn(S, utf8, "len", rt_utf8_len);
    set_field_fn(S, utf8, "char", rt_utf8_char);
    set_field_fn(S, utf8, "codepoint", rt_utf8_codepoint);
    set_field_fn(S, utf8, "offset", rt_utf8_offset);
    set_field_fn(S, utf8, "codes", rt_utf8_codes);
    lcrt_settable(S, utf8, lcrt_string(S, "charpattern"), lcrt_string(S, "[%z\x01-\x7F\xC2-\xF4][\x80-\xBF]*"));
    lcrt_setglobal(S, "utf8", utf8);

#ifdef _WIN32
    LcrtValue co = lcrt_newtable(S);
    set_field_fn(S, co, "create", rt_co_create);
    set_field_fn(S, co, "resume", rt_co_resume);
    set_field_fn(S, co, "yield", rt_co_yield);
    set_field_fn(S, co, "status", rt_co_status);
    set_field_fn(S, co, "running", rt_co_running);
    set_field_fn(S, co, "isyieldable", rt_co_isyieldable);
    set_field_fn(S, co, "wrap", rt_co_wrap);
    set_field_fn(S, co, "close", rt_co_close);
    lcrt_setglobal(S, "coroutine", co);
#endif

    LcrtValue package = lcrt_newtable(S);
    lcrt_settable(S, package, lcrt_string(S, "loaded"), lcrt_newtable(S));
    lcrt_settable(S, package, lcrt_string(S, "preload"), lcrt_newtable(S));
    lcrt_settable(S, package, lcrt_string(S, "path"), lcrt_string(S, "./?.lua;./?/init.lua"));
    lcrt_settable(S, package, lcrt_string(S, "cpath"), lcrt_string(S, "./?.dll"));
    lcrt_setglobal(S, "package", package);

    LcrtValue debug = lcrt_newtable(S);
    set_field_fn(S, debug, "traceback", rt_debug_traceback);
    set_field_fn(S, debug, "getinfo", rt_debug_getinfo);
    set_field_fn(S, debug, "getmetatable", rt_debug_getmetatable);
    set_field_fn(S, debug, "setmetatable", rt_debug_setmetatable);
    set_field_fn(S, debug, "getregistry", rt_debug_getregistry);
    set_field_fn(S, debug, "getupvalue", rt_debug_getupvalue);
    set_field_fn(S, debug, "setupvalue", rt_debug_setupvalue);
    set_field_fn(S, debug, "upvalueid", rt_debug_upvalueid);
    set_field_fn(S, debug, "getlocal", rt_debug_getlocal);
    set_field_fn(S, debug, "sethook", rt_debug_sethook);
    set_field_fn(S, debug, "gethook", rt_debug_gethook);
    lcrt_setglobal(S, "debug", debug);
    lcrt_refresh_stdlib(S);
}

typedef struct LcrtStdName {
    const char* lib;
    const char* name;
} LcrtStdName;

static const LcrtStdName k_stdlib[] = {
    {NULL, "print"}, {NULL, "type"}, {NULL, "tostring"}, {NULL, "tonumber"},
    {NULL, "assert"}, {NULL, "error"}, {NULL, "pcall"}, {NULL, "xpcall"},
    {NULL, "select"}, {NULL, "pairs"}, {NULL, "ipairs"}, {NULL, "next"},
    {NULL, "getmetatable"}, {NULL, "setmetatable"}, {NULL, "rawequal"},
    {NULL, "rawget"}, {NULL, "rawset"}, {NULL, "rawlen"}, {NULL, "collectgarbage"},
    {NULL, "warn"}, {NULL, "load"}, {NULL, "loadfile"}, {NULL, "dofile"}, {NULL, "require"},
    {"string", "len"}, {"string", "sub"}, {"string", "lower"}, {"string", "upper"},
    {"string", "rep"}, {"string", "reverse"}, {"string", "byte"}, {"string", "char"},
    {"string", "find"}, {"string", "match"}, {"string", "gmatch"}, {"string", "format"},
    {"string", "gsub"}, {"string", "pack"}, {"string", "unpack"}, {"string", "packsize"},
    {"table", "insert"}, {"table", "remove"}, {"table", "concat"}, {"table", "unpack"},
    {"table", "pack"}, {"table", "move"}, {"table", "sort"},
    {"math", "abs"}, {"math", "sin"}, {"math", "cos"}, {"math", "tan"},
    {"math", "asin"}, {"math", "acos"}, {"math", "atan"}, {"math", "exp"},
    {"math", "sqrt"}, {"math", "floor"}, {"math", "ceil"}, {"math", "deg"},
    {"math", "rad"}, {"math", "log"}, {"math", "fmod"}, {"math", "modf"},
    {"math", "max"}, {"math", "min"}, {"math", "type"}, {"math", "tointeger"},
    {"math", "ult"}, {"math", "random"}, {"math", "randomseed"},
    {"io", "write"}, {"io", "read"}, {"io", "open"}, {"io", "close"},
    {"io", "flush"}, {"io", "input"}, {"io", "output"}, {"io", "lines"},
    {"io", "type"}, {"io", "tmpfile"}, {"io", "popen"},
    {"os", "clock"}, {"os", "time"}, {"os", "date"}, {"os", "difftime"},
    {"os", "exit"}, {"os", "getenv"}, {"os", "remove"}, {"os", "rename"},
    {"os", "execute"}, {"os", "setlocale"}, {"os", "tmpname"},
    {"utf8", "len"}, {"utf8", "char"}, {"utf8", "codepoint"}, {"utf8", "offset"},
    {"utf8", "codes"},
    {"coroutine", "create"}, {"coroutine", "resume"}, {"coroutine", "yield"},
    {"coroutine", "status"}, {"coroutine", "running"}, {"coroutine", "isyieldable"},
    {"coroutine", "wrap"}, {"coroutine", "close"},
    {"debug", "traceback"}, {"debug", "getinfo"}, {"debug", "getmetatable"},
    {"debug", "setmetatable"}, {"debug", "getregistry"}, {"debug", "getupvalue"},
    {"debug", "setupvalue"}, {"debug", "upvalueid"}, {"debug", "getlocal"},
    {"debug", "sethook"}, {"debug", "gethook"},
};

void lcrt_refresh_stdlib(LcrtState* S) {
    int n = (int)(sizeof(k_stdlib) / sizeof(k_stdlib[0]));
    if (n > 192) n = 192;
    for (int i = 0; i < n; ++i) {
        LcrtValue fn = lcrt_nil();
        if (!k_stdlib[i].lib) {
            fn = lcrt_rawget(lcrt_globals(S), lcrt_string(S, k_stdlib[i].name));
        } else {
            LcrtValue lib = lcrt_rawget(lcrt_globals(S), lcrt_string(S, k_stdlib[i].lib));
            if (lib.type == LCRT_TABLE) {
                fn = lcrt_rawget(lib, lcrt_string(S, k_stdlib[i].name));
            }
        }
        lcrt_stdlib_set(S, i, (fn.type == LCRT_FUNCTION) ? fn.as.f : NULL);
    }
}
