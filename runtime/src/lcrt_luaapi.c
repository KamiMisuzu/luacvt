#include "lcrt_internal.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LCRT_LUASTACK 512

struct lua_State {
    LcrtState* S;
    LcrtValue stack[LCRT_LUASTACK];
    int top;
    int ci;
    int owned;
    LcrtClosure* cl;
    lua_CFunction panic;
    lua_Hook hook;
    lua_WarnFunction warnf;
    void* warnud;
};

static lua_State* g_L = NULL;
static lua_Hook g_hook = NULL;

static LcrtValue idx_value(lua_State* L, int idx);

lua_State* lcrt_lua_state(void* S) {
    LcrtState* state = (LcrtState*)S;
    if (g_L && g_L->S == state) return g_L;
    lua_State* L = (lua_State*)malloc(sizeof(lua_State));
    memset(L, 0, sizeof(*L));
    L->S = state;
    g_L = L;
    return L;
}

static void grow_none(lua_State* L) {
    (void)L;
}

static void push_value(lua_State* L, LcrtValue v) {
    if (L->top >= LCRT_LUASTACK) lcrt_error(L->S, "C stack overflow");
    L->stack[L->top++] = v;
}

static int abs_index(lua_State* L, int idx) {
    if (idx > 0 || idx <= LUA_REGISTRYINDEX) return idx;
    return (L->top - L->ci) + idx + 1;
}

static int index_after_push(int idx, int pushed) {
    if (idx > 0 || idx <= LUA_REGISTRYINDEX) return idx;
    return idx - pushed;
}

int lua_absindex(lua_State* L, int idx) { return abs_index(L, idx); }
int lua_gettop(lua_State* L) { return L->top - L->ci; }

void lua_settop(lua_State* L, int idx) {
    if (idx >= 0) {
        while (lua_gettop(L) < idx) push_value(L, lcrt_nil());
        L->top = L->ci + idx;
    } else {
        L->top = L->top + idx + 1;
        if (L->top < L->ci) L->top = L->ci;
    }
}

static LcrtValue* slot_ptr(lua_State* L, int idx) {
    idx = abs_index(L, idx);
    if (idx >= 1 && idx <= lua_gettop(L)) return &L->stack[L->ci + idx - 1];
    return NULL;
}

static LcrtValue idx_value(lua_State* L, int idx) {
    if (idx == LUA_REGISTRYINDEX) return lcrt_registry(L->S);
    if (idx < LUA_REGISTRYINDEX) {
        int uv = LUA_REGISTRYINDEX - idx;
        LcrtClosure* cl = L->cl;
        if (!cl) {
            LcrtValue cur = lcrt_current_func(L->S);
            if (cur.type == LCRT_FUNCTION) cl = cur.as.f;
        }
        if (cl && uv >= 1 && uv <= cl->nup) return cl->up[uv - 1]->v;
        return lcrt_nil();
    }
    LcrtValue* p = slot_ptr(L, idx);
    return p ? *p : lcrt_nil();
}

void lua_pushvalue(lua_State* L, int idx) { push_value(L, idx_value(L, idx)); }

void lua_rotate(lua_State* L, int idx, int n) {
    idx = abs_index(L, idx);
    if (idx < 1 || idx > lua_gettop(L)) return;
    int base = L->ci + idx - 1;
    int m = L->top - base;
    if (m <= 1) return;
    n %= m;
    if (n < 0) n += m;
    LcrtValue tmp[LCRT_LUASTACK];
    for (int i = 0; i < m; ++i) tmp[i] = L->stack[base + (i + n) % m];
    for (int i = 0; i < m; ++i) L->stack[base + i] = tmp[i];
}

void lua_copy(lua_State* L, int fromidx, int toidx) {
    LcrtValue v = idx_value(L, fromidx);
    if (toidx == LUA_REGISTRYINDEX) return;
    LcrtValue* p = slot_ptr(L, toidx);
    if (p) *p = v;
}

int lua_checkstack(lua_State* L, int n) {
    grow_none(L);
    return L->top + n < LCRT_LUASTACK;
}

int lua_type(lua_State* L, int idx) {
    if (idx > 0 && abs_index(L, idx) > lua_gettop(L)) return LUA_TNONE;
    LcrtValue v = idx_value(L, idx);
    switch (v.type) {
        case LCRT_NIL: return LUA_TNIL;
        case LCRT_BOOL: return LUA_TBOOLEAN;
        case LCRT_INTEGER:
        case LCRT_FLOAT: return LUA_TNUMBER;
        case LCRT_STRING: return LUA_TSTRING;
        case LCRT_TABLE: return LUA_TTABLE;
        case LCRT_FUNCTION: return LUA_TFUNCTION;
        case LCRT_THREAD: return LUA_TTHREAD;
        case LCRT_USERDATA: return lcrt_userdata_is_light(v) ? LUA_TLIGHTUSERDATA : LUA_TUSERDATA;
    }
    return LUA_TNONE;
}

const char* lua_typename(lua_State* L, int tp) {
    (void)L;
    switch (tp) {
        case LUA_TNIL: return "nil";
        case LUA_TBOOLEAN: return "boolean";
        case LUA_TLIGHTUSERDATA: return "userdata";
        case LUA_TNUMBER: return "number";
        case LUA_TSTRING: return "string";
        case LUA_TTABLE: return "table";
        case LUA_TFUNCTION: return "function";
        case LUA_TUSERDATA: return "userdata";
        case LUA_TTHREAD: return "thread";
        default: return "no value";
    }
}

int lua_isnumber(lua_State* L, int idx) {
    LcrtValue v = idx_value(L, idx);
    return lcrt_is_number(v) || v.type == LCRT_STRING;
}
int lua_isstring(lua_State* L, int idx) {
    int t = lua_type(L, idx);
    return t == LUA_TSTRING || t == LUA_TNUMBER;
}
int lua_iscfunction(lua_State* L, int idx) { return lua_tocfunction(L, idx) != NULL; }
int lua_isinteger(lua_State* L, int idx) { return idx_value(L, idx).type == LCRT_INTEGER; }
int lua_isuserdata(lua_State* L, int idx) {
    int t = lua_type(L, idx);
    return t == LUA_TUSERDATA || t == LUA_TLIGHTUSERDATA;
}

lua_Number lua_tonumberx(lua_State* L, int idx, int* isnum) {
    LcrtValue v = idx_value(L, idx);
    if (v.type == LCRT_INTEGER) {
        if (isnum) *isnum = 1;
        return (lua_Number)v.as.i;
    }
    if (v.type == LCRT_FLOAT) {
        if (isnum) *isnum = 1;
        return v.as.n;
    }
    if (v.type == LCRT_STRING) {
        char* end = NULL;
        double n = strtod(v.as.s->data, &end);
        if (end && *end == 0) {
            if (isnum) *isnum = 1;
            return n;
        }
    }
    if (isnum) *isnum = 0;
    return 0;
}

lua_Integer lua_tointegerx(lua_State* L, int idx, int* isnum) {
    LcrtValue v = idx_value(L, idx);
    if (v.type == LCRT_INTEGER) {
        if (isnum) *isnum = 1;
        return v.as.i;
    }
    int ok = 0;
    lua_Number n = lua_tonumberx(L, idx, &ok);
    if (ok) {
        if (isnum) *isnum = 1;
        return (lua_Integer)n;
    }
    if (isnum) *isnum = 0;
    return 0;
}

int lua_toboolean(lua_State* L, int idx) { return lcrt_truthy(idx_value(L, idx)); }

const char* lua_tolstring(lua_State* L, int idx, size_t* len) {
    LcrtValue v = idx_value(L, idx);
    if (v.type == LCRT_STRING) {
        if (len) *len = v.as.s->len;
        return v.as.s->data;
    }
    if (lcrt_is_number(v)) {
        const char* s = lcrt_tostring(L->S, v);
        LcrtValue ns = lcrt_string(L->S, s);
        LcrtValue* p = slot_ptr(L, idx);
        if (p) *p = ns;
        if (len) *len = ns.as.s->len;
        return ns.as.s->data;
    }
    if (len) *len = 0;
    return NULL;
}

lua_Unsigned lua_rawlen(lua_State* L, int idx) {
    LcrtValue v = idx_value(L, idx);
    if (v.type == LCRT_STRING) return (lua_Unsigned)v.as.s->len;
    if (v.type == LCRT_TABLE) {
        lua_Unsigned n = 0;
        while (lcrt_rawget(v, lcrt_integer((long long)n + 1)).type != LCRT_NIL) n++;
        return n;
    }
    if (v.type == LCRT_USERDATA && v.as.u) return (lua_Unsigned)v.as.u->size;
    return 0;
}

lua_CFunction lua_tocfunction(lua_State* L, int idx) {
    LcrtValue v = idx_value(L, idx);
    if (v.type != LCRT_FUNCTION || !v.as.f || v.as.f->nup < 1) return NULL;
    LcrtValue u = v.as.f->up[v.as.f->nup - 1]->v;
    if (u.type != LCRT_USERDATA || !u.as.u) return NULL;
    return (lua_CFunction)u.as.u->ptr;
}

void* lua_touserdata(lua_State* L, int idx) {
    LcrtValue v = idx_value(L, idx);
    if (v.type == LCRT_USERDATA && v.as.u) return v.as.u->ptr;
    return NULL;
}

const void* lua_topointer(lua_State* L, int idx) {
    LcrtValue v = idx_value(L, idx);
    switch (v.type) {
        case LCRT_TABLE: return v.as.t;
        case LCRT_FUNCTION: return v.as.f;
        case LCRT_THREAD: return v.as.th;
        case LCRT_USERDATA: return v.as.u ? v.as.u->ptr : NULL;
        case LCRT_STRING: return v.as.s;
        default: return NULL;
    }
}

void lua_arith(lua_State* L, int op) {
    LcrtValue b = (op == LUA_OPUNM || op == LUA_OPBNOT) ? lcrt_nil() : idx_value(L, -1);
    LcrtValue a = (op == LUA_OPUNM || op == LUA_OPBNOT) ? idx_value(L, -1) : idx_value(L, -2);
    if (op == LUA_OPUNM || op == LUA_OPBNOT) lua_pop(L, 1);
    else lua_pop(L, 2);
    LcrtValue r = lcrt_nil();
    switch (op) {
        case LUA_OPADD: r = lcrt_add(L->S, a, b); break;
        case LUA_OPSUB: r = lcrt_sub(L->S, a, b); break;
        case LUA_OPMUL: r = lcrt_mul(L->S, a, b); break;
        case LUA_OPMOD: r = lcrt_mod(L->S, a, b); break;
        case LUA_OPPOW: r = lcrt_pow(L->S, a, b); break;
        case LUA_OPDIV: r = lcrt_div(L->S, a, b); break;
        case LUA_OPIDIV: r = lcrt_idiv(L->S, a, b); break;
        case LUA_OPBAND: r = lcrt_band(L->S, a, b); break;
        case LUA_OPBOR: r = lcrt_bor(L->S, a, b); break;
        case LUA_OPBXOR: r = lcrt_bxor(L->S, a, b); break;
        case LUA_OPSHL: r = lcrt_shl(L->S, a, b); break;
        case LUA_OPSHR: r = lcrt_shr(L->S, a, b); break;
        case LUA_OPUNM: r = lcrt_neg(L->S, a); break;
        case LUA_OPBNOT: r = lcrt_bnot(L->S, a); break;
    }
    push_value(L, r);
}

int lua_rawequal(lua_State* L, int idx1, int idx2) {
    return lcrt_rawequal(idx_value(L, idx1), idx_value(L, idx2));
}

int lua_compare(lua_State* L, int idx1, int idx2, int op) {
    LcrtValue a = idx_value(L, idx1);
    LcrtValue b = idx_value(L, idx2);
    if (op == LUA_OPEQ) return lcrt_equal(L->S, a, b);
    if (op == LUA_OPLT) return lcrt_truthy(lcrt_lt(L->S, a, b));
    return lcrt_truthy(lcrt_le(L->S, a, b));
}

void lua_pushnil(lua_State* L) { push_value(L, lcrt_nil()); }
void lua_pushnumber(lua_State* L, lua_Number n) { push_value(L, lcrt_number(n)); }
void lua_pushinteger(lua_State* L, lua_Integer n) { push_value(L, lcrt_integer(n)); }
void lua_pushboolean(lua_State* L, int b) { push_value(L, lcrt_bool(b)); }

const char* lua_pushlstring(lua_State* L, const char* s, size_t len) {
    LcrtValue v = lcrt_string_n(L->S, s, len);
    push_value(L, v);
    return v.as.s->data;
}

const char* lua_pushstring(lua_State* L, const char* s) {
    if (!s) {
        lua_pushnil(L);
        return NULL;
    }
    return lua_pushlstring(L, s, strlen(s));
}

const char* lua_pushvfstring(lua_State* L, const char* fmt, va_list argp) {
    char buf[1024];
    vsnprintf(buf, sizeof(buf), fmt, argp);
    return lua_pushstring(L, buf);
}

const char* lua_pushfstring(lua_State* L, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    const char* s = lua_pushvfstring(L, fmt, ap);
    va_end(ap);
    return s;
}

void lua_pushlightuserdata(lua_State* L, void* p) {
    push_value(L, lcrt_newlightuserdata(L->S, p));
}

static LcrtRet lua_c_trampoline(LcrtState* S, LcrtValue* args, int nargs) {
    lua_State* L = lcrt_lua_state(S);
    LcrtClosure* prev = L->cl;
    int prev_ci = L->ci;
    int prev_top = L->top;
    LcrtValue cur = lcrt_current_func(S);
    L->cl = cur.type == LCRT_FUNCTION ? cur.as.f : NULL;
    for (int i = 0; i < nargs; ++i) push_value(L, args[i]);
    L->ci = prev_top;
    lua_CFunction fn = NULL;
    if (L->cl && L->cl->nup > 0) {
        LcrtValue u = L->cl->up[L->cl->nup - 1]->v;
        if (u.type == LCRT_USERDATA && u.as.u) fn = (lua_CFunction)u.as.u->ptr;
    }
    if (!fn) lcrt_error(S, "invalid Lua C function");
    int n = fn(L);
    LcrtRet r = lcrt_ret0();
    if (n < 0) n = lua_gettop(L);
    if (n > LCRT_MAXRET) n = LCRT_MAXRET;
    for (int i = 0; i < n; ++i) r.v[r.n++] = L->stack[L->top - n + i];
    L->top = prev_top;
    L->ci = prev_ci;
    L->cl = prev;
    return r;
}

void lua_pushcclosure(lua_State* L, lua_CFunction fn, int n) {
    LcrtUpval** ups = (LcrtUpval**)malloc(sizeof(LcrtUpval*) * (size_t)(n + 1));
    for (int i = 0; i < n; ++i) {
        ups[i] = lcrt_upval_new(L->S, idx_value(L, -n + i));
    }
    lua_pop(L, n);
    ups[n] = lcrt_upval_new(L->S, lcrt_newuserdata(L->S, (void*)fn, 0));
    push_value(L, lcrt_closure(L->S, lua_c_trampoline, n + 1, ups));
    free(ups);
}

int lua_getglobal(lua_State* L, const char* name) {
    LcrtValue v = lcrt_getglobal(L->S, name);
    push_value(L, v);
    return lua_type(L, -1);
}

int lua_gettable(lua_State* L, int idx) {
    LcrtValue t = idx_value(L, idx);
    LcrtValue k = idx_value(L, -1);
    lua_pop(L, 1);
    LcrtValue v = lcrt_gettable(L->S, t, k);
    push_value(L, v);
    return lua_type(L, -1);
}

int lua_getfield(lua_State* L, int idx, const char* k) {
    lua_pushstring(L, k);
    return lua_gettable(L, index_after_push(idx, 1));
}

int lua_geti(lua_State* L, int idx, lua_Integer n) {
    lua_pushinteger(L, n);
    return lua_gettable(L, index_after_push(idx, 1));
}

int lua_rawget(lua_State* L, int idx) {
    LcrtValue t = idx_value(L, idx);
    LcrtValue k = idx_value(L, -1);
    lua_pop(L, 1);
    push_value(L, lcrt_rawget(t, k));
    return lua_type(L, -1);
}

int lua_rawgeti(lua_State* L, int idx, lua_Integer n) {
    if (idx == LUA_REGISTRYINDEX && n == LUA_RIDX_GLOBALS) {
        push_value(L, lcrt_globals(L->S));
        return lua_type(L, -1);
    }
    if (idx == LUA_REGISTRYINDEX && n == LUA_RIDX_MAINTHREAD) {
        LcrtValue th = lcrt_nil();
        LcrtThread* cur = lcrt_current_thread(L->S);
        if (cur) {
            th.type = LCRT_THREAD;
            th.as.th = cur;
        }
        push_value(L, th);
        return lua_type(L, -1);
    }
    push_value(L, lcrt_rawget(idx_value(L, idx), lcrt_integer(n)));
    return lua_type(L, -1);
}

int lua_rawgetp(lua_State* L, int idx, const void* p) {
    lua_pushlightuserdata(L, (void*)p);
    return lua_rawget(L, index_after_push(idx, 1));
}

void lua_createtable(lua_State* L, int narr, int nrec) {
    (void)narr;
    (void)nrec;
    push_value(L, lcrt_newtable(L->S));
}

void* lua_newuserdatauv(lua_State* L, size_t sz, int nuvalue) {
    void* p = malloc(sz ? sz : 1);
    LcrtValue v = lcrt_newuserdata(L->S, p, sz);
    if (nuvalue > 0 && v.as.u) {
        v.as.u->nuv = nuvalue;
        v.as.u->uv = (LcrtValue*)calloc((size_t)nuvalue, sizeof(LcrtValue));
    }
    push_value(L, v);
    return p;
}

int lua_getiuservalue(lua_State* L, int idx, int n) {
    LcrtValue v = idx_value(L, idx);
    if (n < 1 || n > lcrt_userdata_nuv(v)) {
        lua_pushnil(L);
        return LUA_TNONE;
    }
    push_value(L, lcrt_userdata_uv(v, n));
    return lua_type(L, -1);
}

int lua_setiuservalue(lua_State* L, int idx, int n) {
    LcrtValue uv = idx_value(L, -1);
    lua_pop(L, 1);
    return lcrt_userdata_setuv(idx_value(L, idx), n, uv);
}

int lua_getmetatable(lua_State* L, int objindex) {
    LcrtValue mt = lcrt_getmeta(L->S, idx_value(L, objindex));
    if (mt.type == LCRT_NIL) return 0;
    push_value(L, mt);
    return 1;
}

void lua_setglobal(lua_State* L, const char* name) {
    lcrt_setglobal(L->S, name, idx_value(L, -1));
    lua_pop(L, 1);
}

void lua_settable(lua_State* L, int idx) {
    LcrtValue t = idx_value(L, idx);
    LcrtValue v = idx_value(L, -1);
    LcrtValue k = idx_value(L, -2);
    lua_pop(L, 2);
    lcrt_settable(L->S, t, k, v);
}

void lua_setfield(lua_State* L, int idx, const char* k) {
    lua_pushstring(L, k);
    lua_insert(L, -2);
    lua_settable(L, index_after_push(idx, 1));
}

void lua_seti(lua_State* L, int idx, lua_Integer n) {
    lua_pushinteger(L, n);
    lua_insert(L, -2);
    lua_settable(L, index_after_push(idx, 1));
}

void lua_rawset(lua_State* L, int idx) {
    LcrtValue t = idx_value(L, idx);
    LcrtValue v = idx_value(L, -1);
    LcrtValue k = idx_value(L, -2);
    lua_pop(L, 2);
    lcrt_rawset(L->S, t, k, v);
}

void lua_rawseti(lua_State* L, int idx, lua_Integer n) {
    LcrtValue t = idx_value(L, idx);
    LcrtValue v = idx_value(L, -1);
    lua_pop(L, 1);
    lcrt_rawset(L->S, t, lcrt_integer(n), v);
}

void lua_rawsetp(lua_State* L, int idx, const void* p) {
    lua_pushlightuserdata(L, (void*)p);
    lua_insert(L, -2);
    lua_rawset(L, index_after_push(idx, 1));
}

int lua_setmetatable(lua_State* L, int objindex) {
    LcrtValue mt = idx_value(L, -1);
    lua_pop(L, 1);
    return lcrt_setmeta(L->S, idx_value(L, objindex), mt);
}

void lua_callk(lua_State* L, int nargs, int nresults, lua_KContext ctx, lua_KFunction k) {
    (void)ctx;
    (void)k;
    LcrtValue fn = idx_value(L, -nargs - 1);
    LcrtValue args[LCRT_MAXRET];
    if (nargs > LCRT_MAXRET) nargs = LCRT_MAXRET;
    for (int i = 0; i < nargs; ++i) args[i] = idx_value(L, -nargs + i);
    lua_pop(L, nargs + 1);
    LcrtRet r = lcrt_call_ret(L->S, fn, args, nargs);
    int n = nresults == LUA_MULTRET ? r.n : nresults;
    for (int i = 0; i < n; ++i) push_value(L, i < r.n ? r.v[i] : lcrt_nil());
}

int lua_pcallk(lua_State* L, int nargs, int nresults, int errfunc, lua_KContext ctx, lua_KFunction k) {
    (void)ctx;
    (void)k;
    LcrtValue errf = errfunc ? idx_value(L, errfunc) : lcrt_nil();
    LcrtValue fn = idx_value(L, -nargs - 1);
    LcrtValue args[LCRT_MAXRET];
    if (nargs > LCRT_MAXRET) nargs = LCRT_MAXRET;
    for (int i = 0; i < nargs; ++i) args[i] = idx_value(L, -nargs + i);
    lua_pop(L, nargs + 1);
    LcrtRet r = lcrt_pcall(L->S, fn, args, nargs);
    if (r.n > 0 && r.v[0].type == LCRT_BOOL && !r.v[0].as.b) {
        LcrtValue err = r.n > 1 ? r.v[1] : lcrt_string(L->S, "error");
        if (errf.type == LCRT_FUNCTION) {
            LcrtRet hr = lcrt_pcall(L->S, errf, &err, 1);
            if (hr.n > 1) err = hr.v[1];
        }
        push_value(L, err);
        return LUA_ERRRUN;
    }
    int n = nresults == LUA_MULTRET ? (r.n > 0 ? r.n - 1 : 0) : nresults;
    for (int i = 0; i < n; ++i) push_value(L, i + 1 < r.n ? r.v[i + 1] : lcrt_nil());
    return LUA_OK;
}

int lua_error(lua_State* L) {
    lcrt_error_value(L->S, idx_value(L, -1));
    return 0;
}

int lua_next(lua_State* L, int idx) {
    LcrtRet r = lcrt_next(L->S, idx_value(L, idx), idx_value(L, -1));
    lua_pop(L, 1);
    if (r.n < 1 || r.v[0].type == LCRT_NIL) return 0;
    push_value(L, r.v[0]);
    push_value(L, r.n > 1 ? r.v[1] : lcrt_nil());
    return 1;
}

void lua_concat(lua_State* L, int n) {
    if (n <= 0) {
        lua_pushstring(L, "");
        return;
    }
    LcrtValue acc = idx_value(L, -n);
    for (int i = 1; i < n; ++i) acc = lcrt_concat(L->S, acc, idx_value(L, -n + i));
    lua_pop(L, n);
    push_value(L, acc);
}

void lua_len(lua_State* L, int idx) { push_value(L, lcrt_len(L->S, idx_value(L, idx))); }

int lua_gc(lua_State* L, int what, ...) {
    va_list ap;
    va_start(ap, what);
    int extra = 0;
    if (what == LUA_GCSTEP || what == LUA_GCSETPAUSE || what == LUA_GCSETSTEPMUL ||
        what == LUA_GCGEN || what == LUA_GCINC) {
        extra = va_arg(ap, int);
        if (what == LUA_GCGEN || what == LUA_GCINC) extra = va_arg(ap, int);
    }
    va_end(ap);
    (void)extra;
    if (what == LUA_GCCOLLECT || what == LUA_GCSTEP) lcrt_gc(L->S);
    if (what == LUA_GCCOUNT) return (int)(lcrt_gc_bytes(L->S) / 1024);
    if (what == LUA_GCCOUNTB) return (int)(lcrt_gc_bytes(L->S) % 1024);
    if (what == LUA_GCISRUNNING) return 1;
    return 0;
}

void luaL_checkversion_(lua_State* L, lua_Number ver, size_t sz) {
    (void)L;
    (void)ver;
    (void)sz;
}

int luaL_getmetafield(lua_State* L, int obj, const char* e) {
    if (!lua_getmetatable(L, obj)) return LUA_TNIL;
    int t = lua_getfield(L, -1, e);
    if (t == LUA_TNIL) lua_pop(L, 2);
    else lua_remove(L, -2);
    return t;
}

int luaL_callmeta(lua_State* L, int obj, const char* e) {
    if (luaL_getmetafield(L, obj, e) == LUA_TNIL) return 0;
    lua_pushvalue(L, obj);
    lua_call(L, 1, 1);
    return 1;
}

int luaL_argerror(lua_State* L, int arg, const char* extramsg) {
    return luaL_error(L, "bad argument #%d (%s)", arg, extramsg);
}

int luaL_typeerror(lua_State* L, int arg, const char* tname) {
    return luaL_error(L, "%s expected, got %s", tname, luaL_typename(L, arg));
}

const char* luaL_checklstring(lua_State* L, int arg, size_t* l) {
    const char* s = lua_tolstring(L, arg, l);
    if (!s) luaL_typeerror(L, arg, "string");
    return s;
}

const char* luaL_optlstring(lua_State* L, int arg, const char* def, size_t* l) {
    if (lua_isnoneornil(L, arg)) {
        if (l) *l = def ? strlen(def) : 0;
        return def;
    }
    return luaL_checklstring(L, arg, l);
}

lua_Number luaL_checknumber(lua_State* L, int arg) {
    int ok = 0;
    lua_Number n = lua_tonumberx(L, arg, &ok);
    if (!ok) luaL_typeerror(L, arg, "number");
    return n;
}

lua_Number luaL_optnumber(lua_State* L, int arg, lua_Number def) {
    return lua_isnoneornil(L, arg) ? def : luaL_checknumber(L, arg);
}

lua_Integer luaL_checkinteger(lua_State* L, int arg) {
    int ok = 0;
    lua_Integer n = lua_tointegerx(L, arg, &ok);
    if (!ok) luaL_typeerror(L, arg, "integer");
    return n;
}

lua_Integer luaL_optinteger(lua_State* L, int arg, lua_Integer def) {
    return lua_isnoneornil(L, arg) ? def : luaL_checkinteger(L, arg);
}

void luaL_checkstack(lua_State* L, int sz, const char* msg) {
    if (!lua_checkstack(L, sz)) luaL_error(L, "stack overflow (%s)", msg);
}

void luaL_checktype(lua_State* L, int arg, int t) {
    if (lua_type(L, arg) != t) luaL_typeerror(L, arg, lua_typename(L, t));
}

void luaL_checkany(lua_State* L, int arg) {
    if (lua_type(L, arg) == LUA_TNONE) luaL_argerror(L, arg, "value expected");
}

int luaL_newmetatable(lua_State* L, const char* tname) {
    if (lua_getfield(L, LUA_REGISTRYINDEX, tname) != LUA_TNIL) return 0;
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, tname);
    return 1;
}

void luaL_setmetatable(lua_State* L, const char* tname) {
    lua_getfield(L, LUA_REGISTRYINDEX, tname);
    lua_setmetatable(L, -2);
}

void* luaL_testudata(lua_State* L, int ud, const char* tname) {
    void* p = lua_touserdata(L, ud);
    if (!p || !lua_getmetatable(L, ud)) return NULL;
    lua_getfield(L, LUA_REGISTRYINDEX, tname);
    int eq = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return eq ? p : NULL;
}

void* luaL_checkudata(lua_State* L, int ud, const char* tname) {
    void* p = luaL_testudata(L, ud, tname);
    if (!p) luaL_typeerror(L, ud, tname);
    return p;
}

int luaL_error(lua_State* L, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    lua_pushvfstring(L, fmt, ap);
    va_end(ap);
    return lua_error(L);
}

int luaL_ref(lua_State* L, int t) {
    int ref;
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return -1;
    }
    t = abs_index(L, t);
    lua_rawgeti(L, t, 0);
    ref = (int)lua_tointeger(L, -1);
    lua_pop(L, 1);
    if (ref != 0) {
        lua_rawgeti(L, t, ref);
        lua_rawseti(L, t, 0);
    } else {
        ref = (int)lua_rawlen(L, t) + 1;
    }
    lua_rawseti(L, t, ref);
    return ref;
}

void luaL_unref(lua_State* L, int t, int ref) {
    if (ref < 0) return;
    t = abs_index(L, t);
    lua_rawgeti(L, t, 0);
    lua_rawseti(L, t, ref);
    lua_pushinteger(L, ref);
    lua_rawseti(L, t, 0);
}

void luaL_setfuncs(lua_State* L, const luaL_Reg* l, int nup) {
    luaL_checkstack(L, nup, "too many upvalues");
    for (; l->name; ++l) {
        for (int i = 0; i < nup; ++i) lua_pushvalue(L, -nup);
        lua_pushcclosure(L, l->func, nup);
        lua_setfield(L, -(nup + 2), l->name);
    }
    lua_pop(L, nup);
}

int luaL_getsubtable(lua_State* L, int idx, const char* fname) {
    if (lua_getfield(L, idx, fname) == LUA_TTABLE) return 1;
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_setfield(L, index_after_push(idx, 1), fname);
    return 0;
}

void luaL_requiref(lua_State* L, const char* modname, lua_CFunction openf, int glb) {
    luaL_getsubtable(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    lua_getfield(L, -1, modname);
    if (!lua_toboolean(L, -1)) {
        lua_pop(L, 1);
        lua_pushcfunction(L, openf);
        lua_pushstring(L, modname);
        lua_call(L, 1, 1);
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, modname);
    }
    lua_remove(L, -2);
    if (glb) {
        lua_pushvalue(L, -1);
        lua_setglobal(L, modname);
    }
}

const char* luaL_gsub(lua_State* L, const char* s, const char* p, const char* r) {
    const char* wild;
    lua_pushstring(L, s);
    while ((wild = strstr(lua_tostring(L, -1), p))) {
        /* simple one-pass replace via rebuilt string */
        break;
    }
    if (!wild) return lua_tostring(L, -1);
    size_t plen = strlen(p);
    size_t rlen = strlen(r);
    const char* src = lua_tostring(L, -1);
    size_t cap = strlen(src) + 1;
    char* out = (char*)malloc(cap + rlen + 1);
    size_t n = 0;
    while ((wild = strstr(src, p))) {
        size_t k = (size_t)(wild - src);
        memcpy(out + n, src, k);
        n += k;
        memcpy(out + n, r, rlen);
        n += rlen;
        src = wild + plen;
        cap += rlen;
        out = (char*)realloc(out, cap + strlen(src) + 1);
    }
    strcpy(out + n, src);
    lua_pop(L, 1);
    const char* ret = lua_pushstring(L, out);
    free(out);
    return ret;
}

const char* luaL_tolstring(lua_State* L, int idx, size_t* len) {
    if (luaL_callmeta(L, idx, "__tostring")) {
        return lua_tolstring(L, -1, len);
    }
    LcrtValue v = idx_value(L, idx);
    const char* s = lcrt_tostring(L->S, v);
    lua_pushstring(L, s);
    return lua_tolstring(L, -1, len);
}

static void* default_alloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    (void)ud;
    (void)osize;
    if (nsize == 0) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, nsize);
}

lua_State* lua_newstate(lua_Alloc f, void* ud) {
    (void)f;
    (void)ud;
    LcrtState* S = lcrt_newstate();
    lua_State* L = lcrt_lua_state(S);
    L->owned = 1;
    return L;
}

void lua_close(lua_State* L) {
    if (!L) return;
    if (L->owned) lcrt_close(L->S);
    if (g_L == L) g_L = NULL;
    free(L);
}

lua_State* lua_newthread(lua_State* L) { return L; }
int lua_closethread(lua_State* L, lua_State* from) {
    (void)L;
    (void)from;
    return LUA_OK;
}
int lua_resetthread(lua_State* L) {
    (void)L;
    return LUA_OK;
}

lua_CFunction lua_atpanic(lua_State* L, lua_CFunction panicf) {
    lua_CFunction prev = L->panic;
    L->panic = panicf;
    return prev;
}

lua_Number lua_version(lua_State* L) {
    (void)L;
    return (lua_Number)LUA_VERSION_NUM;
}

void lua_xmove(lua_State* from, lua_State* to, int n) {
    if (n <= 0) return;
    LcrtValue tmp[LCRT_MAXRET];
    if (n > LCRT_MAXRET) n = LCRT_MAXRET;
    for (int i = 0; i < n; ++i) tmp[i] = idx_value(from, -n + i);
    lua_pop(from, n);
    for (int i = 0; i < n; ++i) push_value(to, tmp[i]);
}

lua_State* lua_tothread(lua_State* L, int idx) {
    return lua_type(L, idx) == LUA_TTHREAD ? L : NULL;
}

int lua_pushthread(lua_State* L) {
    LcrtThread* cur = lcrt_current_thread(L->S);
    LcrtValue th = lcrt_nil();
    if (cur) {
        th.type = LCRT_THREAD;
        th.as.th = cur;
    }
    push_value(L, th);
    return 1;
}

static LcrtRet load_chunk_cfunc(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    const char* src = "";
    const char* name = "=(load)";
    LcrtValue s = lcrt_upget(S, 0);
    LcrtValue n = lcrt_upget(S, 1);
    if (s.type == LCRT_STRING) src = s.as.s->data;
    if (n.type == LCRT_STRING) name = n.as.s->data;
    return lcrt_ret1(lcrt_eval_load(S, src, name));
}

static int load_source(lua_State* L, const char* src, size_t len, const char* name) {
    LcrtUpval* u0 = lcrt_upval_new(L->S, lcrt_string_n(L->S, src, len));
    LcrtUpval* u1 = lcrt_upval_new(L->S, lcrt_string(L->S, name ? name : "=(load)"));
    LcrtUpval* ups[2] = {u0, u1};
    LcrtValue loader = lcrt_closure(L->S, load_chunk_cfunc, 2, ups);
    LcrtRet r = lcrt_pcall(L->S, loader, NULL, 0);
    if (r.n > 0 && r.v[0].type == LCRT_BOOL && !r.v[0].as.b) {
        push_value(L, r.n > 1 ? r.v[1] : lcrt_string(L->S, "syntax error"));
        return LUA_ERRSYNTAX;
    }
    push_value(L, r.n > 1 ? r.v[1] : lcrt_nil());
    return LUA_OK;
}

int lua_load(lua_State* L, lua_Reader reader, void* dt, const char* chunkname, const char* mode) {
    (void)mode;
    size_t cap = 256, n = 0;
    char* buf = (char*)malloc(cap);
    for (;;) {
        size_t sz = 0;
        const char* chunk = reader(L, dt, &sz);
        if (!chunk || sz == 0) break;
        if (n + sz + 1 > cap) {
            cap = (n + sz + 1) * 2;
            buf = (char*)realloc(buf, cap);
        }
        memcpy(buf + n, chunk, sz);
        n += sz;
    }
    buf[n] = 0;
    int rc = load_source(L, buf, n, chunkname);
    free(buf);
    return rc;
}

int lua_dump(lua_State* L, lua_Writer writer, void* data, int strip) {
    (void)L;
    (void)writer;
    (void)data;
    (void)strip;
    return 1;
}

int lua_yieldk(lua_State* L, int nresults, lua_KContext ctx, lua_KFunction k) {
    (void)L;
    (void)nresults;
    (void)ctx;
    (void)k;
    return LUA_YIELD;
}
int lua_resume(lua_State* L, lua_State* from, int narg, int* nres) {
    (void)from;
    (void)narg;
    if (nres) *nres = 0;
    (void)L;
    return LUA_OK;
}
int lua_status(lua_State* L) {
    (void)L;
    return LUA_OK;
}
int lua_isyieldable(lua_State* L) {
    (void)L;
    return 0;
}

void lua_setwarnf(lua_State* L, lua_WarnFunction f, void* ud) {
    L->warnf = f;
    L->warnud = ud;
}
void lua_warning(lua_State* L, const char* msg, int tocont) {
    if (L->warnf) L->warnf(L->warnud, msg, tocont);
}

size_t lua_stringtonumber(lua_State* L, const char* s) {
    char* end = NULL;
    double n = strtod(s, &end);
    if (!end || end == s) return 0;
    while (*end == ' ' || *end == '\t') end++;
    if (*end) return 0;
    lua_pushnumber(L, n);
    return (size_t)(end - s) + 1;
}

lua_Alloc lua_getallocf(lua_State* L, void** ud) {
    (void)L;
    if (ud) *ud = NULL;
    return default_alloc;
}
void lua_setallocf(lua_State* L, lua_Alloc f, void* ud) {
    (void)L;
    (void)f;
    (void)ud;
}

void lua_toclose(lua_State* L, int idx) { lcrt_tbc_add(L->S, idx_value(L, idx)); }
void lua_closeslot(lua_State* L, int idx) {
    (void)idx;
    lcrt_tbc_leave(L->S);
}

int lua_getstack(lua_State* L, int level, lua_Debug* ar) {
    if (!ar || level < 0 || level > lcrt_nframes(L->S)) return 0;
    memset(ar, 0, sizeof(*ar));
    ar->i_ci = (struct CallInfo*)(intptr_t)level;
    return 1;
}

int lua_getinfo(lua_State* L, const char* what, lua_Debug* ar) {
    if (!ar) return 0;
    if (!what) what = "";
    if (strchr(what, 'S')) {
        ar->source = lcrt_getsource(L->S);
        ar->srclen = strlen(ar->source);
        ar->what = "Lua";
        ar->linedefined = 0;
        ar->lastlinedefined = 0;
        strncpy(ar->short_src, ar->source, LUA_IDSIZE - 1);
        ar->short_src[LUA_IDSIZE - 1] = 0;
    }
    if (strchr(what, 'l')) ar->currentline = lcrt_getline(L->S);
    if (strchr(what, 'u')) {
        ar->nups = 0;
        ar->nparams = 0;
        ar->isvararg = 1;
    }
    if (strchr(what, 'n')) {
        ar->name = NULL;
        ar->namewhat = "";
    }
    if (strchr(what, 't')) ar->istailcall = 0;
    return 1;
}

const char* lua_getlocal(lua_State* L, const lua_Debug* ar, int n) {
    (void)L;
    (void)ar;
    (void)n;
    return NULL;
}
const char* lua_setlocal(lua_State* L, const lua_Debug* ar, int n) {
    (void)L;
    (void)ar;
    (void)n;
    return NULL;
}

static int cfunc_nups(lua_State* L, int funcindex) {
    LcrtValue v = idx_value(L, funcindex);
    if (v.type != LCRT_FUNCTION || !v.as.f) return 0;
    if (lua_tocfunction(L, funcindex)) return v.as.f->nup > 0 ? v.as.f->nup - 1 : 0;
    return v.as.f->nup;
}

const char* lua_getupvalue(lua_State* L, int funcindex, int n) {
    LcrtValue v = idx_value(L, funcindex);
    if (v.type != LCRT_FUNCTION || !v.as.f || n < 1 || n > cfunc_nups(L, funcindex)) return NULL;
    push_value(L, v.as.f->up[n - 1]->v);
    return "";
}

const char* lua_setupvalue(lua_State* L, int funcindex, int n) {
    LcrtValue v = idx_value(L, funcindex);
    if (v.type != LCRT_FUNCTION || !v.as.f || n < 1 || n > cfunc_nups(L, funcindex)) return NULL;
    v.as.f->up[n - 1]->v = idx_value(L, -1);
    lua_pop(L, 1);
    return "";
}

void* lua_upvalueid(lua_State* L, int fidx, int n) {
    LcrtValue v = idx_value(L, fidx);
    if (v.type != LCRT_FUNCTION || !v.as.f || n < 1 || n > v.as.f->nup) return NULL;
    return v.as.f->up[n - 1];
}

void lua_upvaluejoin(lua_State* L, int fidx1, int n1, int fidx2, int n2) {
    LcrtValue a = idx_value(L, fidx1);
    LcrtValue b = idx_value(L, fidx2);
    if (a.type != LCRT_FUNCTION || b.type != LCRT_FUNCTION) return;
    if (n1 < 1 || n2 < 1 || n1 > a.as.f->nup || n2 > b.as.f->nup) return;
    a.as.f->up[n1 - 1] = b.as.f->up[n2 - 1];
}

static LcrtRet hook_trampoline(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    if (!g_hook) return lcrt_ret0();
    lua_State* L = lcrt_lua_state(S);
    lua_Debug ar;
    memset(&ar, 0, sizeof(ar));
    ar.event = LUA_HOOKLINE;
    ar.currentline = lcrt_getline(S);
    g_hook(L, &ar);
    return lcrt_ret0();
}

void lua_sethook(lua_State* L, lua_Hook func, int mask, int count) {
    L->hook = func;
    g_hook = func;
    char m[8];
    int n = 0;
    if (mask & LUA_MASKCALL) m[n++] = 'c';
    if (mask & LUA_MASKRET) m[n++] = 'r';
    if (mask & LUA_MASKLINE) m[n++] = 'l';
    m[n] = 0;
    if (!func) {
        lcrt_hook_set(L->S, lcrt_nil(), "", 0);
        return;
    }
    lcrt_hook_set(L->S, lcrt_closure(L->S, hook_trampoline, 0, NULL), m, count);
}

lua_Hook lua_gethook(lua_State* L) { return L->hook; }
int lua_gethookmask(lua_State* L) {
    const char* m = lcrt_hook_mask(L->S);
    int mask = 0;
    if (strchr(m, 'c')) mask |= LUA_MASKCALL;
    if (strchr(m, 'r')) mask |= LUA_MASKRET;
    if (strchr(m, 'l')) mask |= LUA_MASKLINE;
    if (lcrt_hook_count(L->S) > 0) mask |= LUA_MASKCOUNT;
    return mask;
}
int lua_gethookcount(lua_State* L) { return lcrt_hook_count(L->S); }
int lua_setcstacklimit(lua_State* L, unsigned int limit) {
    (void)L;
    return (int)limit;
}

void luaL_where(lua_State* L, int lvl) {
    (void)lvl;
    lua_pushfstring(L, "%s:%d: ", lcrt_getsource(L->S), lcrt_getline(L->S));
}

int luaL_checkoption(lua_State* L, int arg, const char* def, const char* const lst[]) {
    const char* name = def ? luaL_optstring(L, arg, def) : luaL_checkstring(L, arg);
    for (int i = 0; lst[i]; ++i) {
        if (strcmp(lst[i], name) == 0) return i;
    }
    return luaL_argerror(L, arg, lua_pushfstring(L, "invalid option '%s'", name));
}

int luaL_fileresult(lua_State* L, int stat, const char* fname) {
    if (stat) {
        lua_pushboolean(L, 1);
        return 1;
    }
    luaL_pushfail(L);
    lua_pushfstring(L, "%s: %s", fname ? fname : "", strerror(errno));
    lua_pushinteger(L, errno);
    return 3;
}

int luaL_execresult(lua_State* L, int stat) {
    if (stat == 0) {
        lua_pushboolean(L, 1);
        return 1;
    }
    luaL_pushfail(L);
    lua_pushstring(L, "exit");
    lua_pushinteger(L, stat);
    return 3;
}

int luaL_loadbufferx(lua_State* L, const char* buff, size_t sz, const char* name, const char* mode) {
    (void)mode;
    return load_source(L, buff, sz, name);
}

int luaL_loadstring(lua_State* L, const char* s) {
    return luaL_loadbufferx(L, s, strlen(s), s, NULL);
}

int luaL_loadfilex(lua_State* L, const char* filename, const char* mode) {
    (void)mode;
    FILE* f = filename ? fopen(filename, "rb") : stdin;
    if (!f) {
        lua_pushfstring(L, "cannot open %s", filename ? filename : "stdin");
        return LUA_ERRFILE;
    }
    size_t cap = 256, n = 0;
    char* buf = (char*)malloc(cap);
    for (;;) {
        if (n + 128 > cap) {
            cap *= 2;
            buf = (char*)realloc(buf, cap);
        }
        size_t r = fread(buf + n, 1, 128, f);
        n += r;
        if (r < 128) break;
    }
    if (filename) fclose(f);
    int rc = load_source(L, buf, n, filename ? filename : "=stdin");
    free(buf);
    return rc;
}

lua_State* luaL_newstate(void) {
    lua_State* L = lua_newstate(NULL, NULL);
    if (L) lcrt_openlibs(L->S);
    return L;
}

lua_Integer luaL_len(lua_State* L, int idx) {
    lua_len(L, idx);
    lua_Integer n = lua_tointeger(L, -1);
    lua_pop(L, 1);
    return n;
}

void luaL_traceback(lua_State* L, lua_State* L1, const char* msg, int level) {
    (void)L1;
    (void)level;
    lua_getglobal(L, "debug");
    lua_getfield(L, -1, "traceback");
    lua_remove(L, -2);
    if (msg) lua_pushstring(L, msg);
    lua_call(L, msg ? 1 : 0, 1);
}

void luaL_buffinit(lua_State* L, luaL_Buffer* B) {
    B->L = L;
    B->b = B->init.b;
    B->size = LUAL_BUFFERSIZE;
    B->n = 0;
}

char* luaL_prepbuffsize(luaL_Buffer* B, size_t sz) {
    if (B->n + sz <= B->size) return B->b + B->n;
    size_t nsize = B->size * 2;
    if (nsize < B->n + sz) nsize = B->n + sz;
    char* nb = (char*)malloc(nsize);
    memcpy(nb, B->b, B->n);
    if (B->b != B->init.b) free(B->b);
    B->b = nb;
    B->size = nsize;
    return B->b + B->n;
}

void luaL_addlstring(luaL_Buffer* B, const char* s, size_t l) {
    char* p = luaL_prepbuffsize(B, l);
    memcpy(p, s, l);
    B->n += l;
}

void luaL_addstring(luaL_Buffer* B, const char* s) { luaL_addlstring(B, s, strlen(s)); }

void luaL_addvalue(luaL_Buffer* B) {
    size_t l = 0;
    const char* s = lua_tolstring(B->L, -1, &l);
    if (s) luaL_addlstring(B, s, l);
    lua_pop(B->L, 1);
}

void luaL_pushresult(luaL_Buffer* B) { luaL_pushresultsize(B, B->n); }

void luaL_pushresultsize(luaL_Buffer* B, size_t sz) {
    lua_pushlstring(B->L, B->b, sz);
    if (B->b != B->init.b) free(B->b);
    B->b = B->init.b;
    B->size = LUAL_BUFFERSIZE;
    B->n = 0;
}

char* luaL_buffinitsize(lua_State* L, luaL_Buffer* B, size_t sz) {
    luaL_buffinit(L, B);
    return luaL_prepbuffsize(B, sz);
}

void luaL_addgsub(luaL_Buffer* b, const char* s, const char* p, const char* r) {
    const char* wild;
    size_t plen = strlen(p);
    while ((wild = strstr(s, p))) {
        luaL_addlstring(b, s, (size_t)(wild - s));
        luaL_addstring(b, r);
        s = wild + plen;
    }
    luaL_addstring(b, s);
}

void lcrt_install_official_libs(LcrtState* S) {
    lua_State* L = lcrt_lua_state(S);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_OSLIBNAME, luaopen_os, 1);
    lua_pop(L, 1);
}

void luaL_openlibs(lua_State* L) { lcrt_openlibs(L->S); }

LcrtRet lcrt_call_luaopen(LcrtState* S, void* openf, LcrtValue* args, int nargs) {
    lua_State* L = lcrt_lua_state(S);
    LcrtClosure* prev = L->cl;
    int prev_ci = L->ci;
    int prev_top = L->top;
    LcrtValue cur = lcrt_current_func(S);
    L->cl = cur.type == LCRT_FUNCTION ? cur.as.f : NULL;
    for (int i = 0; i < nargs; ++i) push_value(L, args[i]);
    L->ci = prev_top;
    int n = ((lua_CFunction)openf)(L);
    LcrtRet r = lcrt_ret0();
    if (n < 0) n = lua_gettop(L);
    if (n > LCRT_MAXRET) n = LCRT_MAXRET;
    for (int i = 0; i < n; ++i) r.v[r.n++] = L->stack[L->top - n + i];
    L->top = prev_top;
    L->ci = prev_ci;
    L->cl = prev;
    return r;
}
