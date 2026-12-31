#pragma once

#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LCRT_MAXRET 32

typedef enum LcrtType {
    LCRT_NIL = 0,
    LCRT_BOOL,
    LCRT_INTEGER,
    LCRT_FLOAT,
    LCRT_STRING,
    LCRT_TABLE,
    LCRT_FUNCTION,
    LCRT_THREAD,
    LCRT_USERDATA
} LcrtType;

typedef struct LcrtString LcrtString;
typedef struct LcrtTable LcrtTable;
typedef struct LcrtClosure LcrtClosure;
typedef struct LcrtUpval LcrtUpval;
typedef struct LcrtThread LcrtThread;
typedef struct LcrtUserdata LcrtUserdata;
typedef struct LcrtState LcrtState;
typedef struct LcrtValue LcrtValue;
typedef struct LcrtRet LcrtRet;

typedef LcrtRet (*LcrtCFunc)(LcrtState* S, LcrtValue* args, int nargs);

struct LcrtValue {
    LcrtType type;
    union {
        int b;
        long long i;
        double n;
        LcrtString* s;
        LcrtTable* t;
        LcrtClosure* f;
        LcrtThread* th;
        LcrtUserdata* u;
    } as;
};

struct LcrtRet {
    int n;
    LcrtValue v[LCRT_MAXRET];
};

struct LcrtUpval {
    LcrtValue v;
    unsigned char marked;
    LcrtUpval* next;
};

LcrtState* lcrt_newstate(void);
void lcrt_close(LcrtState* S);

LcrtValue lcrt_nil(void);
LcrtValue lcrt_bool(int v);
LcrtValue lcrt_integer(long long v);
LcrtValue lcrt_float(double v);
LcrtValue lcrt_number(double v);
LcrtValue lcrt_string(LcrtState* S, const char* s);
LcrtValue lcrt_string_n(LcrtState* S, const char* s, size_t n);
LcrtValue lcrt_function(LcrtCFunc f);
LcrtValue lcrt_closure(LcrtState* S, LcrtCFunc f, int nup, LcrtUpval** ups);
LcrtValue lcrt_current_func(LcrtState* S);
LcrtValue lcrt_newtable(LcrtState* S);
LcrtValue lcrt_newuserdata(LcrtState* S, void* ptr, size_t size);
LcrtValue lcrt_newlightuserdata(LcrtState* S, void* ptr);
void* lcrt_userdata_ptr(LcrtValue v);
int lcrt_userdata_is_light(LcrtValue v);
int lcrt_userdata_nuv(LcrtValue v);
LcrtValue lcrt_userdata_uv(LcrtValue v, int n);
int lcrt_userdata_setuv(LcrtValue v, int n, LcrtValue uv);
void lcrt_userdata_set_gc(LcrtValue v, void (*gc)(void* ptr));
LcrtUpval* lcrt_upval_new(LcrtState* S, LcrtValue v);

LcrtRet lcrt_ret0(void);
LcrtRet lcrt_ret1(LcrtValue v);
LcrtRet lcrt_retn(const LcrtValue* vals, int n);
LcrtValue lcrt_first(LcrtRet r);

int lcrt_truthy(LcrtValue v);
int lcrt_equal(LcrtState* S, LcrtValue a, LcrtValue b);
int lcrt_rawequal(LcrtValue a, LcrtValue b);
int lcrt_is_number(LcrtValue v);
LcrtValue lcrt_len(LcrtState* S, LcrtValue v);
LcrtValue lcrt_neg(LcrtState* S, LcrtValue v);
LcrtValue lcrt_bnot(LcrtState* S, LcrtValue v);
LcrtValue lcrt_add(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_sub(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_mul(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_div(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_idiv(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_mod(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_pow(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_band(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_bor(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_bxor(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_shl(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_shr(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_concat(LcrtState* S, LcrtValue a, LcrtValue b);
void lcrt_concat_local(LcrtState* S, LcrtValue* dest, LcrtValue b);
void lcrt_escape(LcrtValue v);
LcrtValue lcrt_lt(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_le(LcrtState* S, LcrtValue a, LcrtValue b);
LcrtValue lcrt_and(LcrtValue a, LcrtValue b);
LcrtValue lcrt_or(LcrtValue a, LcrtValue b);
int lcrt_for_continue(LcrtValue i, LcrtValue limit, LcrtValue step);

LcrtValue lcrt_getglobal(LcrtState* S, const char* name);
void lcrt_setglobal(LcrtState* S, const char* name, LcrtValue v);
LcrtValue lcrt_gettable(LcrtState* S, LcrtValue table, LcrtValue key);
void lcrt_settable(LcrtState* S, LcrtValue table, LcrtValue key, LcrtValue value);
long long lcrt_geti_i(LcrtState* S, LcrtValue table, long long key);
void lcrt_seti_i(LcrtState* S, LcrtValue table, long long key, long long value);
double lcrt_geti_n(LcrtState* S, LcrtValue table, long long key);
void lcrt_seti_n(LcrtState* S, LcrtValue table, long long key, double value);
void lcrt_seti_s(LcrtState* S, LcrtValue table, long long key, LcrtValue value);
LcrtValue lcrt_table_concat(LcrtState* S, LcrtValue table, const char* sep, long long i, long long j);
LcrtValue lcrt_table_concatv(LcrtState* S, LcrtValue table, LcrtValue sep, long long i, long long j);
LcrtValue lcrt_rawget(LcrtValue table, LcrtValue key);
void lcrt_rawset(LcrtState* S, LcrtValue table, LcrtValue key, LcrtValue value);
LcrtValue lcrt_call(LcrtState* S, LcrtValue fn, LcrtValue* args, int nargs);
LcrtRet lcrt_call_ret(LcrtState* S, LcrtValue fn, LcrtValue* args, int nargs);
LcrtValue lcrt_call0(LcrtState* S, LcrtValue fn);
LcrtValue lcrt_call1(LcrtState* S, LcrtValue fn, LcrtValue a);
LcrtValue lcrt_call2(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b);
LcrtValue lcrt_call3(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c);
LcrtValue lcrt_call4(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d);
LcrtRet lcrt_call_direct(LcrtState* S, LcrtClosure* cl, LcrtValue* args, int nargs);
LcrtValue lcrt_call_direct0(LcrtState* S, LcrtClosure* cl);
LcrtValue lcrt_call_direct1(LcrtState* S, LcrtClosure* cl, LcrtValue a);
LcrtValue lcrt_call_direct2(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b);
LcrtValue lcrt_call_direct3(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c);
LcrtValue lcrt_call_direct4(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d);
LcrtRet lcrt_call_direct_ret0(LcrtState* S, LcrtClosure* cl);
LcrtRet lcrt_call_direct_ret1(LcrtState* S, LcrtClosure* cl, LcrtValue a);
LcrtRet lcrt_call_direct_ret2(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b);
LcrtRet lcrt_call_direct_ret3(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c);
LcrtRet lcrt_call_direct_ret4(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d);
LcrtRet lcrt_call_ret0(LcrtState* S, LcrtValue fn);
LcrtRet lcrt_call_ret1(LcrtState* S, LcrtValue fn, LcrtValue a);
LcrtRet lcrt_call_ret2(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b);
LcrtRet lcrt_call_ret3(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c);
LcrtRet lcrt_call_ret4(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d);
LcrtValue lcrt_upget(LcrtState* S, int idx);
void lcrt_upset(LcrtState* S, int idx, LcrtValue v);
LcrtUpval* lcrt_upval(LcrtState* S, int idx);

LcrtValue lcrt_getmeta(LcrtState* S, LcrtValue v);
int lcrt_setmeta(LcrtState* S, LcrtValue v, LcrtValue mt);

void lcrt_error(LcrtState* S, const char* msg);
void lcrt_error_value(LcrtState* S, LcrtValue v);
void lcrt_setsource(LcrtState* S, const char* source);
void lcrt_setline(LcrtState* S, int line);
const char* lcrt_getsource(LcrtState* S);
int lcrt_getline(LcrtState* S);
void lcrt_tbc_enter(LcrtState* S);
void lcrt_tbc_add(LcrtState* S, LcrtValue v);
void lcrt_tbc_leave(LcrtState* S);
void lcrt_tbc_closeall(LcrtState* S);
void lcrt_tbc_unwind(LcrtState* S, int n);
int lcrt_tbc_depth(LcrtState* S);
LcrtValue lcrt_registry(LcrtState* S);
LcrtRet lcrt_pcall(LcrtState* S, LcrtValue fn, LcrtValue* args, int nargs);
LcrtRet lcrt_next(LcrtState* S, LcrtValue table, LcrtValue key);

void lcrt_print(LcrtState* S, LcrtValue* args, int nargs);
const char* lcrt_tostring(LcrtState* S, LcrtValue v);
const char* lcrt_typename(LcrtValue v);
void lcrt_openlibs(LcrtState* S);
void lcrt_gc(LcrtState* S);
void lcrt_gc_root(LcrtState* S, LcrtValue* slot);
void lcrt_gc_root_range(LcrtState* S, LcrtValue* slots, int n);
size_t lcrt_gc_bytes(LcrtState* S);
void lcrt_thread_register(LcrtState* S, LcrtThread* th);
LcrtThread* lcrt_current_thread(LcrtState* S);
void lcrt_set_current_thread(LcrtState* S, LcrtThread* th);
LcrtValue lcrt_globals(LcrtState* S);

void lcrt_register(LcrtState* S, const char* name, LcrtCFunc f);
void lcrt_host_init(LcrtState* S);
void lcrt_set_scriptdir(LcrtState* S, const char* dir);
const char* lcrt_scriptdir(LcrtState* S);
void lcrt_register_module(LcrtState* S, const char* name, LcrtCFunc f);
LcrtClosure* lcrt_std(LcrtState* S, int id);
void lcrt_stdlib_set(LcrtState* S, int id, LcrtClosure* cl);
void lcrt_refresh_stdlib(LcrtState* S);
void lcrt_hook_set(LcrtState* S, LcrtValue hook, const char* mask, int count);
LcrtValue lcrt_hook_get(LcrtState* S);
const char* lcrt_hook_mask(LcrtState* S);
int lcrt_hook_count(LcrtState* S);
int lcrt_nframes(LcrtState* S);

#ifdef __cplusplus
}
#endif
