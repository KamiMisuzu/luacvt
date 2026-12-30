#include "lcrt_internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct PackBuf {
    char* data;
    size_t n;
    size_t cap;
} PackBuf;

static void pb_add(PackBuf* b, const void* p, size_t n) {
    if (b->n + n > b->cap) {
        b->cap = (b->n + n + 16) * 2;
        b->data = (char*)realloc(b->data, b->cap);
    }
    memcpy(b->data + b->n, p, n);
    b->n += n;
}

static int little_endian(void) {
    unsigned x = 1;
    return *(unsigned char*)&x;
}

static void put_int(PackBuf* b, unsigned long long v, int size, int le) {
    unsigned char out[16];
    for (int i = 0; i < size; ++i) {
        int idx = le ? i : size - 1 - i;
        out[idx] = (unsigned char)(v & 0xff);
        v >>= 8;
    }
    pb_add(b, out, (size_t)size);
}

static unsigned long long get_int(const unsigned char* p, int size, int le) {
    unsigned long long v = 0;
    for (int i = 0; i < size; ++i) {
        int idx = le ? i : size - 1 - i;
        v |= ((unsigned long long)p[idx]) << (8 * i);
    }
    return v;
}

static int read_opt_size(const char** fmt) {
    int n = 0, any = 0;
    while (**fmt >= '0' && **fmt <= '9') {
        n = n * 10 + (*(*fmt)++ - '0');
        any = 1;
    }
    return any ? n : -1;
}

static int native_size(char c) {
    switch (c) {
        case 'b': case 'B': return 1;
        case 'h': case 'H': return (int)sizeof(short);
        case 'i': case 'I': return (int)sizeof(int);
        case 'l': case 'L': return (int)sizeof(long);
        case 'j': case 'J': case 'T': return (int)sizeof(size_t);
        case 'f': return (int)sizeof(float);
        case 'd': case 'n': return (int)sizeof(double);
        default: return 0;
    }
}

static void skip_space(const char** fmt) {
    while (**fmt == ' ') (*fmt)++;
}

LcrtRet lcrt_str_pack(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_STRING) lcrt_error(S, "pack format expected");
    const char* fmt = args[0].as.s->data;
    PackBuf b = {0};
    int le = little_endian();
    int ai = 1;
    while (*fmt) {
        skip_space(&fmt);
        if (!*fmt) break;
        if (*fmt == '<' ) { le = 1; fmt++; continue; }
        if (*fmt == '>' ) { le = 0; fmt++; continue; }
        if (*fmt == '=' ) { le = little_endian(); fmt++; continue; }
        static int maxalign = 1;
        if (*fmt == '!') {
            fmt++;
            int n = read_opt_size(&fmt);
            maxalign = n > 0 ? n : (int)sizeof(void*);
            continue;
        }
        char c = *fmt++;
        int sz = read_opt_size(&fmt);
        int align = native_size(c);
        if (align > maxalign) align = maxalign;
        if (align > 1 && c != 'c' && c != 's' && c != 'z' && c != 'x' && c != 'X') {
            while (b.n % (size_t)align) { unsigned char z = 0; pb_add(&b, &z, 1); }
        }
        if (c == 'x') { unsigned char z = 0; pb_add(&b, &z, 1); continue; }
        if (c == 'X') { continue; }
        if (ai >= nargs && c != 'x') lcrt_error(S, "pack argument missing");
        if (c == 'c') {
            if (sz < 0) lcrt_error(S, "missing size for format 'c'");
            const char* s = args[ai].type == LCRT_STRING ? args[ai].as.s->data : lcrt_tostring(S, args[ai]);
            size_t n = args[ai].type == LCRT_STRING ? args[ai].as.s->len : strlen(s);
            if ((int)n > sz) lcrt_error(S, "string longer than given size");
            pb_add(&b, s, n);
            for (int i = (int)n; i < sz; ++i) { unsigned char z = 0; pb_add(&b, &z, 1); }
            ai++;
            continue;
        }
        if (c == 'z') {
            const char* s = args[ai].type == LCRT_STRING ? args[ai].as.s->data : lcrt_tostring(S, args[ai]);
            size_t n = args[ai].type == LCRT_STRING ? args[ai].as.s->len : strlen(s);
            pb_add(&b, s, n);
            unsigned char z = 0;
            pb_add(&b, &z, 1);
            ai++;
            continue;
        }
        if (c == 's') {
            int ls = sz < 0 ? (int)sizeof(size_t) : sz;
            const char* s = args[ai].type == LCRT_STRING ? args[ai].as.s->data : lcrt_tostring(S, args[ai]);
            size_t n = args[ai].type == LCRT_STRING ? args[ai].as.s->len : strlen(s);
            put_int(&b, n, ls, le);
            pb_add(&b, s, n);
            ai++;
            continue;
        }
        if (c == 'f' || c == 'd' || c == 'n') {
            double x = args[ai].type == LCRT_FLOAT ? args[ai].as.n :
                       args[ai].type == LCRT_INTEGER ? (double)args[ai].as.i : 0;
            if (c == 'f') { float f = (float)x; pb_add(&b, &f, sizeof(f)); }
            else { pb_add(&b, &x, sizeof(x)); }
            ai++;
            continue;
        }
        int nsize = sz > 0 ? sz : native_size(c);
        if (nsize <= 0) lcrt_error(S, "invalid pack format");
        long long v = args[ai].type == LCRT_INTEGER ? args[ai].as.i :
                      args[ai].type == LCRT_FLOAT ? (long long)args[ai].as.n : 0;
        put_int(&b, (unsigned long long)v, nsize, le);
        ai++;
    }
    LcrtValue s = lcrt_string_n(S, b.data ? b.data : "", b.n);
    free(b.data);
    return lcrt_ret1(s);
}

LcrtRet lcrt_str_packsize(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 1 || args[0].type != LCRT_STRING) lcrt_error(S, "pack format expected");
    const char* fmt = args[0].as.s->data;
    long long n = 0;
    int maxalign = 1;
    while (*fmt) {
        skip_space(&fmt);
        if (!*fmt) break;
        if (*fmt == '<' || *fmt == '>' || *fmt == '=') { fmt++; continue; }
        if (*fmt == '!') {
            fmt++;
            int a = read_opt_size(&fmt);
            maxalign = a > 0 ? a : (int)sizeof(void*);
            continue;
        }
        char c = *fmt++;
        int sz = read_opt_size(&fmt);
        int align = native_size(c);
        if (align > maxalign) align = maxalign;
        if (align > 1 && c != 'c' && c != 's' && c != 'z' && c != 'x' && c != 'X') {
            while (n % align) n++;
        }
        if (c == 'x') { n += 1; continue; }
        if (c == 'X') continue;
        if (c == 's' || c == 'z') lcrt_error(S, "variable-length format");
        if (c == 'c') {
            if (sz < 0) lcrt_error(S, "missing size for format 'c'");
            n += sz;
            continue;
        }
        int nsize = sz > 0 ? sz : native_size(c);
        if (nsize <= 0) lcrt_error(S, "invalid pack format");
        n += nsize;
    }
    return lcrt_ret1(lcrt_integer(n));
}

LcrtRet lcrt_str_unpack(LcrtState* S, LcrtValue* args, int nargs) {
    if (nargs < 2 || args[0].type != LCRT_STRING || args[1].type != LCRT_STRING) {
        lcrt_error(S, "unpack format and data expected");
    }
    const char* fmt = args[0].as.s->data;
    const unsigned char* data = (const unsigned char*)args[1].as.s->data;
    size_t len = args[1].as.s->len;
    long long pos = nargs > 2 ? (args[2].type == LCRT_INTEGER ? args[2].as.i : 1) : 1;
    if (pos < 0) pos = (long long)len + pos + 1;
    if (pos < 1) pos = 1;
    size_t off = (size_t)pos - 1;
    int le = little_endian();
    int maxalign = 1;
    LcrtRet r = lcrt_ret0();
    while (*fmt) {
        skip_space(&fmt);
        if (!*fmt) break;
        if (*fmt == '<') { le = 1; fmt++; continue; }
        if (*fmt == '>') { le = 0; fmt++; continue; }
        if (*fmt == '=') { le = little_endian(); fmt++; continue; }
        if (*fmt == '!') {
            fmt++;
            int a = read_opt_size(&fmt);
            maxalign = a > 0 ? a : (int)sizeof(void*);
            continue;
        }
        char c = *fmt++;
        int sz = read_opt_size(&fmt);
        int align = native_size(c);
        if (align > maxalign) align = maxalign;
        if (align > 1 && c != 'c' && c != 's' && c != 'z' && c != 'x' && c != 'X') {
            while (off % (size_t)align) off++;
        }
        if (c == 'x') { off += 1; continue; }
        if (c == 'X') continue;
        if (r.n >= LCRT_MAXRET - 1) break;
        if (c == 'z') {
            size_t n = 0;
            while (off + n < len && data[off + n] != 0) n++;
            r.v[r.n++] = lcrt_string_n(S, (const char*)data + off, n);
            off += n + (off + n < len ? 1 : 0);
            continue;
        }
        if (c == 's') {
            int ls = sz < 0 ? (int)sizeof(size_t) : sz;
            if (off + (size_t)ls > len) lcrt_error(S, "data string too short");
            size_t n = (size_t)get_int(data + off, ls, le);
            off += (size_t)ls;
            if (off + n > len) lcrt_error(S, "data string too short");
            r.v[r.n++] = lcrt_string_n(S, (const char*)data + off, n);
            off += n;
            continue;
        }
        if (c == 'c') {
            if (sz < 0) lcrt_error(S, "missing size for format 'c'");
            if (off + (size_t)sz > len) lcrt_error(S, "data string too short");
            r.v[r.n++] = lcrt_string_n(S, (const char*)data + off, (size_t)sz);
            off += (size_t)sz;
            continue;
        }
        if (c == 'f') {
            if (off + sizeof(float) > len) lcrt_error(S, "data string too short");
            float f;
            memcpy(&f, data + off, sizeof(f));
            r.v[r.n++] = lcrt_float(f);
            off += sizeof(f);
            continue;
        }
        if (c == 'd' || c == 'n') {
            if (off + sizeof(double) > len) lcrt_error(S, "data string too short");
            double x;
            memcpy(&x, data + off, sizeof(x));
            r.v[r.n++] = lcrt_float(x);
            off += sizeof(x);
            continue;
        }
        int nsize = sz > 0 ? sz : native_size(c);
        if (nsize <= 0) lcrt_error(S, "invalid pack format");
        if (off + (size_t)nsize > len) lcrt_error(S, "data string too short");
        unsigned long long v = get_int(data + off, nsize, le);
        long long sv = (long long)v;
        if ((c == 'b' || c == 'h' || c == 'i' || c == 'l' || c == 'j') && nsize < 8) {
            unsigned long long sign = 1ULL << (nsize * 8 - 1);
            if (v & sign) sv = (long long)(v | (~0ULL << (nsize * 8)));
        }
        r.v[r.n++] = lcrt_integer(sv);
        off += (size_t)nsize;
    }
    r.v[r.n++] = lcrt_integer((long long)off + 1);
    return r;
}
