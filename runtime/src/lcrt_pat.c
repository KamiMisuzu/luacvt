#include "lcrt_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP_UNFINISHED (-1)
#define CAP_POSITION (-2)
#define LUA_MAXCAPTURES 32
#define MAXCCALLS 200
#define L_ESC '%'
#define uchar(c) ((unsigned char)(c))

typedef struct MatchState {
    LcrtState* S;
    const char* src_init;
    const char* src_end;
    const char* p_end;
    int matchdepth;
    int level;
    struct {
        const char* init;
        ptrdiff_t len;
    } capture[LUA_MAXCAPTURES];
} MatchState;

static const char* match(MatchState* ms, const char* s, const char* p);

static int nospecials(const char* p, size_t l) {
    for (size_t i = 0; i < l; ++i) {
        if (strchr("^$*+?.([%-", p[i])) return 0;
    }
    return 1;
}

static size_t posrelat(long long pos, size_t len) {
    if (pos > 0) return (size_t)pos;
    if (pos == 0) return 1;
    if (pos < -(long long)len) return 1;
    return len + (size_t)pos + 1;
}

static int check_capture(MatchState* ms, int l) {
    l -= '1';
    if (l < 0 || l >= ms->level || ms->capture[l].len == CAP_UNFINISHED) {
        lcrt_error(ms->S, "invalid capture index");
    }
    return l;
}

static int capture_to_close(MatchState* ms) {
    for (int level = ms->level - 1; level >= 0; --level) {
        if (ms->capture[level].len == CAP_UNFINISHED) return level;
    }
    lcrt_error(ms->S, "invalid pattern capture");
    return 0;
}

static const char* classend(MatchState* ms, const char* p) {
    switch (*p++) {
        case L_ESC:
            if (p == ms->p_end) lcrt_error(ms->S, "malformed pattern (ends with '%')");
            return p + 1;
        case '[':
            if (*p == '^') p++;
            do {
                if (p == ms->p_end) lcrt_error(ms->S, "malformed pattern (missing ']')");
                if (*(p++) == L_ESC && p < ms->p_end) p++;
            } while (*p != ']');
            return p + 1;
        default:
            return p;
    }
}

static int match_class(int c, int cl) {
    int res;
    switch (tolower(cl)) {
        case 'a': res = isalpha(c); break;
        case 'c': res = iscntrl(c); break;
        case 'd': res = isdigit(c); break;
        case 'g': res = isgraph(c); break;
        case 'l': res = islower(c); break;
        case 'p': res = ispunct(c); break;
        case 's': res = isspace(c); break;
        case 'u': res = isupper(c); break;
        case 'w': res = isalnum(c); break;
        case 'x': res = isxdigit(c); break;
        case 'z': res = (c == 0); break;
        default: return cl == c;
    }
    return islower(cl) ? res : !res;
}

static int matchbracketclass(int c, const char* p, const char* ec) {
    int sig = 1;
    if (*(p + 1) == '^') {
        sig = 0;
        p++;
    }
    while (++p < ec) {
        if (*p == L_ESC) {
            p++;
            if (match_class(c, uchar(*p))) return sig;
        } else if (*(p + 1) == '-' && p + 2 < ec) {
            p += 2;
            if (uchar(*(p - 2)) <= c && c <= uchar(*p)) return sig;
        } else if (uchar(*p) == c) {
            return sig;
        }
    }
    return !sig;
}

static int singlematch(MatchState* ms, const char* s, const char* p, const char* ep) {
    if (s >= ms->src_end) return 0;
    int c = uchar(*s);
    switch (*p) {
        case '.': return 1;
        case L_ESC: return match_class(c, uchar(*(p + 1)));
        case '[': return matchbracketclass(c, p, ep - 1);
        default: return uchar(*p) == c;
    }
}

static const char* matchbalance(MatchState* ms, const char* s, const char* p) {
    if (p >= ms->p_end - 1) lcrt_error(ms->S, "malformed pattern (missing arguments to '%b')");
    if (*s != *p) return NULL;
    int b = *p, e = *(p + 1), cont = 1;
    while (++s < ms->src_end) {
        if (*s == e) {
            if (--cont == 0) return s + 1;
        } else if (*s == b) {
            cont++;
        }
    }
    return NULL;
}

static const char* max_expand(MatchState* ms, const char* s, const char* p, const char* ep) {
    ptrdiff_t i = 0;
    while (singlematch(ms, s + i, p, ep)) i++;
    while (i >= 0) {
        const char* res = match(ms, s + i, ep + 1);
        if (res) return res;
        i--;
    }
    return NULL;
}

static const char* min_expand(MatchState* ms, const char* s, const char* p, const char* ep) {
    for (;;) {
        const char* res = match(ms, s, ep + 1);
        if (res) return res;
        if (singlematch(ms, s, p, ep)) s++;
        else return NULL;
    }
}

static const char* start_capture(MatchState* ms, const char* s, const char* p, int what) {
    int level = ms->level;
    if (level >= LUA_MAXCAPTURES) lcrt_error(ms->S, "too many captures");
    ms->capture[level].init = s;
    ms->capture[level].len = what;
    ms->level = level + 1;
    const char* res = match(ms, s, p);
    if (!res) ms->level--;
    return res;
}

static const char* end_capture(MatchState* ms, const char* s, const char* p) {
    int l = capture_to_close(ms);
    ms->capture[l].len = s - ms->capture[l].init;
    const char* res = match(ms, s, p);
    if (!res) ms->capture[l].len = CAP_UNFINISHED;
    return res;
}

static const char* match_capture(MatchState* ms, const char* s, int l) {
    l = check_capture(ms, l);
    size_t len = (size_t)ms->capture[l].len;
    if ((size_t)(ms->src_end - s) >= len && memcmp(ms->capture[l].init, s, len) == 0) return s + len;
    return NULL;
}

static const char* match(MatchState* ms, const char* s, const char* p) {
    if (ms->matchdepth-- == 0) lcrt_error(ms->S, "pattern too complex");
init:
    if (p != ms->p_end) {
        switch (*p) {
            case '(':
                s = (*(p + 1) == ')') ? start_capture(ms, s, p + 2, CAP_POSITION)
                                      : start_capture(ms, s, p + 1, CAP_UNFINISHED);
                break;
            case ')':
                s = end_capture(ms, s, p + 1);
                break;
            case '$':
                if (p + 1 != ms->p_end) goto dflt;
                s = (s == ms->src_end) ? s : NULL;
                break;
            case L_ESC:
                switch (*(p + 1)) {
                    case 'b':
                        s = matchbalance(ms, s, p + 2);
                        if (s) {
                            p += 4;
                            goto init;
                        }
                        break;
                    case 'f': {
                        p += 2;
                        if (*p != '[') lcrt_error(ms->S, "missing '[' after '%f' in pattern");
                        const char* ep = classend(ms, p);
                        char previous = (s == ms->src_init) ? '\0' : *(s - 1);
                        if (!matchbracketclass(uchar(previous), p, ep - 1) &&
                            matchbracketclass(uchar(*s), p, ep - 1)) {
                            p = ep;
                            goto init;
                        }
                        s = NULL;
                        break;
                    }
                    case '0': case '1': case '2': case '3': case '4':
                    case '5': case '6': case '7': case '8': case '9':
                        s = match_capture(ms, s, uchar(*(p + 1)));
                        if (s) {
                            p += 2;
                            goto init;
                        }
                        break;
                    default:
                        goto dflt;
                }
                break;
            default:
            dflt: {
                const char* ep = classend(ms, p);
                if (!singlematch(ms, s, p, ep)) {
                    if (*ep == '*' || *ep == '?' || *ep == '-') {
                        p = ep + 1;
                        goto init;
                    }
                    s = NULL;
                } else {
                    switch (*ep) {
                        case '?': {
                            const char* res = match(ms, s + 1, ep + 1);
                            if (res) s = res;
                            else {
                                p = ep + 1;
                                goto init;
                            }
                            break;
                        }
                        case '+':
                            s++;
                            /* fallthrough */
                        case '*':
                            s = max_expand(ms, s, p, ep);
                            break;
                        case '-':
                            s = min_expand(ms, s, p, ep);
                            break;
                        default:
                            s++;
                            p = ep;
                            goto init;
                    }
                }
                break;
            }
        }
    }
    ms->matchdepth++;
    return s;
}

static void prepstate(MatchState* ms, LcrtState* S, const char* s, size_t ls, const char* p, size_t lp) {
    ms->S = S;
    ms->src_init = s;
    ms->src_end = s + ls;
    ms->p_end = p + lp;
    ms->matchdepth = MAXCCALLS;
    ms->level = 0;
}

static LcrtValue capture_value(MatchState* ms, int i, const char* s, const char* e) {
    if (i >= ms->level) {
        if (i == 0) return lcrt_string_n(ms->S, s, (size_t)(e - s));
        lcrt_error(ms->S, "invalid capture index");
    }
    if (ms->capture[i].len == CAP_POSITION) {
        return lcrt_integer((long long)(ms->capture[i].init - ms->src_init) + 1);
    }
    return lcrt_string_n(ms->S, ms->capture[i].init, (size_t)ms->capture[i].len);
}

static LcrtRet push_captures(MatchState* ms, const char* s, const char* e, int find) {
    LcrtRet r = lcrt_ret0();
    int n = ms->level == 0 && !find ? 1 : ms->level;
    if (find) n = ms->level;
    for (int i = 0; i < n && r.n < LCRT_MAXRET; ++i) {
        r.v[r.n++] = capture_value(ms, i, s, e);
    }
    if (!find && ms->level == 0 && r.n == 0) r.v[r.n++] = lcrt_string_n(ms->S, s, (size_t)(e - s));
    return r;
}

LcrtRet lcrt_str_find_aux(LcrtState* S, LcrtValue* args, int nargs, int find) {
    const char* s = args[0].type == LCRT_STRING ? args[0].as.s->data : lcrt_tostring(S, args[0]);
    const char* p = nargs > 1 && args[1].type == LCRT_STRING ? args[1].as.s->data : lcrt_tostring(S, args[1]);
    size_t ls = strlen(s), lp = strlen(p);
    long long initpos = nargs > 2 ? (args[2].type == LCRT_INTEGER ? args[2].as.i : (long long)args[2].as.n) : 1;
    size_t init = posrelat(initpos, ls) - 1;
    if (init > ls) return lcrt_ret1(lcrt_nil());
    int plain = find && nargs > 3 && lcrt_truthy(args[3]);
    if (find && (plain || nospecials(p, lp))) {
        const char* hit = NULL;
        if (lp == 0) hit = s + init;
        else if (lp <= ls - init) {
            for (size_t i = init; i + lp <= ls; ++i) {
                if (memcmp(s + i, p, lp) == 0) {
                    hit = s + i;
                    break;
                }
            }
        }
        if (!hit) return lcrt_ret1(lcrt_nil());
        LcrtValue out[2] = {lcrt_integer((long long)(hit - s) + 1), lcrt_integer((long long)(hit - s) + (long long)lp)};
        return lcrt_retn(out, 2);
    }
    MatchState ms;
    const char* s1 = s + init;
    int anchor = (*p == '^');
    if (anchor) {
        p++;
        lp--;
    }
    prepstate(&ms, S, s, ls, p, lp);
    do {
        ms.level = 0;
        ms.matchdepth = MAXCCALLS;
        const char* res = match(&ms, s1, p);
        if (res) {
            LcrtRet caps = push_captures(&ms, s1, res, find);
            if (find) {
                LcrtRet out = lcrt_ret0();
                out.v[out.n++] = lcrt_integer((long long)(s1 - s) + 1);
                out.v[out.n++] = lcrt_integer((long long)(res - s));
                for (int i = 0; i < caps.n && out.n < LCRT_MAXRET; ++i) out.v[out.n++] = caps.v[i];
                return out;
            }
            return caps.n ? caps : lcrt_ret1(lcrt_string_n(S, s1, (size_t)(res - s1)));
        }
    } while (s1++ < ms.src_end && !anchor);
    return lcrt_ret1(lcrt_nil());
}

static void append(char** buf, size_t* used, size_t* cap, const char* s, size_t n) {
    if (*used + n + 1 > *cap) {
        *cap = (*used + n + 1) * 2;
        *buf = (char*)realloc(*buf, *cap);
    }
    memcpy(*buf + *used, s, n);
    *used += n;
    (*buf)[*used] = 0;
}

LcrtRet lcrt_str_gsub(LcrtState* S, LcrtValue* args, int nargs) {
    const char* src = args[0].type == LCRT_STRING ? args[0].as.s->data : lcrt_tostring(S, args[0]);
    const char* p = args[1].type == LCRT_STRING ? args[1].as.s->data : lcrt_tostring(S, args[1]);
    LcrtValue repl = nargs > 2 ? args[2] : lcrt_nil();
    size_t srcl = strlen(src), lp = strlen(p);
    long long max_s = nargs > 3 ? (args[3].type == LCRT_INTEGER ? args[3].as.i : (long long)args[3].as.n) : (long long)srcl + 1;
    int anchor = (*p == '^');
    if (anchor) {
        p++;
        lp--;
    }
    MatchState ms;
    prepstate(&ms, S, src, srcl, p, lp);
    char* buf = (char*)malloc(srcl + 16);
    size_t used = 0, cap = srcl + 16;
    buf[0] = 0;
    const char* lastmatch = NULL;
    long long n = 0;
    const char* cur = src;
    while (n < max_s) {
        ms.level = 0;
        ms.matchdepth = MAXCCALLS;
        const char* e = match(&ms, cur, p);
        if (e && e != lastmatch) {
            n++;
            LcrtValue val = lcrt_nil();
            int changed = 1;
            if (repl.type == LCRT_FUNCTION) {
                LcrtRet caps = push_captures(&ms, cur, e, 0);
                val = lcrt_first(lcrt_call_ret(S, repl, caps.v, caps.n));
                if (!lcrt_truthy(val)) {
                    changed = 0;
                    val = lcrt_string_n(S, cur, (size_t)(e - cur));
                }
            } else if (repl.type == LCRT_TABLE) {
                LcrtValue key = capture_value(&ms, 0, cur, e);
                val = lcrt_gettable(S, repl, key);
                if (!lcrt_truthy(val)) {
                    changed = 0;
                    val = lcrt_string_n(S, cur, (size_t)(e - cur));
                }
            } else {
                const char* news = repl.type == LCRT_STRING ? repl.as.s->data : lcrt_tostring(S, repl);
                char tmp[4096];
                size_t tused = 0;
                for (const char* q = news; *q; ++q) {
                    if (*q == '%' && q[1]) {
                        ++q;
                        if (*q == '%') tmp[tused++] = '%';
                        else if (*q == '0') {
                            memcpy(tmp + tused, cur, (size_t)(e - cur));
                            tused += (size_t)(e - cur);
                        } else if (*q >= '1' && *q <= '9') {
                            LcrtValue cap = capture_value(&ms, *q - '1', cur, e);
                            const char* cs = cap.type == LCRT_STRING ? cap.as.s->data : lcrt_tostring(S, cap);
                            size_t cl = strlen(cs);
                            memcpy(tmp + tused, cs, cl);
                            tused += cl;
                        }
                    } else {
                        tmp[tused++] = *q;
                    }
                }
                tmp[tused] = 0;
                val = lcrt_string(S, tmp);
            }
            (void)changed;
            const char* vs = val.type == LCRT_STRING ? val.as.s->data : lcrt_tostring(S, val);
            append(&buf, &used, &cap, vs, strlen(vs));
            cur = lastmatch = e;
        } else if (cur < ms.src_end) {
            append(&buf, &used, &cap, cur, 1);
            cur++;
        } else {
            break;
        }
        if (anchor) break;
    }
    append(&buf, &used, &cap, cur, strlen(cur));
    LcrtRet r = lcrt_ret0();
    r.v[r.n++] = lcrt_string(S, buf);
    r.v[r.n++] = lcrt_integer(n);
    free(buf);
    return r;
}

static LcrtRet gmatch_iter(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    LcrtValue srcv = lcrt_upget(S, 0);
    LcrtValue patv = lcrt_upget(S, 1);
    LcrtValue st = lcrt_upget(S, 2);
    const char* src = srcv.as.s->data;
    const char* p = patv.as.s->data;
    size_t ls = srcv.as.s->len, lp = patv.as.s->len;
    long long pos = lcrt_rawget(st, lcrt_integer(1)).as.i;
    long long last = lcrt_rawget(st, lcrt_integer(2)).type == LCRT_INTEGER ? lcrt_rawget(st, lcrt_integer(2)).as.i : -1;
    MatchState ms;
    prepstate(&ms, S, src, ls, p, lp);
    for (const char* s1 = src + pos; s1 <= ms.src_end; ++s1) {
        ms.level = 0;
        ms.matchdepth = MAXCCALLS;
        const char* e = match(&ms, s1, p);
        if (e && (e - src) != last) {
            lcrt_rawset(S, st, lcrt_integer(1), lcrt_integer((long long)(e - src)));
            lcrt_rawset(S, st, lcrt_integer(2), lcrt_integer((long long)(e - src)));
            LcrtRet caps = push_captures(&ms, s1, e, 0);
            return caps.n ? caps : lcrt_ret1(lcrt_string_n(S, s1, (size_t)(e - s1)));
        }
    }
    return lcrt_ret0();
}

LcrtRet lcrt_str_gmatch(LcrtState* S, LcrtValue* args, int nargs) {
    LcrtValue st = lcrt_newtable(S);
    long long init = nargs > 2 ? (args[2].type == LCRT_INTEGER ? args[2].as.i : 1) : 1;
    size_t ls = args[0].as.s->len;
    size_t pos = posrelat(init, ls) - 1;
    lcrt_rawset(S, st, lcrt_integer(1), lcrt_integer((long long)pos));
    lcrt_rawset(S, st, lcrt_integer(2), lcrt_integer(-1));
    LcrtUpval* u0 = lcrt_upval_new(S, args[0]);
    LcrtUpval* u1 = lcrt_upval_new(S, args[1]);
    LcrtUpval* u2 = lcrt_upval_new(S, st);
    LcrtUpval* ups[3] = {u0, u1, u2};
    return lcrt_ret1(lcrt_closure(S, gmatch_iter, 3, ups));
}
