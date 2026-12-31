/*
** Table library algorithms ported from Lua 5.4.7 ltablib.c (MIT).
** Calls operate on LcrtValue / LcrtTable directly.
*/
#include "lcrt_internal.h"

#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TAB_R 1
#define TAB_W 2
#define TAB_L 4
#define TAB_RW (TAB_R | TAB_W)

typedef unsigned int IdxT;

#define RANLIMIT 100u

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

static long long opt_int(LcrtState* S, LcrtValue* args, int nargs, int i, long long def) {
    if (i >= nargs || args[i].type == LCRT_NIL) return def;
    return check_int(S, args[i]);
}

static int checkfield(LcrtState* S, LcrtValue mt, const char* key) {
    (void)S;
    return lcrt_rawget(mt, lcrt_string(S, key)).type != LCRT_NIL;
}

static void checktab(LcrtState* S, LcrtValue t, int what) {
    if (t.type == LCRT_TABLE) return;
    LcrtValue mt = lcrt_getmeta(S, t);
    if (mt.type == LCRT_TABLE &&
        (!(what & TAB_R) || checkfield(S, mt, "__index")) &&
        (!(what & TAB_W) || checkfield(S, mt, "__newindex")) &&
        (!(what & TAB_L) || checkfield(S, mt, "__len"))) {
        return;
    }
    lcrt_error(S, "table expected");
}

static long long aux_getn(LcrtState* S, LcrtValue t, int what) {
    checktab(S, t, what | TAB_L);
    LcrtValue n = lcrt_len(S, t);
    if (n.type == LCRT_INTEGER) return n.as.i;
    if (n.type == LCRT_FLOAT) return (long long)n.as.n;
    lcrt_error(S, "object length is not an integer");
    return 0;
}

static LcrtValue geti(LcrtState* S, LcrtValue t, long long i) {
    return lcrt_gettable(S, t, lcrt_integer(i));
}

static void seti(LcrtState* S, LcrtValue t, long long i, LcrtValue v) {
    lcrt_settable(S, t, lcrt_integer(i), v);
}

LcrtRet lcrt_tab_insert(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    long long e = aux_getn(S, t, TAB_RW);
    long long pos;
    e = e + 1;
    if (nargs == 2) {
        pos = e;
    } else if (nargs == 3) {
        pos = check_int(S, args[1]);
        if (!((unsigned long long)pos - 1u < (unsigned long long)e)) {
            lcrt_error(S, "position out of bounds");
        }
        for (long long i = e; i > pos; --i) {
            seti(S, t, i, geti(S, t, i - 1));
        }
    } else {
        lcrt_error(S, "wrong number of arguments to 'insert'");
        return lcrt_ret0();
    }
    seti(S, t, pos, nargs == 2 ? args[1] : args[2]);
    return lcrt_ret0();
}

LcrtRet lcrt_tab_remove(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    long long size = aux_getn(S, t, TAB_RW);
    long long pos = opt_int(S, args, nargs, 1, size);
    if (pos != size) {
        if (!((unsigned long long)pos - 1u <= (unsigned long long)size)) {
            lcrt_error(S, "position out of bounds");
        }
    }
    LcrtValue v = geti(S, t, pos);
    for (; pos < size; ++pos) {
        seti(S, t, pos, geti(S, t, pos + 1));
    }
    seti(S, t, pos, lcrt_nil());
    return lcrt_ret1(v);
}

LcrtRet lcrt_tab_move(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue a1 = arg(args, nargs, 0);
    long long f = check_int(S, arg(args, nargs, 1));
    long long e = check_int(S, arg(args, nargs, 2));
    long long t = check_int(S, arg(args, nargs, 3));
    LcrtValue dest = (nargs > 4 && args[4].type != LCRT_NIL) ? args[4] : a1;
    checktab(S, a1, TAB_R);
    checktab(S, dest, TAB_W);
    if (e >= f) {
        long long n, i;
        if (!(f > 0 || e < LLONG_MAX + f)) lcrt_error(S, "too many elements to move");
        n = e - f + 1;
        if (!(t <= LLONG_MAX - n + 1)) lcrt_error(S, "destination wrap around");
        int same = a1.type == LCRT_TABLE && dest.type == LCRT_TABLE && a1.as.t == dest.as.t;
        if (t > e || t <= f || !same) {
            for (i = 0; i < n; ++i) seti(S, dest, t + i, geti(S, a1, f + i));
        } else {
            for (i = n - 1; i >= 0; --i) seti(S, dest, t + i, geti(S, a1, f + i));
        }
    }
    return lcrt_ret1(dest);
}

LcrtRet lcrt_tab_concat(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    long long last = aux_getn(S, t, TAB_R);
    LcrtValue sep = arg(args, nargs, 1);
    long long i = opt_int(S, args, nargs, 2, 1);
    last = opt_int(S, args, nargs, 3, last);
    if (sep.type == LCRT_NIL) sep = lcrt_string(S, "");
    return lcrt_ret1(lcrt_table_concatv(S, t, sep, i, last));
}

LcrtRet lcrt_tab_pack(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = lcrt_newtable(S);
    for (int i = nargs; i >= 1; --i) {
        lcrt_rawset(S, t, lcrt_integer(i), args[i - 1]);
    }
    lcrt_rawset(S, t, lcrt_string(S, "n"), lcrt_integer(nargs));
    return lcrt_ret1(t);
}

LcrtRet lcrt_tab_unpack(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    long long i = opt_int(S, args, nargs, 1, 1);
    long long e = opt_int(S, args, nargs, 2, aux_getn(S, t, TAB_R));
    if (i > e) return lcrt_ret0();
    unsigned long long n = (unsigned long long)e - (unsigned long long)i;
    if (n >= (unsigned int)INT_MAX || (int)(++n) > LCRT_MAXRET) {
        lcrt_error(S, "too many results to unpack");
    }
    LcrtRet r = lcrt_ret0();
    for (; i < e; ++i) r.v[r.n++] = geti(S, t, i);
    r.v[r.n++] = geti(S, t, e);
    return r;
}

static unsigned int l_randomizePivot(void) {
    clock_t c = clock();
    time_t t = time(NULL);
    unsigned int buff[sizeof(c) / sizeof(unsigned int) + sizeof(t) / sizeof(unsigned int)];
    unsigned int i, rnd = 0;
    memcpy(buff, &c, (sizeof(c) / sizeof(unsigned int)) * sizeof(unsigned int));
    memcpy(buff + sizeof(c) / sizeof(unsigned int), &t,
           (sizeof(t) / sizeof(unsigned int)) * sizeof(unsigned int));
    for (i = 0; i < sizeof(buff) / sizeof(unsigned int); ++i) rnd += buff[i];
    return rnd;
}

static void set2(LcrtState* S, LcrtValue tab, LcrtValue a, LcrtValue b, IdxT i, IdxT j) {
    seti(S, tab, (long long)i, b);
    seti(S, tab, (long long)j, a);
}

static int sort_comp(LcrtState* S, LcrtValue a, LcrtValue b, LcrtValue cmp) {
    if (cmp.type == LCRT_NIL) return lcrt_truthy(lcrt_lt(S, a, b));
    LcrtValue call_args[2] = {a, b};
    return lcrt_truthy(lcrt_call(S, cmp, call_args, 2));
}

static IdxT partition(LcrtState* S, LcrtValue tab, LcrtValue pivot, LcrtValue cmp, IdxT lo, IdxT up) {
    IdxT i = lo;
    IdxT j = up - 1;
    for (;;) {
        LcrtValue ai;
        LcrtValue aj;
        while ((ai = geti(S, tab, (long long)++i), sort_comp(S, ai, pivot, cmp))) {
            if (i == up - 1) lcrt_error(S, "invalid order function for sorting");
        }
        while ((aj = geti(S, tab, (long long)--j), sort_comp(S, pivot, aj, cmp))) {
            if (j < i) lcrt_error(S, "invalid order function for sorting");
        }
        if (j < i) {
            set2(S, tab, geti(S, tab, (long long)(up - 1)), geti(S, tab, (long long)i), up - 1, i);
            return i;
        }
        set2(S, tab, ai, aj, i, j);
    }
}

static IdxT choosePivot(IdxT lo, IdxT up, unsigned int rnd) {
    IdxT r4 = (up - lo) / 4;
    IdxT p = rnd % (r4 * 2) + (lo + r4);
    return p;
}

static void auxsort(LcrtState* S, LcrtValue tab, LcrtValue cmp, IdxT lo, IdxT up, unsigned int rnd) {
    while (lo < up) {
        IdxT p;
        IdxT n;
        LcrtValue a_lo = geti(S, tab, (long long)lo);
        LcrtValue a_up = geti(S, tab, (long long)up);
        if (sort_comp(S, a_up, a_lo, cmp)) set2(S, tab, a_lo, a_up, lo, up);
        if (up - lo == 1) return;
        if (up - lo < RANLIMIT || rnd == 0) p = (lo + up) / 2;
        else p = choosePivot(lo, up, rnd);
        {
            LcrtValue a_p = geti(S, tab, (long long)p);
            a_lo = geti(S, tab, (long long)lo);
            if (sort_comp(S, a_p, a_lo, cmp)) {
                set2(S, tab, a_p, a_lo, p, lo);
            } else {
                a_up = geti(S, tab, (long long)up);
                if (sort_comp(S, a_up, a_p, cmp)) set2(S, tab, a_p, a_up, p, up);
            }
        }
        if (up - lo == 2) return;
        {
            LcrtValue pivot = geti(S, tab, (long long)p);
            LcrtValue a_up1 = geti(S, tab, (long long)(up - 1));
            set2(S, tab, pivot, a_up1, p, up - 1);
            p = partition(S, tab, pivot, cmp, lo, up);
        }
        if (p - lo < up - p) {
            auxsort(S, tab, cmp, lo, p - 1, rnd);
            n = p - lo;
            lo = p + 1;
        } else {
            auxsort(S, tab, cmp, p + 1, up, rnd);
            n = up - p;
            up = p - 1;
        }
        if ((up - lo) / 128 > n) rnd = l_randomizePivot();
    }
}

LcrtRet lcrt_tab_sort(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue t = arg(args, nargs, 0);
    LcrtValue cmp = arg(args, nargs, 1);
    long long n = aux_getn(S, t, TAB_RW);
    if (n > 1) {
        if (n >= INT_MAX) lcrt_error(S, "array too big");
        if (cmp.type != LCRT_NIL && cmp.type != LCRT_FUNCTION) {
            lcrt_error(S, "function expected");
        }
        auxsort(S, t, cmp, 1, (IdxT)n, 0);
    }
    return lcrt_ret0();
}
