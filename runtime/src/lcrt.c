#include "lcrt_internal.h"

#include <limits.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#define LCRT_MAXCALL 256
#define LCRT_MAXERR 8

typedef struct LcrtErr {
    jmp_buf jb;
    LcrtValue err;
    int active;
} LcrtErr;

struct LcrtState {
    LcrtTable* globals;
    LcrtString* strings;
    LcrtTable* tables;
    LcrtClosure* closures;
    LcrtUpval* upvals;
    LcrtThread* threads;
    LcrtUserdata* userdata;
    LcrtTable* meta_string;
    LcrtTable* meta_number;
    LcrtTable* meta_bool;
    LcrtTable* meta_nil;
    LcrtTable* meta_func;
    char* tostring_buf;
    LcrtClosure* frames[LCRT_MAXCALL];
    int nframes;
    LcrtErr errs[LCRT_MAXERR];
    int nerrs;
    LcrtThread* current_thread;
    void* stack_base;
    const char* source;
    int line;
    LcrtValue tbc[64];
    int ntbc;
    int tbc_frames[32];
    int ntbc_frames;
    LcrtTable* registry;
    LcrtString** intern;
    int nintern;
    int sintern;
    LcrtValue** roots;
    int nroots;
    int sroots;
    size_t gc_bytes;
    size_t gc_thresh;
    int gc_busy;
    LcrtClosure* stdlib[192];
    LcrtValue hook;
    char hook_mask[8];
    int hook_count;
    int hook_left;
    int hook_busy;
};

static void maybe_gc(LcrtState* S);
static void note_alloc(LcrtState* S, size_t n);

static void* xmalloc(size_t n) {
    void* p = malloc(n ? n : 1);
    if (!p) {
        fprintf(stderr, "lcrt: out of memory\n");
        exit(1);
    }
    return p;
}

static void* xrealloc(void* p, size_t n) {
    void* q = realloc(p, n ? n : 1);
    if (!q) {
        fprintf(stderr, "lcrt: out of memory\n");
        exit(1);
    }
    return q;
}

void lcrt_setsource(LcrtState* S, const char* source) { if (S) S->source = source; }
void lcrt_setline(LcrtState* S, int line) {
    if (!S) return;
    S->line = line;
    if (S->hook_busy || S->hook.type != LCRT_FUNCTION) return;
    int fire = 0;
    if (strchr(S->hook_mask, 'l')) fire = 1;
    if (S->hook_count > 0) {
        S->hook_left--;
        if (S->hook_left <= 0) {
            S->hook_left = S->hook_count;
            if (strchr(S->hook_mask, 'c')) fire = 1;
        }
    }
    if (!fire) return;
    S->hook_busy = 1;
    LcrtValue args[2] = {lcrt_string(S, strchr(S->hook_mask, 'l') ? "line" : "count"), lcrt_integer(line)};
    lcrt_call(S, S->hook, args, strchr(S->hook_mask, 'l') ? 2 : 1);
    S->hook_busy = 0;
}
const char* lcrt_getsource(LcrtState* S) { return S && S->source ? S->source : "?"; }
int lcrt_getline(LcrtState* S) { return S ? S->line : 0; }

static LcrtValue located_error(LcrtState* S, LcrtValue v) {
    if (!S || !S->source) return v;
    char buf[512];
    snprintf(buf, sizeof(buf), "%s:%d: %s", S->source, S->line, lcrt_tostring(S, v));
    return lcrt_string(S, buf);
}

void lcrt_tbc_enter(LcrtState* S) {
    if (S->ntbc_frames < 32) S->tbc_frames[S->ntbc_frames++] = S->ntbc;
}

void lcrt_tbc_add(LcrtState* S, LcrtValue v) {
    if (S->ntbc < 64) S->tbc[S->ntbc++] = v;
}

static void close_one(LcrtState* S, LcrtValue v, LcrtValue err) {
    if (v.type == LCRT_NIL || (v.type == LCRT_BOOL && !v.as.b)) return;
    LcrtValue mm = lcrt_nil();
    LcrtValue mt = lcrt_getmeta(S, v);
    if (mt.type == LCRT_TABLE) mm = lcrt_gettable(S, mt, lcrt_string(S, "__close"));
    if (mm.type == LCRT_FUNCTION) {
        LcrtValue args[2] = {v, err};
        lcrt_call(S, mm, args, err.type == LCRT_NIL ? 1 : 2);
    }
}

void lcrt_tbc_leave(LcrtState* S) {
    if (S->ntbc_frames <= 0) return;
    int start = S->tbc_frames[--S->ntbc_frames];
    for (int i = S->ntbc - 1; i >= start; --i) close_one(S, S->tbc[i], lcrt_nil());
    S->ntbc = start;
}

void lcrt_tbc_closeall(LcrtState* S) {
    for (int i = S->ntbc - 1; i >= 0; --i) close_one(S, S->tbc[i], lcrt_nil());
    S->ntbc = 0;
    S->ntbc_frames = 0;
}

void lcrt_tbc_unwind(LcrtState* S, int n) {
    while (n-- > 0 && S->ntbc_frames > 0) lcrt_tbc_leave(S);
}

int lcrt_tbc_depth(LcrtState* S) { return S->ntbc_frames; }

LcrtValue lcrt_registry(LcrtState* S) {
    LcrtValue v = lcrt_nil();
    v.type = LCRT_TABLE;
    v.as.t = S->registry;
    return v;
}

void lcrt_error_value(LcrtState* S, LcrtValue v) {
    LcrtValue err = located_error(S, v);
    if (S) {
        for (int i = S->ntbc - 1; i >= 0; --i) close_one(S, S->tbc[i], err);
        S->ntbc = 0;
        S->ntbc_frames = 0;
    }
    if (S && S->nerrs > 0 && S->errs[S->nerrs - 1].active) {
        S->errs[S->nerrs - 1].err = err;
        longjmp(S->errs[S->nerrs - 1].jb, 1);
    }
    fprintf(stderr, "lcrt: %s\n", lcrt_tostring(S, err));
    exit(1);
}

void lcrt_error(LcrtState* S, const char* msg) {
    lcrt_error_value(S, S ? lcrt_string(S, msg) : lcrt_nil());
}

LcrtRet lcrt_ret0(void) {
    LcrtRet r;
    r.n = 0;
    return r;
}

LcrtRet lcrt_ret1(LcrtValue v) {
    LcrtRet r;
    r.n = 1;
    r.v[0] = v;
    return r;
}

LcrtRet lcrt_retn(const LcrtValue* vals, int n) {
    LcrtRet r;
    if (n > LCRT_MAXRET) n = LCRT_MAXRET;
    r.n = n < 0 ? 0 : n;
    for (int i = 0; i < r.n; ++i) r.v[i] = vals[i];
    return r;
}

LcrtValue lcrt_first(LcrtRet r) { return r.n > 0 ? r.v[0] : lcrt_nil(); }

LcrtValue lcrt_nil(void) {
    LcrtValue v;
    memset(&v, 0, sizeof(v));
    v.type = LCRT_NIL;
    return v;
}

LcrtValue lcrt_bool(int v) {
    LcrtValue r = lcrt_nil();
    r.type = LCRT_BOOL;
    r.as.b = v ? 1 : 0;
    return r;
}

LcrtValue lcrt_integer(long long v) {
    LcrtValue r = lcrt_nil();
    r.type = LCRT_INTEGER;
    r.as.i = v;
    return r;
}

LcrtValue lcrt_float(double v) {
    LcrtValue r = lcrt_nil();
    r.type = LCRT_FLOAT;
    r.as.n = v;
    return r;
}

LcrtValue lcrt_number(double v) { return lcrt_float(v); }

static unsigned hash_bytes(const char* s, size_t n) {
    unsigned h = 2166136261u;
    for (size_t i = 0; i < n; ++i) {
        h ^= (unsigned char)s[i];
        h *= 16777619u;
    }
    return h ? h : 1u;
}

static void intern_grow(LcrtState* S) {
    int ncap = S->sintern ? S->sintern * 2 : 64;
    LcrtString** neu = (LcrtString**)xmalloc(sizeof(LcrtString*) * (size_t)ncap);
    memset(neu, 0, sizeof(LcrtString*) * (size_t)ncap);
    for (int i = 0; i < S->sintern; ++i) {
        LcrtString* str = S->intern[i];
        if (!str) continue;
        unsigned h = hash_bytes(str->data, str->len) % (unsigned)ncap;
        while (neu[h]) h = (h + 1u) % (unsigned)ncap;
        neu[h] = str;
    }
    free(S->intern);
    S->intern = neu;
    S->sintern = ncap;
}

static LcrtString* intern_find(LcrtState* S, const char* s, size_t n) {
    if (!S->intern || S->sintern <= 0) return NULL;
    unsigned h = hash_bytes(s, n) % (unsigned)S->sintern;
    for (int i = 0; i < S->sintern; ++i) {
        LcrtString* str = S->intern[h];
        if (!str) return NULL;
        if (str->len == n && memcmp(str->data, s, n) == 0) return str;
        h = (h + 1u) % (unsigned)S->sintern;
    }
    return NULL;
}

static void intern_add(LcrtState* S, LcrtString* str) {
    if (S->nintern * 2 >= S->sintern) intern_grow(S);
    unsigned h = hash_bytes(str->data, str->len) % (unsigned)S->sintern;
    while (S->intern[h]) h = (h + 1u) % (unsigned)S->sintern;
    S->intern[h] = str;
    S->nintern++;
}

LcrtValue lcrt_string_n(LcrtState* S, const char* s, size_t n) {
    maybe_gc(S);
    if (n <= 40) {
        LcrtString* hit = intern_find(S, s, n);
        if (hit) {
            LcrtValue v = lcrt_nil();
            v.type = LCRT_STRING;
            v.as.s = hit;
            return v;
        }
    }
    LcrtString* str = (LcrtString*)xmalloc(sizeof(LcrtString));
    str->len = n;
    str->cap = n;
    str->data = (char*)xmalloc(n + 1);
    memcpy(str->data, s, n);
    str->data[n] = '\0';
    str->marked = 0;
    str->unique = n > 40 ? 1 : 0;
    str->next = S->strings;
    S->strings = str;
    if (n <= 40) intern_add(S, str);
    note_alloc(S, sizeof(LcrtString) + n + 1);
    LcrtValue v = lcrt_nil();
    v.type = LCRT_STRING;
    v.as.s = str;
    return v;
}

LcrtValue lcrt_string(LcrtState* S, const char* s) {
    return lcrt_string_n(S, s, strlen(s));
}

static LcrtClosure* new_closure(LcrtState* S, LcrtCFunc f, LcrtValue env, int nup, LcrtUpval** ups) {
    maybe_gc(S);
    LcrtClosure* cl = (LcrtClosure*)xmalloc(sizeof(LcrtClosure));
    cl->f = f;
    cl->env = env;
    cl->nup = nup;
    cl->up = NULL;
    if (nup > 0) {
        cl->up = (LcrtUpval**)xmalloc(sizeof(LcrtUpval*) * (size_t)nup);
        for (int i = 0; i < nup; ++i) cl->up[i] = ups[i];
    }
    cl->marked = 0;
    cl->next = S->closures;
    S->closures = cl;
    note_alloc(S, sizeof(LcrtClosure) + (nup > 0 ? sizeof(LcrtUpval*) * (size_t)nup : 0));
    return cl;
}

LcrtValue lcrt_function(LcrtCFunc f) {
    /* Builtin without state: allocate a detached closure. Prefer lcrt_closure. */
    LcrtClosure* cl = (LcrtClosure*)xmalloc(sizeof(LcrtClosure));
    cl->f = f;
    cl->env = lcrt_nil();
    cl->nup = 0;
    cl->up = NULL;
    cl->marked = 0;
    cl->next = NULL;
    LcrtValue v = lcrt_nil();
    v.type = LCRT_FUNCTION;
    v.as.f = cl;
    return v;
}

LcrtValue lcrt_closure(LcrtState* S, LcrtCFunc f, int nup, LcrtUpval** ups) {
    LcrtValue env = lcrt_nil();
    env.type = LCRT_TABLE;
    env.as.t = S->globals;
    if (S->nframes > 0 && S->frames[S->nframes - 1]) env = S->frames[S->nframes - 1]->env;
    LcrtClosure* cl = new_closure(S, f, env, nup, ups);
    LcrtValue v = lcrt_nil();
    v.type = LCRT_FUNCTION;
    v.as.f = cl;
    return v;
}

LcrtValue lcrt_current_func(LcrtState* S) {
    LcrtValue v = lcrt_nil();
    if (S && S->nframes > 0 && S->frames[S->nframes - 1]) {
        v.type = LCRT_FUNCTION;
        v.as.f = S->frames[S->nframes - 1];
    }
    return v;
}

LcrtUpval* lcrt_upval_new(LcrtState* S, LcrtValue v) {
    maybe_gc(S);
    LcrtUpval* uv = (LcrtUpval*)xmalloc(sizeof(LcrtUpval));
    uv->v = v;
    uv->marked = 0;
    uv->next = S->upvals;
    S->upvals = uv;
    note_alloc(S, sizeof(LcrtUpval));
    return uv;
}

LcrtValue lcrt_newtable(LcrtState* S) {
    maybe_gc(S);
    LcrtTable* t = (LcrtTable*)xmalloc(sizeof(LcrtTable));
    t->array = NULL;
    t->iarray = NULL;
    t->farray = NULL;
    t->sarray = NULL;
    t->narray = 0;
    t->acap = 0;
    t->akind = 0;
    t->buckets = NULL;
    t->nbuckets = 0;
    t->nentries = 0;
    t->meta = NULL;
    t->marked = 0;
    t->next = S->tables;
    S->tables = t;
    note_alloc(S, sizeof(LcrtTable));
    LcrtValue v = lcrt_nil();
    v.type = LCRT_TABLE;
    v.as.t = t;
    return v;
}

LcrtValue lcrt_newuserdata(LcrtState* S, void* ptr, size_t size) {
    maybe_gc(S);
    LcrtUserdata* u = (LcrtUserdata*)xmalloc(sizeof(LcrtUserdata));
    u->ptr = ptr;
    u->size = size;
    u->meta = NULL;
    u->gc = NULL;
    u->uv = NULL;
    u->nuv = 0;
    u->marked = 0;
    u->light = 0;
    u->next = S->userdata;
    S->userdata = u;
    note_alloc(S, sizeof(LcrtUserdata) + size);
    LcrtValue v = lcrt_nil();
    v.type = LCRT_USERDATA;
    v.as.u = u;
    return v;
}

LcrtValue lcrt_newlightuserdata(LcrtState* S, void* ptr) {
    LcrtValue v = lcrt_newuserdata(S, ptr, 0);
    if (v.as.u) v.as.u->light = 1;
    return v;
}

void* lcrt_userdata_ptr(LcrtValue v) {
    return v.type == LCRT_USERDATA && v.as.u ? v.as.u->ptr : NULL;
}

int lcrt_userdata_is_light(LcrtValue v) {
    return v.type == LCRT_USERDATA && v.as.u && v.as.u->light;
}

int lcrt_userdata_nuv(LcrtValue v) {
    return v.type == LCRT_USERDATA && v.as.u ? v.as.u->nuv : 0;
}

LcrtValue lcrt_userdata_uv(LcrtValue v, int n) {
    if (v.type != LCRT_USERDATA || !v.as.u || n < 1 || n > v.as.u->nuv) return lcrt_nil();
    return v.as.u->uv[n - 1];
}

int lcrt_userdata_setuv(LcrtValue v, int n, LcrtValue uv) {
    if (v.type != LCRT_USERDATA || !v.as.u || n < 1 || n > v.as.u->nuv) return 0;
    lcrt_escape(uv);
    v.as.u->uv[n - 1] = uv;
    return 1;
}

void lcrt_userdata_set_gc(LcrtValue v, void (*gc)(void* ptr)) {
    if (v.type == LCRT_USERDATA && v.as.u) v.as.u->gc = gc;
}

int lcrt_truthy(LcrtValue v) {
    if (v.type == LCRT_NIL) return 0;
    if (v.type == LCRT_BOOL) return v.as.b;
    return 1;
}

int lcrt_is_number(LcrtValue v) { return v.type == LCRT_INTEGER || v.type == LCRT_FLOAT; }

const char* lcrt_typename(LcrtValue v) {
    switch (v.type) {
        case LCRT_NIL: return "nil";
        case LCRT_BOOL: return "boolean";
        case LCRT_INTEGER:
        case LCRT_FLOAT: return "number";
        case LCRT_STRING: return "string";
        case LCRT_TABLE: return "table";
        case LCRT_FUNCTION: return "function";
        case LCRT_THREAD: return "thread";
        case LCRT_USERDATA: return "userdata";
    }
    return "nil";
}

static double as_float(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_FLOAT) return v.as.n;
    if (v.type == LCRT_INTEGER) return (double)v.as.i;
    if (v.type == LCRT_STRING) return strtod(v.as.s->data, NULL);
    lcrt_error(S, "number expected");
    return 0;
}

static int to_integer(LcrtValue v, long long* out) {
    if (v.type == LCRT_INTEGER) {
        *out = v.as.i;
        return 1;
    }
    if (v.type == LCRT_FLOAT) {
        double n = v.as.n;
        if (floor(n) == n) {
            *out = (long long)n;
            return 1;
        }
        return 0;
    }
    if (v.type == LCRT_STRING) {
        char* end = NULL;
        long long i = strtoll(v.as.s->data, &end, 0);
        if (end && *end == '\0') {
            *out = i;
            return 1;
        }
    }
    return 0;
}

static long long as_integer(LcrtState* S, LcrtValue v) {
    long long i;
    if (!to_integer(v, &i)) lcrt_error(S, "integer expected");
    return i;
}

int lcrt_rawequal(LcrtValue a, LcrtValue b) {
    if (lcrt_is_number(a) && lcrt_is_number(b)) {
        if (a.type == LCRT_INTEGER && b.type == LCRT_INTEGER) return a.as.i == b.as.i;
        double x = a.type == LCRT_INTEGER ? (double)a.as.i : a.as.n;
        double y = b.type == LCRT_INTEGER ? (double)b.as.i : b.as.n;
        return x == y;
    }
    if (a.type != b.type) return 0;
    switch (a.type) {
        case LCRT_NIL: return 1;
        case LCRT_BOOL: return a.as.b == b.as.b;
        case LCRT_STRING:
            return a.as.s->len == b.as.s->len && memcmp(a.as.s->data, b.as.s->data, a.as.s->len) == 0;
        case LCRT_TABLE: return a.as.t == b.as.t;
        case LCRT_FUNCTION: return a.as.f == b.as.f;
        case LCRT_THREAD: return a.as.th == b.as.th;
        case LCRT_USERDATA:
            if (a.as.u && b.as.u && a.as.u->light && b.as.u->light) return a.as.u->ptr == b.as.u->ptr;
            return a.as.u == b.as.u;
        default: return 0;
    }
}

static LcrtTable* metatable_of(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_TABLE) return v.as.t->meta;
    if (v.type == LCRT_STRING) return S->meta_string;
    if (lcrt_is_number(v)) return S->meta_number;
    if (v.type == LCRT_BOOL) return S->meta_bool;
    if (v.type == LCRT_NIL) return S->meta_nil;
    if (v.type == LCRT_FUNCTION) return S->meta_func;
    if (v.type == LCRT_USERDATA && v.as.u) return v.as.u->meta;
    return NULL;
}

static int float_as_int(double n, long long* out) {
    if (n >= -9223372036854775808.0 && n < 9223372036854775808.0) {
        long long i = (long long)n;
        if ((double)i == n) {
            *out = i;
            return 1;
        }
    }
    return 0;
}

static unsigned hash_value(LcrtValue k) {
    switch (k.type) {
        case LCRT_NIL: return 0;
        case LCRT_BOOL: return k.as.b ? 1u : 2u;
        case LCRT_INTEGER: return (unsigned)k.as.i ^ (unsigned)((unsigned long long)k.as.i >> 32);
        case LCRT_FLOAT: {
            long long i = 0;
            if (float_as_int(k.as.n, &i)) return (unsigned)i ^ (unsigned)((unsigned long long)i >> 32);
            union { double n; unsigned long long u; } u;
            u.n = k.as.n;
            return (unsigned)u.u ^ (unsigned)(u.u >> 32);
        }
        case LCRT_STRING: return hash_bytes(k.as.s->data, k.as.s->len);
        case LCRT_TABLE: return (unsigned)((uintptr_t)k.as.t >> 3);
        case LCRT_FUNCTION: return (unsigned)((uintptr_t)k.as.f >> 3);
        case LCRT_THREAD: return (unsigned)((uintptr_t)k.as.th >> 3);
        case LCRT_USERDATA: return (unsigned)((uintptr_t)k.as.u >> 3);
        default: return 0;
    }
}

static void table_rehash(LcrtState* S, LcrtTable* t, int ncap);

static LcrtValue table_get_cstr(LcrtTable* t, const char* name) {
    if (!t || !t->buckets || t->nbuckets <= 0) return lcrt_nil();
    size_t n = strlen(name);
    unsigned h = hash_bytes(name, n) % (unsigned)t->nbuckets;
    for (LcrtPair* p = t->buckets[h]; p; p = p->next) {
        if (p->key.type == LCRT_STRING && p->key.as.s->len == n && memcmp(p->key.as.s->data, name, n) == 0) {
            return p->value;
        }
    }
    return lcrt_nil();
}

static LcrtValue meta_field(LcrtTable* mt, const char* name) {
    return table_get_cstr(mt, name);
}

static int array_index(LcrtValue key, int* idx) {
    long long i = 0;
    if (key.type == LCRT_INTEGER) i = key.as.i;
    else if (key.type == LCRT_FLOAT) {
        if (!float_as_int(key.as.n, &i)) return 0;
    } else {
        return 0;
    }
    if (i < 1 || i > 100000000LL) return 0;
    *idx = (int)i;
    return 1;
}

static LcrtPair* find_pair(LcrtTable* t, LcrtValue key) {
    if (!t || !t->buckets || t->nbuckets <= 0) return NULL;
    unsigned h = hash_value(key) % (unsigned)t->nbuckets;
    for (LcrtPair* p = t->buckets[h]; p; p = p->next) {
        if (lcrt_rawequal(p->key, key)) return p;
    }
    return NULL;
}

static void table_hash_insert(LcrtState* S, LcrtTable* t, LcrtValue key, LcrtValue value) {
    if (t->nbuckets == 0 || t->nentries * 4 >= t->nbuckets * 3) {
        table_rehash(S, t, t->nbuckets ? t->nbuckets * 2 : 8);
    }
    LcrtPair* p = (LcrtPair*)xmalloc(sizeof(LcrtPair));
    p->key = key;
    p->value = value;
    unsigned h = hash_value(key) % (unsigned)t->nbuckets;
    p->next = t->buckets[h];
    t->buckets[h] = p;
    t->nentries++;
    note_alloc(S, sizeof(LcrtPair));
}

static LcrtValue table_array_get(LcrtTable* t, int idx) {
    if (!t || idx < 1 || idx > t->narray) return lcrt_nil();
    if (t->akind == 1) return t->iarray ? lcrt_integer(t->iarray[idx - 1]) : lcrt_nil();
    if (t->akind == 2) return t->farray ? lcrt_float(t->farray[idx - 1]) : lcrt_nil();
    if (t->akind == 3) {
        LcrtValue v = lcrt_nil();
        if (t->sarray && t->sarray[idx - 1]) {
            v.type = LCRT_STRING;
            v.as.s = t->sarray[idx - 1];
        }
        return v;
    }
    return t->array ? t->array[idx - 1] : lcrt_nil();
}

static void table_to_boxed(LcrtState* S, LcrtTable* t) {
    if (!t || t->akind == 0) return;
    int n = t->narray;
    LcrtValue* neu = (LcrtValue*)xmalloc(sizeof(LcrtValue) * (size_t)(n ? n : 1));
    for (int i = 0; i < n; ++i) neu[i] = table_array_get(t, i + 1);
    free(t->iarray);
    free(t->farray);
    free(t->sarray);
    t->iarray = NULL;
    t->farray = NULL;
    t->sarray = NULL;
    t->array = neu;
    t->akind = 0;
    t->acap = n;
    note_alloc(S, sizeof(LcrtValue) * (size_t)n);
}

static void table_ensure_compact(LcrtState* S, LcrtTable* t, int n, int kind) {
    if (n <= t->acap && t->akind == kind) {
        if (n > t->narray) t->narray = n;
        return;
    }
    int ncap = t->acap ? t->acap : 4;
    while (ncap < n) ncap *= 2;
    if (kind == 1) {
        long long* neu = (long long*)xmalloc(sizeof(long long) * (size_t)ncap);
        for (int i = 0; i < t->narray; ++i) neu[i] = t->iarray ? t->iarray[i] : 0;
        free(t->iarray);
        t->iarray = neu;
        note_alloc(S, sizeof(long long) * (size_t)ncap);
    } else if (kind == 2) {
        double* neu = (double*)xmalloc(sizeof(double) * (size_t)ncap);
        for (int i = 0; i < t->narray; ++i) {
            if (t->akind == 1 && t->iarray) neu[i] = (double)t->iarray[i];
            else neu[i] = t->farray ? t->farray[i] : 0;
        }
        free(t->iarray);
        free(t->farray);
        t->iarray = NULL;
        t->farray = neu;
        note_alloc(S, sizeof(double) * (size_t)ncap);
    } else if (kind == 3) {
        LcrtString** neu = (LcrtString**)xmalloc(sizeof(LcrtString*) * (size_t)ncap);
        for (int i = 0; i < ncap; ++i) neu[i] = (i < t->narray && t->sarray) ? t->sarray[i] : NULL;
        free(t->sarray);
        t->sarray = neu;
        note_alloc(S, sizeof(LcrtString*) * (size_t)ncap);
    }
    t->akind = (unsigned char)kind;
    t->acap = ncap;
    if (n > t->narray) t->narray = n;
}

static int table_array_set(LcrtState* S, LcrtTable* t, int idx, LcrtValue value) {
    if (value.type == LCRT_NIL) {
        if (t->akind != 0) table_to_boxed(S, t);
        return 0;
    }
    if (t->akind == 0 && t->narray == 0 && t->nentries == 0) {
        if (value.type == LCRT_INTEGER && idx == 1) {
            table_ensure_compact(S, t, 1, 1);
            t->iarray[0] = value.as.i;
            return 1;
        }
        if (value.type == LCRT_FLOAT && idx == 1) {
            table_ensure_compact(S, t, 1, 2);
            t->farray[0] = value.as.n;
            return 1;
        }
        if (value.type == LCRT_STRING && idx == 1) {
            table_ensure_compact(S, t, 1, 3);
            t->sarray[0] = value.as.s;
            return 1;
        }
    }
    if (t->akind == 1) {
        if (idx > t->narray + 1) {
            table_to_boxed(S, t);
            return 0;
        }
        if (value.type == LCRT_INTEGER) {
            table_ensure_compact(S, t, idx, 1);
            t->iarray[idx - 1] = value.as.i;
            return 1;
        }
        if (value.type == LCRT_FLOAT) {
            table_ensure_compact(S, t, t->narray, 2);
            table_ensure_compact(S, t, idx, 2);
            t->farray[idx - 1] = value.as.n;
            return 1;
        }
        table_to_boxed(S, t);
        return 0;
    }
    if (t->akind == 2) {
        if (idx > t->narray + 1) {
            table_to_boxed(S, t);
            return 0;
        }
        if (value.type == LCRT_INTEGER || value.type == LCRT_FLOAT) {
            table_ensure_compact(S, t, idx, 2);
            t->farray[idx - 1] = value.type == LCRT_INTEGER ? (double)value.as.i : value.as.n;
            return 1;
        }
        table_to_boxed(S, t);
        return 0;
    }
    if (t->akind == 3) {
        if (idx > t->narray + 1) {
            table_to_boxed(S, t);
            return 0;
        }
        if (value.type == LCRT_STRING) {
            table_ensure_compact(S, t, idx, 3);
            t->sarray[idx - 1] = value.as.s;
            return 1;
        }
        table_to_boxed(S, t);
        return 0;
    }
    return 0;
}

static void table_ensure_array(LcrtState* S, LcrtTable* t, int n) {
    if (t->akind != 0) table_to_boxed(S, t);
    if (n <= t->narray) return;
    int ncap = t->narray ? t->narray : 4;
    while (ncap < n) ncap *= 2;
    LcrtValue* neu = (LcrtValue*)xmalloc(sizeof(LcrtValue) * (size_t)ncap);
    for (int i = 0; i < t->narray; ++i) neu[i] = t->array[i];
    for (int i = t->narray; i < ncap; ++i) neu[i] = lcrt_nil();
    if (t->array) {
        if (S->gc_bytes >= sizeof(LcrtValue) * (size_t)t->narray) {
            S->gc_bytes -= sizeof(LcrtValue) * (size_t)t->narray;
        }
        free(t->array);
    }
    t->array = neu;
    t->acap = ncap;
    note_alloc(S, sizeof(LcrtValue) * (size_t)ncap);
    int old = t->narray;
    t->narray = ncap;
    for (int i = old + 1; i <= t->narray; ++i) {
        LcrtPair* p = find_pair(t, lcrt_integer(i));
        if (p) {
            t->array[i - 1] = p->value;
            unsigned h = hash_value(p->key) % (unsigned)t->nbuckets;
            LcrtPair** slot = &t->buckets[h];
            while (*slot) {
                if (*slot == p) {
                    *slot = p->next;
                    free(p);
                    t->nentries--;
                    break;
                }
                slot = &(*slot)->next;
            }
        }
    }
}

static void table_rehash(LcrtState* S, LcrtTable* t, int ncap) {
    LcrtPair** neu = (LcrtPair**)xmalloc(sizeof(LcrtPair*) * (size_t)ncap);
    memset(neu, 0, sizeof(LcrtPair*) * (size_t)ncap);
    for (int i = 0; i < t->nbuckets; ++i) {
        LcrtPair* p = t->buckets[i];
        while (p) {
            LcrtPair* next = p->next;
            unsigned h = hash_value(p->key) % (unsigned)ncap;
            p->next = neu[h];
            neu[h] = p;
            p = next;
        }
    }
    if (t->buckets) {
        if (S->gc_bytes >= sizeof(LcrtPair*) * (size_t)t->nbuckets) {
            S->gc_bytes -= sizeof(LcrtPair*) * (size_t)t->nbuckets;
        }
        free(t->buckets);
    }
    t->buckets = neu;
    t->nbuckets = ncap;
    note_alloc(S, sizeof(LcrtPair*) * (size_t)ncap);
}

static LcrtValue call_mm2(LcrtState* S, LcrtValue mm, LcrtValue a, LcrtValue b) {
    LcrtValue args[2] = {a, b};
    return lcrt_call(S, mm, args, 2);
}

int lcrt_equal(LcrtState* S, LcrtValue a, LcrtValue b) {
    if (lcrt_rawequal(a, b)) return 1;
    if (a.type == LCRT_TABLE || b.type == LCRT_TABLE || a.type == LCRT_USERDATA || b.type == LCRT_USERDATA) {
        LcrtValue mm = meta_field(metatable_of(S, a), "__eq");
        if (mm.type == LCRT_NIL) mm = meta_field(metatable_of(S, b), "__eq");
        if (mm.type == LCRT_FUNCTION) return lcrt_truthy(call_mm2(S, mm, a, b));
    }
    return 0;
}

LcrtValue lcrt_rawget(LcrtValue table, LcrtValue key) {
    if (table.type != LCRT_TABLE) return lcrt_nil();
    int idx = 0;
    if (array_index(key, &idx) && idx <= table.as.t->narray) {
        return table_array_get(table.as.t, idx);
    }
    LcrtPair* p = find_pair(table.as.t, key);
    return p ? p->value : lcrt_nil();
}

void lcrt_rawset(LcrtState* S, LcrtValue table, LcrtValue key, LcrtValue value) {
    if (table.type != LCRT_TABLE) lcrt_error(S, "table expected");
    if (key.type == LCRT_NIL) lcrt_error(S, "table index is nil");
    if (key.type == LCRT_FLOAT && key.as.n != key.as.n) lcrt_error(S, "table index is NaN");
    lcrt_escape(value);
    lcrt_escape(key);
    LcrtTable* t = table.as.t;
    int idx = 0;
    if (array_index(key, &idx) && (idx <= t->narray || idx == t->narray + 1 || (t->narray == 0 && idx == 1))) {
        maybe_gc(S);
        if (table_array_set(S, t, idx, value)) return;
        table_ensure_array(S, t, idx);
        t->array[idx - 1] = value;
        return;
    }
    LcrtPair* p = find_pair(t, key);
    if (p) {
        p->value = value;
        return;
    }
    if (value.type == LCRT_NIL) return;
    maybe_gc(S);
    table_hash_insert(S, t, key, value);
}

LcrtValue lcrt_gettable(LcrtState* S, LcrtValue table, LcrtValue key) {
    LcrtValue cur = table;
    for (int loop = 0; loop < 100; ++loop) {
        if (cur.type == LCRT_TABLE) {
            LcrtValue v = lcrt_rawget(cur, key);
            if (v.type != LCRT_NIL) return v;
            LcrtValue mm = meta_field(cur.as.t->meta, "__index");
            if (mm.type == LCRT_NIL) return lcrt_nil();
            if (mm.type == LCRT_FUNCTION) return call_mm2(S, mm, cur, key);
            cur = mm;
            continue;
        }
        LcrtValue mm = meta_field(metatable_of(S, cur), "__index");
        if (mm.type == LCRT_FUNCTION) return call_mm2(S, mm, cur, key);
        if (mm.type == LCRT_TABLE) {
            cur = mm;
            continue;
        }
        lcrt_error(S, "attempt to index a non-table");
    }
    lcrt_error(S, "loop in gettable");
    return lcrt_nil();
}

long long lcrt_geti_i(LcrtState* S, LcrtValue table, long long key) {
    LcrtValue v = (table.type == LCRT_TABLE && !table.as.t->meta)
                      ? lcrt_rawget(table, lcrt_integer(key))
                      : lcrt_gettable(S, table, lcrt_integer(key));
    long long i = 0;
    if (to_integer(v, &i)) return i;
    lcrt_error(S, "integer expected");
    return 0;
}

void lcrt_seti_i(LcrtState* S, LcrtValue table, long long key, long long value) {
    if (table.type == LCRT_TABLE && !table.as.t->meta) {
        lcrt_rawset(S, table, lcrt_integer(key), lcrt_integer(value));
        return;
    }
    lcrt_settable(S, table, lcrt_integer(key), lcrt_integer(value));
}

double lcrt_geti_n(LcrtState* S, LcrtValue table, long long key) {
    if (table.type == LCRT_TABLE && !table.as.t->meta) {
        LcrtValue v = lcrt_rawget(table, lcrt_integer(key));
        if (v.type == LCRT_FLOAT) return v.as.n;
        if (v.type == LCRT_INTEGER) return (double)v.as.i;
    }
    LcrtValue v = lcrt_gettable(S, table, lcrt_integer(key));
    if (v.type == LCRT_FLOAT) return v.as.n;
    if (v.type == LCRT_INTEGER) return (double)v.as.i;
    lcrt_error(S, "number expected");
    return 0;
}

void lcrt_seti_n(LcrtState* S, LcrtValue table, long long key, double value) {
    if (table.type == LCRT_TABLE && !table.as.t->meta) {
        lcrt_rawset(S, table, lcrt_integer(key), lcrt_float(value));
        return;
    }
    lcrt_settable(S, table, lcrt_integer(key), lcrt_float(value));
}

void lcrt_seti_s(LcrtState* S, LcrtValue table, long long key, LcrtValue value) {
    if (table.type == LCRT_TABLE && !table.as.t->meta) {
        lcrt_rawset(S, table, lcrt_integer(key), value);
        return;
    }
    lcrt_settable(S, table, lcrt_integer(key), value);
}

static LcrtValue table_geti_raw_or_meta(LcrtState* S, LcrtValue table, long long key) {
    if (table.type == LCRT_TABLE && !table.as.t->meta) return lcrt_rawget(table, lcrt_integer(key));
    return lcrt_gettable(S, table, lcrt_integer(key));
}

/* Buffer growth from Lua 5.4.7 luaL_Buffer (MIT): start at LUAL_BUFFERSIZE, grow by 1.5x. */
#define LCRT_BUFFSIZE ((int)(16 * sizeof(void*) * sizeof(double)))

typedef struct LcrtBuf {
    LcrtState* S;
    char init[LCRT_BUFFSIZE];
    char* b;
    size_t n;
    size_t size;
} LcrtBuf;

static void buf_init(LcrtBuf* B, LcrtState* S) {
    B->S = S;
    B->b = B->init;
    B->n = 0;
    B->size = LCRT_BUFFSIZE;
}

static void buf_prep(LcrtBuf* B, size_t sz) {
    if (B->size - B->n >= sz) return;
    if ((size_t)-1 - sz < B->n) lcrt_error(B->S, "buffer too large");
    size_t newsize = (B->size / 2) * 3;
    if (newsize < B->n + sz) newsize = B->n + sz;
    char* nb;
    if (B->b == B->init) {
        nb = (char*)xmalloc(newsize);
        memcpy(nb, B->b, B->n);
    } else {
        nb = (char*)realloc(B->b, newsize);
        if (!nb) lcrt_error(B->S, "not enough memory");
    }
    B->b = nb;
    B->size = newsize;
}

static void buf_addlstring(LcrtBuf* B, const char* s, size_t l) {
    if (l == 0) return;
    buf_prep(B, l);
    memcpy(B->b + B->n, s, l);
    B->n += l;
}

static void buf_addfield(LcrtBuf* B, LcrtValue table, long long i) {
    LcrtValue v = table_geti_raw_or_meta(B->S, table, i);
    if (v.type == LCRT_STRING) {
        buf_addlstring(B, v.as.s->data, v.as.s->len);
        return;
    }
    if (lcrt_is_number(v)) {
        const char* s = lcrt_tostring(B->S, v);
        buf_addlstring(B, s, strlen(s));
        return;
    }
    lcrt_error(B->S, "invalid value in table for 'concat'");
}

static LcrtValue buf_result(LcrtBuf* B) {
    LcrtValue out = lcrt_string_n(B->S, B->b, B->n);
    if (B->b != B->init) free(B->b);
    return out;
}

LcrtValue lcrt_table_concat(LcrtState* S, LcrtValue table, const char* sep, long long i, long long j) {
    if (table.type != LCRT_TABLE) {
        LcrtValue mt = lcrt_getmeta(S, table);
        if (mt.type != LCRT_TABLE || lcrt_rawget(mt, lcrt_string(S, "__index")).type == LCRT_NIL) {
            lcrt_error(S, "table expected");
        }
    }
    if (!sep) sep = "";
    size_t lsep = strlen(sep);
    LcrtBuf b;
    buf_init(&b, S);
    for (; i < j; ++i) {
        buf_addfield(&b, table, i);
        buf_addlstring(&b, sep, lsep);
    }
    if (i == j) buf_addfield(&b, table, i);
    return buf_result(&b);
}

LcrtValue lcrt_table_concatv(LcrtState* S, LcrtValue table, LcrtValue sep, long long i, long long j) {
    const char* s = "";
    if (sep.type == LCRT_STRING && sep.as.s) s = sep.as.s->data;
    else if (sep.type != LCRT_NIL) s = lcrt_tostring(S, sep);
    return lcrt_table_concat(S, table, s, i, j);
}

void lcrt_settable(LcrtState* S, LcrtValue table, LcrtValue key, LcrtValue value) {
    LcrtValue cur = table;
    for (int loop = 0; loop < 100; ++loop) {
        if (cur.type == LCRT_TABLE) {
            LcrtValue old = lcrt_rawget(cur, key);
            LcrtValue mm = meta_field(cur.as.t->meta, "__newindex");
            if (old.type != LCRT_NIL || mm.type == LCRT_NIL) {
                lcrt_rawset(S, cur, key, value);
                return;
            }
            if (mm.type == LCRT_FUNCTION) {
                LcrtValue args[3] = {cur, key, value};
                lcrt_call(S, mm, args, 3);
                return;
            }
            cur = mm;
            continue;
        }
        LcrtValue mm = meta_field(metatable_of(S, cur), "__newindex");
        if (mm.type == LCRT_FUNCTION) {
            LcrtValue args[3] = {cur, key, value};
            lcrt_call(S, mm, args, 3);
            return;
        }
        lcrt_error(S, "attempt to index a non-table");
    }
    lcrt_error(S, "loop in settable");
}

static LcrtValue current_env(LcrtState* S) {
    if (S->nframes > 0 && S->frames[S->nframes - 1]) return S->frames[S->nframes - 1]->env;
    LcrtValue g = lcrt_nil();
    g.type = LCRT_TABLE;
    g.as.t = S->globals;
    return g;
}

LcrtValue lcrt_getglobal(LcrtState* S, const char* name) {
    if (strcmp(name, "_ENV") == 0) return current_env(S);
    return lcrt_gettable(S, current_env(S), lcrt_string(S, name));
}

void lcrt_setglobal(LcrtState* S, const char* name, LcrtValue v) {
    if (strcmp(name, "_ENV") == 0) {
        if (S->nframes > 0 && S->frames[S->nframes - 1]) S->frames[S->nframes - 1]->env = v;
        return;
    }
    lcrt_escape(v);
    lcrt_settable(S, current_env(S), lcrt_string(S, name), v);
}

LcrtRet lcrt_call_ret(LcrtState* S, LcrtValue fn, LcrtValue* args, int nargs) {
    if (fn.type != LCRT_FUNCTION || !fn.as.f || !fn.as.f->f) {
        LcrtValue mm = meta_field(metatable_of(S, fn), "__call");
        if (mm.type == LCRT_FUNCTION) {
            LcrtValue* buf = (LcrtValue*)xmalloc(sizeof(LcrtValue) * (size_t)(nargs + 1));
            buf[0] = fn;
            for (int i = 0; i < nargs; ++i) buf[i + 1] = args[i];
            LcrtRet r = lcrt_call_ret(S, mm, buf, nargs + 1);
            free(buf);
            return r;
        }
        lcrt_error(S, "attempt to call a non-function");
    }
    if (S->nframes >= LCRT_MAXCALL) lcrt_error(S, "stack overflow");
    for (int i = 0; i < nargs; ++i) lcrt_escape(args[i]);
    S->frames[S->nframes++] = fn.as.f;
    LcrtRet r = fn.as.f->f(S, args, nargs);
    S->nframes--;
    return r;
}

LcrtValue lcrt_call(LcrtState* S, LcrtValue fn, LcrtValue* args, int nargs) {
    return lcrt_first(lcrt_call_ret(S, fn, args, nargs));
}

LcrtRet lcrt_call_ret0(LcrtState* S, LcrtValue fn) {
    return lcrt_call_ret(S, fn, NULL, 0);
}
LcrtRet lcrt_call_ret1(LcrtState* S, LcrtValue fn, LcrtValue a) {
    LcrtValue args[1] = {a};
    return lcrt_call_ret(S, fn, args, 1);
}
LcrtRet lcrt_call_ret2(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b) {
    LcrtValue args[2] = {a, b};
    return lcrt_call_ret(S, fn, args, 2);
}
LcrtRet lcrt_call_ret3(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c) {
    LcrtValue args[3] = {a, b, c};
    return lcrt_call_ret(S, fn, args, 3);
}
LcrtRet lcrt_call_ret4(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d) {
    LcrtValue args[4] = {a, b, c, d};
    return lcrt_call_ret(S, fn, args, 4);
}
LcrtValue lcrt_call0(LcrtState* S, LcrtValue fn) { return lcrt_first(lcrt_call_ret0(S, fn)); }
LcrtValue lcrt_call1(LcrtState* S, LcrtValue fn, LcrtValue a) { return lcrt_first(lcrt_call_ret1(S, fn, a)); }
LcrtValue lcrt_call2(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b) {
    return lcrt_first(lcrt_call_ret2(S, fn, a, b));
}
LcrtValue lcrt_call3(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c) {
    return lcrt_first(lcrt_call_ret3(S, fn, a, b, c));
}
LcrtValue lcrt_call4(LcrtState* S, LcrtValue fn, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d) {
    return lcrt_first(lcrt_call_ret4(S, fn, a, b, c, d));
}

LcrtRet lcrt_call_direct(LcrtState* S, LcrtClosure* cl, LcrtValue* args, int nargs) {
    if (!cl || !cl->f) lcrt_error(S, "attempt to call a non-function");
    if (S->nframes >= LCRT_MAXCALL) lcrt_error(S, "stack overflow");
    for (int i = 0; i < nargs; ++i) lcrt_escape(args[i]);
    S->frames[S->nframes++] = cl;
    LcrtRet r = cl->f(S, args, nargs);
    S->nframes--;
    return r;
}

LcrtRet lcrt_call_direct_ret0(LcrtState* S, LcrtClosure* cl) {
    return lcrt_call_direct(S, cl, NULL, 0);
}
LcrtRet lcrt_call_direct_ret1(LcrtState* S, LcrtClosure* cl, LcrtValue a) {
    LcrtValue args[1] = {a};
    return lcrt_call_direct(S, cl, args, 1);
}
LcrtRet lcrt_call_direct_ret2(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b) {
    LcrtValue args[2] = {a, b};
    return lcrt_call_direct(S, cl, args, 2);
}
LcrtRet lcrt_call_direct_ret3(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c) {
    LcrtValue args[3] = {a, b, c};
    return lcrt_call_direct(S, cl, args, 3);
}
LcrtRet lcrt_call_direct_ret4(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d) {
    LcrtValue args[4] = {a, b, c, d};
    return lcrt_call_direct(S, cl, args, 4);
}
LcrtValue lcrt_call_direct0(LcrtState* S, LcrtClosure* cl) { return lcrt_first(lcrt_call_direct_ret0(S, cl)); }
LcrtValue lcrt_call_direct1(LcrtState* S, LcrtClosure* cl, LcrtValue a) { return lcrt_first(lcrt_call_direct_ret1(S, cl, a)); }
LcrtValue lcrt_call_direct2(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b) {
    return lcrt_first(lcrt_call_direct_ret2(S, cl, a, b));
}
LcrtValue lcrt_call_direct3(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c) {
    return lcrt_first(lcrt_call_direct_ret3(S, cl, a, b, c));
}
LcrtValue lcrt_call_direct4(LcrtState* S, LcrtClosure* cl, LcrtValue a, LcrtValue b, LcrtValue c, LcrtValue d) {
    return lcrt_first(lcrt_call_direct_ret4(S, cl, a, b, c, d));
}

LcrtUpval* lcrt_upval(LcrtState* S, int idx) {
    if (S->nframes <= 0) lcrt_error(S, "no current closure");
    LcrtClosure* cl = S->frames[S->nframes - 1];
    if (idx < 0 || idx >= cl->nup) lcrt_error(S, "bad upvalue index");
    return cl->up[idx];
}

LcrtValue lcrt_upget(LcrtState* S, int idx) { return lcrt_upval(S, idx)->v; }
void lcrt_upset(LcrtState* S, int idx, LcrtValue v) {
    lcrt_escape(v);
    lcrt_upval(S, idx)->v = v;
}

LcrtValue lcrt_getmeta(LcrtState* S, LcrtValue v) {
    LcrtTable* mt = metatable_of(S, v);
    if (!mt) return lcrt_nil();
    LcrtValue r = lcrt_nil();
    r.type = LCRT_TABLE;
    r.as.t = mt;
    LcrtValue prot = meta_field(mt, "__metatable");
    return prot.type != LCRT_NIL ? prot : r;
}

int lcrt_setmeta(LcrtState* S, LcrtValue v, LcrtValue mt) {
    LcrtTable* m = NULL;
    if (mt.type == LCRT_TABLE) m = mt.as.t;
    else if (mt.type != LCRT_NIL) lcrt_error(S, "metatable must be table or nil");
    if (v.type == LCRT_TABLE) {
        if (meta_field(v.as.t->meta, "__metatable").type != LCRT_NIL) lcrt_error(S, "cannot change a protected metatable");
        v.as.t->meta = m;
        return 1;
    }
    if (v.type == LCRT_STRING) S->meta_string = m;
    else if (lcrt_is_number(v)) S->meta_number = m;
    else if (v.type == LCRT_BOOL) S->meta_bool = m;
    else if (v.type == LCRT_NIL) S->meta_nil = m;
    else if (v.type == LCRT_FUNCTION) S->meta_func = m;
    else if (v.type == LCRT_USERDATA && v.as.u) {
        if (meta_field(v.as.u->meta, "__metatable").type != LCRT_NIL) lcrt_error(S, "cannot change a protected metatable");
        v.as.u->meta = m;
    }
    return 1;
}

static LcrtValue arith_mm(LcrtState* S, LcrtValue a, LcrtValue b, const char* mmname, LcrtValue fallback, int has) {
    if (has) return fallback;
    LcrtValue mm = meta_field(metatable_of(S, a), mmname);
    if (mm.type == LCRT_NIL) mm = meta_field(metatable_of(S, b), mmname);
    if (mm.type == LCRT_FUNCTION) return call_mm2(S, mm, a, b);
    lcrt_error(S, "arithmetic on non-number");
    return lcrt_nil();
}

static int both_numbers(LcrtValue a, LcrtValue b) {
    return (lcrt_is_number(a) || a.type == LCRT_STRING) && (lcrt_is_number(b) || b.type == LCRT_STRING);
}

LcrtValue lcrt_len(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_STRING) return lcrt_integer((long long)v.as.s->len);
    LcrtValue mm = meta_field(metatable_of(S, v), "__len");
    if (mm.type == LCRT_FUNCTION) {
        LcrtValue args[1] = {v};
        return lcrt_call(S, mm, args, 1);
    }
    if (v.type == LCRT_TABLE) {
        long long n = 0;
        for (;;) {
            if (lcrt_rawget(v, lcrt_integer(n + 1)).type == LCRT_NIL) break;
            ++n;
        }
        return lcrt_integer(n);
    }
    lcrt_error(S, "attempt to get length");
    return lcrt_nil();
}

LcrtValue lcrt_neg(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_INTEGER) return lcrt_integer(-v.as.i);
    if (lcrt_is_number(v) || v.type == LCRT_STRING) return lcrt_float(-as_float(S, v));
    LcrtValue mm = meta_field(metatable_of(S, v), "__unm");
    if (mm.type == LCRT_FUNCTION) {
        LcrtValue args[1] = {v};
        return lcrt_call(S, mm, args, 1);
    }
    lcrt_error(S, "unary minus on non-number");
    return lcrt_nil();
}

LcrtValue lcrt_bnot(LcrtState* S, LcrtValue v) {
    long long i;
    if (to_integer(v, &i)) return lcrt_integer(~i);
    LcrtValue mm = meta_field(metatable_of(S, v), "__bnot");
    if (mm.type == LCRT_FUNCTION) {
        LcrtValue args[1] = {v};
        return lcrt_call(S, mm, args, 1);
    }
    lcrt_error(S, "bitwise on non-integer");
    return lcrt_nil();
}

static LcrtValue arith(LcrtState* S, LcrtValue a, LcrtValue b, char op, const char* mm) {
    if (both_numbers(a, b)) {
        if (a.type == LCRT_INTEGER && b.type == LCRT_INTEGER && op != '/') {
            long long x = a.as.i, y = b.as.i;
            if (op == '+') return lcrt_integer(x + y);
            if (op == '-') return lcrt_integer(x - y);
            if (op == '*') return lcrt_integer(x * y);
        }
        double x = as_float(S, a), y = as_float(S, b);
        if (op == '+') return lcrt_float(x + y);
        if (op == '-') return lcrt_float(x - y);
        if (op == '*') return lcrt_float(x * y);
        if (op == '/') return lcrt_float(x / y);
    }
    return arith_mm(S, a, b, mm, lcrt_nil(), 0);
}

LcrtValue lcrt_add(LcrtState* S, LcrtValue a, LcrtValue b) { return arith(S, a, b, '+', "__add"); }
LcrtValue lcrt_sub(LcrtState* S, LcrtValue a, LcrtValue b) { return arith(S, a, b, '-', "__sub"); }
LcrtValue lcrt_mul(LcrtState* S, LcrtValue a, LcrtValue b) { return arith(S, a, b, '*', "__mul"); }
LcrtValue lcrt_div(LcrtState* S, LcrtValue a, LcrtValue b) { return arith(S, a, b, '/', "__div"); }

LcrtValue lcrt_idiv(LcrtState* S, LcrtValue a, LcrtValue b) {
    if (both_numbers(a, b)) {
        if (a.type == LCRT_INTEGER && b.type == LCRT_INTEGER) {
            long long m = a.as.i, n = b.as.i;
            if (n == 0) lcrt_error(S, "attempt to divide by zero");
            if (n == -1) return lcrt_integer(-m);
            long long q = m / n;
            if ((m ^ n) < 0 && m % n != 0) q -= 1;
            return lcrt_integer(q);
        }
        return lcrt_float(floor(as_float(S, a) / as_float(S, b)));
    }
    return arith_mm(S, a, b, "__idiv", lcrt_nil(), 0);
}

LcrtValue lcrt_mod(LcrtState* S, LcrtValue a, LcrtValue b) {
    if (both_numbers(a, b)) {
        if (a.type == LCRT_INTEGER && b.type == LCRT_INTEGER) {
            long long m = a.as.i, n = b.as.i;
            if (n == 0) lcrt_error(S, "attempt to perform n%0");
            if (n == -1) return lcrt_integer(0);
            long long r = m % n;
            if (r != 0 && (r ^ n) < 0) r += n;
            return lcrt_integer(r);
        }
        double m = as_float(S, a), n = as_float(S, b);
        return lcrt_float(m - floor(m / n) * n);
    }
    return arith_mm(S, a, b, "__mod", lcrt_nil(), 0);
}

LcrtValue lcrt_pow(LcrtState* S, LcrtValue a, LcrtValue b) {
    if (both_numbers(a, b)) return lcrt_float(pow(as_float(S, a), as_float(S, b)));
    return arith_mm(S, a, b, "__pow", lcrt_nil(), 0);
}

static LcrtValue bitop(LcrtState* S, LcrtValue a, LcrtValue b, char op, const char* mm) {
    long long x, y;
    if (to_integer(a, &x) && to_integer(b, &y)) {
        if (op == '&') return lcrt_integer(x & y);
        if (op == '|') return lcrt_integer(x | y);
        if (op == '^') return lcrt_integer(x ^ y);
    }
    return arith_mm(S, a, b, mm, lcrt_nil(), 0);
}

LcrtValue lcrt_band(LcrtState* S, LcrtValue a, LcrtValue b) { return bitop(S, a, b, '&', "__band"); }
LcrtValue lcrt_bor(LcrtState* S, LcrtValue a, LcrtValue b) { return bitop(S, a, b, '|', "__bor"); }
LcrtValue lcrt_bxor(LcrtState* S, LcrtValue a, LcrtValue b) { return bitop(S, a, b, '^', "__bxor"); }

static long long shiftl(long long x, long long y) {
    if (y < 0) {
        if (y <= -64) return 0;
        return (long long)((unsigned long long)x >> (unsigned)(-y));
    }
    if (y >= 64) return 0;
    return (long long)((unsigned long long)x << (unsigned)y);
}

LcrtValue lcrt_shl(LcrtState* S, LcrtValue a, LcrtValue b) {
    long long x, y;
    if (to_integer(a, &x) && to_integer(b, &y)) return lcrt_integer(shiftl(x, y));
    return arith_mm(S, a, b, "__shl", lcrt_nil(), 0);
}

LcrtValue lcrt_shr(LcrtState* S, LcrtValue a, LcrtValue b) {
    long long x, y;
    if (to_integer(a, &x) && to_integer(b, &y)) return lcrt_integer(shiftl(x, -y));
    return arith_mm(S, a, b, "__shr", lcrt_nil(), 0);
}

const char* lcrt_tostring(LcrtState* S, LcrtValue v) {
    if (S) {
        free(S->tostring_buf);
        S->tostring_buf = NULL;
    }
    switch (v.type) {
        case LCRT_NIL: return "nil";
        case LCRT_BOOL: return v.as.b ? "true" : "false";
        case LCRT_INTEGER: {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "%lld", v.as.i);
            if (!S) return "integer";
            S->tostring_buf = (char*)xmalloc(strlen(tmp) + 1);
            strcpy(S->tostring_buf, tmp);
            return S->tostring_buf;
        }
        case LCRT_FLOAT: {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "%.14g", v.as.n);
            if (!S) return "float";
            S->tostring_buf = (char*)xmalloc(strlen(tmp) + 8);
            strcpy(S->tostring_buf, tmp);
            if (!strchr(tmp, '.') && !strchr(tmp, 'e') && !strchr(tmp, 'E') && !strchr(tmp, 'n')) {
                strcat(S->tostring_buf, ".0");
            }
            return S->tostring_buf;
        }
        case LCRT_STRING: return v.as.s->data;
        case LCRT_TABLE: return "table";
        case LCRT_FUNCTION: return "function";
        case LCRT_THREAD: return "thread";
        case LCRT_USERDATA: return "userdata";
    }
    return "?";
}

LcrtValue lcrt_concat(LcrtState* S, LcrtValue a, LcrtValue b) {
    if ((a.type == LCRT_STRING || lcrt_is_number(a)) && (b.type == LCRT_STRING || lcrt_is_number(b))) {
        char na[64];
        char nb[64];
        const char* sa;
        const char* sb;
        size_t la;
        size_t lb;
        if (a.type == LCRT_STRING) {
            sa = a.as.s->data;
            la = a.as.s->len;
        } else {
            sa = lcrt_tostring(S, a);
            snprintf(na, sizeof(na), "%s", sa);
            sa = na;
            la = strlen(sa);
        }
        if (b.type == LCRT_STRING) {
            sb = b.as.s->data;
            lb = b.as.s->len;
        } else {
            sb = lcrt_tostring(S, b);
            snprintf(nb, sizeof(nb), "%s", sb);
            sb = nb;
            lb = strlen(sb);
        }
        maybe_gc(S);
        if (la + lb <= 40) {
            char tmp[41];
            memcpy(tmp, sa, la);
            memcpy(tmp + la, sb, lb);
            tmp[la + lb] = '\0';
            return lcrt_string_n(S, tmp, la + lb);
        }
        LcrtString* str = (LcrtString*)xmalloc(sizeof(LcrtString));
        str->len = la + lb;
        str->cap = la + lb;
        str->data = (char*)xmalloc(str->cap + 1);
        memcpy(str->data, sa, la);
        memcpy(str->data + la, sb, lb);
        str->data[str->len] = '\0';
        str->marked = 0;
        str->unique = 1;
        str->next = S->strings;
        S->strings = str;
        note_alloc(S, sizeof(LcrtString) + str->cap + 1);
        LcrtValue v = lcrt_nil();
        v.type = LCRT_STRING;
        v.as.s = str;
        return v;
    }
    LcrtValue mm = meta_field(metatable_of(S, a), "__concat");
    if (mm.type == LCRT_NIL) mm = meta_field(metatable_of(S, b), "__concat");
    if (mm.type == LCRT_FUNCTION) return call_mm2(S, mm, a, b);
    lcrt_error(S, "attempt to concatenate");
    return lcrt_nil();
}

void lcrt_escape(LcrtValue v) {
    if (v.type == LCRT_STRING && v.as.s) v.as.s->unique = 0;
}

void lcrt_concat_local(LcrtState* S, LcrtValue* dest, LcrtValue b) {
    if (!dest) return;
    if (dest->type == LCRT_STRING && dest->as.s && dest->as.s->unique && dest->as.s->len > 40 &&
        (b.type == LCRT_STRING || lcrt_is_number(b))) {
        char nb[64];
        const char* sb;
        size_t lb;
        if (b.type == LCRT_STRING) {
            sb = b.as.s->data;
            lb = b.as.s->len;
        } else {
            sb = lcrt_tostring(S, b);
            snprintf(nb, sizeof(nb), "%s", sb);
            sb = nb;
            lb = strlen(sb);
        }
        LcrtString* str = dest->as.s;
        size_t need = str->len + lb;
        if (need > str->cap) {
            size_t ncap = str->cap ? str->cap * 2 : 16;
            while (ncap < need) ncap *= 2;
            str->data = (char*)realloc(str->data, ncap + 1);
            if (!str->data) {
                fprintf(stderr, "lcrt: out of memory\n");
                exit(1);
            }
            if (S->gc_bytes >= str->cap + 1) S->gc_bytes -= str->cap + 1;
            str->cap = ncap;
            note_alloc(S, ncap + 1);
        }
        memcpy(str->data + str->len, sb, lb);
        str->len = need;
        str->data[str->len] = '\0';
        return;
    }
    lcrt_escape(*dest);
    *dest = lcrt_concat(S, *dest, b);
}

static int compare(LcrtState* S, LcrtValue a, LcrtValue b, int is_le) {
    if (a.type == LCRT_STRING && b.type == LCRT_STRING) {
        int c = strcmp(a.as.s->data, b.as.s->data);
        return is_le ? c <= 0 : c < 0;
    }
    if (both_numbers(a, b)) {
        double x = as_float(S, a), y = as_float(S, b);
        return is_le ? x <= y : x < y;
    }
    const char* mmname = is_le ? "__le" : "__lt";
    LcrtValue mm = meta_field(metatable_of(S, a), mmname);
    if (mm.type == LCRT_NIL) mm = meta_field(metatable_of(S, b), mmname);
    if (mm.type == LCRT_FUNCTION) return lcrt_truthy(call_mm2(S, mm, a, b));
    if (is_le) {
        mm = meta_field(metatable_of(S, a), "__lt");
        if (mm.type == LCRT_NIL) mm = meta_field(metatable_of(S, b), "__lt");
        if (mm.type == LCRT_FUNCTION) return !lcrt_truthy(call_mm2(S, mm, b, a));
    }
    lcrt_error(S, "attempt to compare");
    return 0;
}

LcrtValue lcrt_lt(LcrtState* S, LcrtValue a, LcrtValue b) { return lcrt_bool(compare(S, a, b, 0)); }
LcrtValue lcrt_le(LcrtState* S, LcrtValue a, LcrtValue b) { return lcrt_bool(compare(S, a, b, 1)); }
LcrtValue lcrt_and(LcrtValue a, LcrtValue b) { return lcrt_truthy(a) ? b : a; }
LcrtValue lcrt_or(LcrtValue a, LcrtValue b) { return lcrt_truthy(a) ? a : b; }

int lcrt_for_continue(LcrtValue i, LcrtValue limit, LcrtValue step) {
    if (i.type == LCRT_INTEGER && limit.type == LCRT_INTEGER && step.type == LCRT_INTEGER) {
        return step.as.i >= 0 ? i.as.i <= limit.as.i : i.as.i >= limit.as.i;
    }
    double iv = i.type == LCRT_INTEGER ? (double)i.as.i : i.as.n;
    double lv = limit.type == LCRT_INTEGER ? (double)limit.as.i : limit.as.n;
    double sv = step.type == LCRT_INTEGER ? (double)step.as.i : step.as.n;
    return sv >= 0 ? iv <= lv : iv >= lv;
}

LcrtRet lcrt_pcall(LcrtState* S, LcrtValue fn, LcrtValue* args, int nargs) {
    if (S->nerrs >= LCRT_MAXERR) lcrt_error(S, "too many nested pcalls");
    LcrtErr* e = &S->errs[S->nerrs++];
    e->active = 1;
    e->err = lcrt_nil();
    if (setjmp(e->jb) == 0) {
        LcrtRet r = lcrt_call_ret(S, fn, args, nargs);
        e->active = 0;
        S->nerrs--;
        LcrtRet out = lcrt_ret0();
        out.v[out.n++] = lcrt_bool(1);
        for (int i = 0; i < r.n && out.n < LCRT_MAXRET; ++i) out.v[out.n++] = r.v[i];
        return out;
    }
    e->active = 0;
    S->nerrs--;
    LcrtRet out = lcrt_ret0();
    out.v[out.n++] = lcrt_bool(0);
    out.v[out.n++] = e->err;
    return out;
}

void lcrt_print(LcrtState* S, LcrtValue* args, int nargs) {
    for (int i = 0; i < nargs; ++i) {
        if (i) fputc('\t', stdout);
        LcrtValue v = args[i];
        LcrtValue mm = meta_field(metatable_of(S, v), "__tostring");
        if (mm.type == LCRT_FUNCTION) {
            LcrtValue a[1] = {v};
            v = lcrt_call(S, mm, a, 1);
        } else if (v.type == LCRT_TABLE || v.type == LCRT_FUNCTION || v.type == LCRT_THREAD || v.type == LCRT_USERDATA) {
            char tmp[64];
            void* p = v.type == LCRT_TABLE ? (void*)v.as.t :
                      v.type == LCRT_FUNCTION ? (void*)v.as.f :
                      v.type == LCRT_THREAD ? (void*)v.as.th : (void*)v.as.u;
            snprintf(tmp, sizeof(tmp), "%s: %p", lcrt_typename(v), p);
            fputs(tmp, stdout);
            continue;
        }
        fputs(lcrt_tostring(S, v), stdout);
    }
    fputc('\n', stdout);
}

/* Conservative GC: mark from globals and scan C stack for heap pointers. */
static void mark_value(LcrtState* S, LcrtValue v);
static void mark_userdata(LcrtState* S, LcrtUserdata* u);

static void mark_table(LcrtState* S, LcrtTable* t) {
    if (!t || t->marked) return;
    t->marked = 1;
    if (t->meta) mark_table(S, t->meta);
    if (t->akind == 0 && t->array) {
        for (int i = 0; i < t->narray; ++i) mark_value(S, t->array[i]);
    } else if (t->akind == 3 && t->sarray) {
        for (int i = 0; i < t->narray; ++i) {
            if (t->sarray[i]) t->sarray[i]->marked = 1;
        }
    }
    for (int i = 0; i < t->nbuckets; ++i) {
        for (LcrtPair* p = t->buckets[i]; p; p = p->next) {
            mark_value(S, p->key);
            mark_value(S, p->value);
        }
    }
}

static void mark_closure(LcrtState* S, LcrtClosure* cl) {
    if (!cl || cl->marked) return;
    cl->marked = 1;
    mark_value(S, cl->env);
    for (int i = 0; i < cl->nup; ++i) {
        if (cl->up[i] && !cl->up[i]->marked) {
            cl->up[i]->marked = 1;
            mark_value(S, cl->up[i]->v);
        }
    }
}

static void mark_thread(LcrtState* S, LcrtThread* th);

static void mark_value(LcrtState* S, LcrtValue v) {
    if (v.type == LCRT_STRING && v.as.s) v.as.s->marked = 1;
    else if (v.type == LCRT_TABLE) mark_table(S, v.as.t);
    else if (v.type == LCRT_FUNCTION) mark_closure(S, v.as.f);
    else if (v.type == LCRT_THREAD) mark_thread(S, v.as.th);
    else if (v.type == LCRT_USERDATA) mark_userdata(S, v.as.u);
}

static void mark_userdata(LcrtState* S, LcrtUserdata* u) {
    if (!u || u->marked) return;
    u->marked = 1;
    if (u->meta) mark_table(S, u->meta);
    for (int i = 0; i < u->nuv; ++i) mark_value(S, u->uv[i]);
}

static void mark_thread(LcrtState* S, LcrtThread* th) {
    if (!th || th->marked) return;
    th->marked = 1;
    mark_closure(S, th->closure);
    if (th->resume_args) {
        for (int i = 0; i < th->resume_nargs; ++i) mark_value(S, th->resume_args[i]);
    }
    for (int i = 0; i < th->yield.n; ++i) mark_value(S, th->yield.v[i]);
}

typedef struct PtrSet {
    void** slots;
    int cap;
} PtrSet;

static unsigned ptr_hash(void* p) {
    uintptr_t x = (uintptr_t)p;
    x ^= x >> 17;
    return (unsigned)x;
}

static void ptrset_add(PtrSet* set, void* p) {
    if (!p || set->cap <= 0) return;
    unsigned h = ptr_hash(p) % (unsigned)set->cap;
    while (set->slots[h] && set->slots[h] != p) h = (h + 1u) % (unsigned)set->cap;
    set->slots[h] = p;
}

static int ptrset_has(PtrSet* set, void* p) {
    if (!p || set->cap <= 0) return 0;
    unsigned h = ptr_hash(p) % (unsigned)set->cap;
    for (int i = 0; i < set->cap; ++i) {
        if (!set->slots[h]) return 0;
        if (set->slots[h] == p) return 1;
        h = (h + 1u) % (unsigned)set->cap;
    }
    return 0;
}

static void* host_stack_base(void) {
#ifdef _WIN32
    return ((NT_TIB*)NtCurrentTeb())->StackBase;
#else
    return NULL;
#endif
}

static void free_table_storage(LcrtTable* t) {
    free(t->array);
    free(t->iarray);
    free(t->farray);
    free(t->sarray);
    for (int i = 0; i < t->nbuckets; ++i) {
        LcrtPair* p = t->buckets[i];
        while (p) {
            LcrtPair* next = p->next;
            free(p);
            p = next;
        }
    }
    free(t->buckets);
    free(t);
}

static void rebuild_intern(LcrtState* S) {
    if (!S->intern) return;
    memset(S->intern, 0, sizeof(LcrtString*) * (size_t)S->sintern);
    S->nintern = 0;
    for (LcrtString* s = S->strings; s; s = s->next) {
        if (s->len <= 40) intern_add(S, s);
    }
}

void lcrt_gc(LcrtState* S) {
    if (!S || S->gc_busy) return;
    S->gc_busy = 1;
    for (LcrtString* s = S->strings; s; s = s->next) s->marked = 0;
    for (LcrtTable* t = S->tables; t; t = t->next) t->marked = 0;
    for (LcrtClosure* c = S->closures; c; c = c->next) c->marked = 0;
    for (LcrtUpval* u = S->upvals; u; u = u->next) u->marked = 0;
    for (LcrtThread* th = S->threads; th; th = th->next) th->marked = 0;
    for (LcrtUserdata* u = S->userdata; u; u = u->next) u->marked = 0;

    mark_table(S, S->globals);
    mark_table(S, S->registry);
    if (S->meta_string) mark_table(S, S->meta_string);
    if (S->meta_number) mark_table(S, S->meta_number);
    if (S->meta_bool) mark_table(S, S->meta_bool);
    if (S->meta_nil) mark_table(S, S->meta_nil);
    if (S->meta_func) mark_table(S, S->meta_func);
    for (int i = 0; i < S->nframes; ++i) mark_closure(S, S->frames[i]);
    for (int i = 0; i < S->ntbc; ++i) mark_value(S, S->tbc[i]);
    for (int i = 0; i < S->nerrs; ++i) mark_value(S, S->errs[i].err);
    if (S->current_thread) mark_thread(S, S->current_thread);
    for (int i = 0; i < S->nroots; ++i) {
        if (S->roots[i]) mark_value(S, *S->roots[i]);
    }
    for (int i = 0; i < 192; ++i) mark_closure(S, S->stdlib[i]);
    mark_value(S, S->hook);

    jmp_buf regs;
    setjmp(regs);

    int nobj = 0;
    for (LcrtTable* t = S->tables; t; t = t->next) nobj++;
    for (LcrtString* s = S->strings; s; s = s->next) nobj++;
    for (LcrtClosure* c = S->closures; c; c = c->next) nobj++;
    for (LcrtUpval* u = S->upvals; u; u = u->next) nobj++;
    for (LcrtThread* th = S->threads; th; th = th->next) nobj++;
    for (LcrtUserdata* u = S->userdata; u; u = u->next) nobj++;
    PtrSet set;
    set.cap = 16;
    while (set.cap < nobj * 2 + 16) set.cap *= 2;
    set.slots = (void**)xmalloc(sizeof(void*) * (size_t)set.cap);
    memset(set.slots, 0, sizeof(void*) * (size_t)set.cap);
    for (LcrtTable* t = S->tables; t; t = t->next) ptrset_add(&set, t);
    for (LcrtString* s = S->strings; s; s = s->next) ptrset_add(&set, s);
    for (LcrtClosure* c = S->closures; c; c = c->next) ptrset_add(&set, c);
    for (LcrtUpval* u = S->upvals; u; u = u->next) ptrset_add(&set, u);
    for (LcrtThread* th = S->threads; th; th = th->next) ptrset_add(&set, th);
    for (LcrtUserdata* u = S->userdata; u; u = u->next) ptrset_add(&set, u);

    void* top = NULL;
    top = &top;
    void* base = host_stack_base();
    if (!base) base = S->stack_base;
    uintptr_t a = (uintptr_t)top;
    uintptr_t b = (uintptr_t)base;
    if (a > b) {
        uintptr_t tmp = a;
        a = b;
        b = tmp;
    }
    a &= ~(uintptr_t)(sizeof(void*) - 1);
    for (uintptr_t p = a; p + sizeof(void*) <= b; p += sizeof(void*)) {
        void* cand = *(void**)p;
        if (!ptrset_has(&set, cand)) continue;
        int found = 0;
        for (LcrtTable* t = S->tables; t; t = t->next) if ((void*)t == cand) { mark_table(S, t); found = 1; break; }
        if (found) continue;
        for (LcrtString* s = S->strings; s; s = s->next) if ((void*)s == cand) { s->marked = 1; found = 1; break; }
        if (found) continue;
        for (LcrtClosure* c = S->closures; c; c = c->next) if ((void*)c == cand) { mark_closure(S, c); found = 1; break; }
        if (found) continue;
        for (LcrtUpval* u = S->upvals; u; u = u->next) if ((void*)u == cand) { u->marked = 1; mark_value(S, u->v); found = 1; break; }
        if (found) continue;
        for (LcrtThread* th = S->threads; th; th = th->next) if ((void*)th == cand) { mark_thread(S, th); found = 1; break; }
        if (found) continue;
        for (LcrtUserdata* u = S->userdata; u; u = u->next) if ((void*)u == cand) { mark_userdata(S, u); break; }
    }
    free(set.slots);

    LcrtString** sp = &S->strings;
    while (*sp) {
        if (!(*sp)->marked) {
            LcrtString* dead = *sp;
            *sp = dead->next;
            free(dead->data);
            free(dead);
        } else sp = &(*sp)->next;
    }
    rebuild_intern(S);

    LcrtTable** tp = &S->tables;
    while (*tp) {
        if (!(*tp)->marked) {
            LcrtTable* dead = *tp;
            *tp = dead->next;
            free_table_storage(dead);
        } else tp = &(*tp)->next;
    }

    LcrtClosure** cp = &S->closures;
    while (*cp) {
        if (!(*cp)->marked) {
            LcrtClosure* dead = *cp;
            *cp = dead->next;
            free(dead->up);
            free(dead);
        } else cp = &(*cp)->next;
    }

    LcrtUpval** up = &S->upvals;
    while (*up) {
        if (!(*up)->marked) {
            LcrtUpval* dead = *up;
            *up = dead->next;
            free(dead);
        } else up = &(*up)->next;
    }

    LcrtThread** thp = &S->threads;
    while (*thp) {
        LcrtThread* th = *thp;
        if (!th->marked && th != S->current_thread) {
            *thp = th->next;
#ifdef _WIN32
            if (th->fiber) DeleteFiber(th->fiber);
#endif
            free(th);
        } else thp = &th->next;
    }

    LcrtUserdata** uptr = &S->userdata;
    while (*uptr) {
        LcrtUserdata* u = *uptr;
        if (!u->marked) {
            *uptr = u->next;
            if (u->meta) {
                LcrtValue mm = table_get_cstr(u->meta, "__gc");
                if (mm.type == LCRT_FUNCTION) {
                    LcrtValue v = lcrt_nil();
                    v.type = LCRT_USERDATA;
                    v.as.u = u;
                    lcrt_call(S, mm, &v, 1);
                }
            }
            if (u->gc) u->gc(u->ptr);
            free(u->uv);
            free(u);
        } else uptr = &(*uptr)->next;
    }

    size_t live = 0;
    for (LcrtString* s = S->strings; s; s = s->next) live += sizeof(LcrtString) + s->len + 1;
    for (LcrtTable* t = S->tables; t; t = t->next) live += sizeof(LcrtTable) + sizeof(LcrtPair*) * (size_t)t->nbuckets + sizeof(LcrtPair) * (size_t)t->nentries;
    for (LcrtClosure* c = S->closures; c; c = c->next) live += sizeof(LcrtClosure);
    for (LcrtUpval* uv = S->upvals; uv; uv = uv->next) live += sizeof(LcrtUpval);
    for (LcrtUserdata* u = S->userdata; u; u = u->next) live += sizeof(LcrtUserdata) + u->size;
    S->gc_bytes = live;
    S->gc_thresh = live * 2;
    if (S->gc_thresh < 256 * 1024) S->gc_thresh = 256 * 1024;
    S->gc_busy = 0;
}

static void note_alloc(LcrtState* S, size_t n) {
    if (S) S->gc_bytes += n;
}

static void maybe_gc(LcrtState* S) {
    if (S && !S->gc_busy && S->gc_bytes >= S->gc_thresh) lcrt_gc(S);
}

void lcrt_gc_root(LcrtState* S, LcrtValue* slot) {
    lcrt_gc_root_range(S, slot, 1);
}

void lcrt_gc_root_range(LcrtState* S, LcrtValue* slots, int n) {
    if (!S || !slots || n <= 0) return;
    for (int i = 0; i < n; ++i) {
        if (S->nroots >= S->sroots) {
            int ncap = S->sroots ? S->sroots * 2 : 32;
            S->roots = (LcrtValue**)realloc(S->roots, sizeof(LcrtValue*) * (size_t)ncap);
            if (!S->roots) {
                fprintf(stderr, "lcrt: out of memory\n");
                exit(1);
            }
            S->sroots = ncap;
        }
        S->roots[S->nroots++] = &slots[i];
    }
}

size_t lcrt_gc_bytes(LcrtState* S) {
    return S ? S->gc_bytes : 0;
}

LcrtClosure* lcrt_std(LcrtState* S, int id) {
    if (!S || id < 0 || id >= 192) return NULL;
    return S->stdlib[id];
}

void lcrt_stdlib_set(LcrtState* S, int id, LcrtClosure* cl) {
    if (!S || id < 0 || id >= 192) return;
    S->stdlib[id] = cl;
}

void lcrt_thread_register(LcrtState* S, LcrtThread* th) {
    if (!S || !th) return;
    th->next = S->threads;
    S->threads = th;
    note_alloc(S, sizeof(LcrtThread));
}

LcrtState* lcrt_newstate(void) {
    LcrtState* S = (LcrtState*)xmalloc(sizeof(LcrtState));
    memset(S, 0, sizeof(*S));
    S->stack_base = host_stack_base();
    S->gc_thresh = 256 * 1024;
    LcrtValue globals = lcrt_newtable(S);
    S->globals = globals.as.t;
    LcrtValue registry = lcrt_newtable(S);
    S->registry = registry.as.t;
    lcrt_openlibs(S);
    return S;
}

void lcrt_close(LcrtState* S) {
    if (!S) return;
    S->gc_busy = 1;
    while (S->strings) {
        LcrtString* dead = S->strings;
        S->strings = dead->next;
        free(dead->data);
        free(dead);
    }
    while (S->tables) {
        LcrtTable* dead = S->tables;
        S->tables = dead->next;
        free_table_storage(dead);
    }
    while (S->closures) {
        LcrtClosure* dead = S->closures;
        S->closures = dead->next;
        free(dead->up);
        free(dead);
    }
    while (S->upvals) {
        LcrtUpval* dead = S->upvals;
        S->upvals = dead->next;
        free(dead);
    }
    while (S->threads) {
        LcrtThread* dead = S->threads;
        S->threads = dead->next;
#ifdef _WIN32
        if (dead->fiber) DeleteFiber(dead->fiber);
#endif
        free(dead);
    }
    while (S->userdata) {
        LcrtUserdata* dead = S->userdata;
        S->userdata = dead->next;
        if (dead->gc) dead->gc(dead->ptr);
        free(dead->uv);
        free(dead);
    }
    free(S->intern);
    free(S->roots);
    free(S->tostring_buf);
    free(S);
}

void lcrt_hook_set(LcrtState* S, LcrtValue hook, const char* mask, int count) {
    if (!S) return;
    S->hook = hook;
    memset(S->hook_mask, 0, sizeof(S->hook_mask));
    if (mask) strncpy(S->hook_mask, mask, sizeof(S->hook_mask) - 1);
    S->hook_count = count;
    S->hook_left = count;
}

LcrtValue lcrt_hook_get(LcrtState* S) { return S ? S->hook : lcrt_nil(); }
const char* lcrt_hook_mask(LcrtState* S) { return S ? S->hook_mask : ""; }
int lcrt_hook_count(LcrtState* S) { return S ? S->hook_count : 0; }
int lcrt_nframes(LcrtState* S) { return S ? S->nframes : 0; }

LcrtThread* lcrt_current_thread(LcrtState* S) { return S->current_thread; }
void lcrt_set_current_thread(LcrtState* S, LcrtThread* th) { S->current_thread = th; }
LcrtValue lcrt_globals(LcrtState* S) {
    LcrtValue g = lcrt_nil();
    g.type = LCRT_TABLE;
    g.as.t = S->globals;
    return g;
}

LcrtRet lcrt_next(LcrtState* S, LcrtValue table, LcrtValue key) {
    if (table.type != LCRT_TABLE) lcrt_error(S, "table expected");
    LcrtTable* t = table.as.t;
    int idx = 0;
    int start_array = 0;
    if (key.type == LCRT_NIL) {
        start_array = 0;
    } else if (array_index(key, &idx) && idx <= t->narray) {
        start_array = idx;
    } else {
        start_array = t->narray;
    }
    for (int i = start_array; i < t->narray; ++i) {
        LcrtValue item = table_array_get(t, i + 1);
        if (item.type != LCRT_NIL) {
            LcrtValue out[2] = {lcrt_integer(i + 1), item};
            return lcrt_retn(out, 2);
        }
    }
    if (!t->buckets || t->nbuckets <= 0) return lcrt_ret1(lcrt_nil());
    int start_bucket = 0;
    LcrtPair* p = NULL;
    if (key.type != LCRT_NIL && !(array_index(key, &idx) && idx <= t->narray)) {
        LcrtPair* cur = find_pair(t, key);
        if (!cur) lcrt_error(S, "invalid key to 'next'");
        p = cur->next;
        start_bucket = (int)(hash_value(cur->key) % (unsigned)t->nbuckets);
        if (!p) start_bucket++;
    }
    for (int i = start_bucket; i < t->nbuckets; ++i) {
        if (!p) p = t->buckets[i];
        while (p) {
            if (p->value.type != LCRT_NIL) {
                LcrtValue out[2] = {p->key, p->value};
                return lcrt_retn(out, 2);
            }
            p = p->next;
        }
    }
    return lcrt_ret1(lcrt_nil());
}
