#pragma once

#include "lcrt.h"

#ifdef _WIN32
#include <windows.h>
#endif

typedef struct LcrtPair {
    LcrtValue key;
    LcrtValue value;
    struct LcrtPair* next;
} LcrtPair;

struct LcrtString {
    char* data;
    size_t len;
    size_t cap;
    unsigned char marked;
    unsigned char unique;
    LcrtString* next;
};

struct LcrtTable {
    LcrtValue* array;
    long long* iarray;
    double* farray;
    LcrtString** sarray;
    int narray;
    int acap;
    LcrtPair** buckets;
    int nbuckets;
    int nentries;
    LcrtTable* meta;
    unsigned char marked;
    unsigned char akind;
    LcrtTable* next;
};

struct LcrtClosure {
    LcrtCFunc f;
    LcrtValue env;
    int nup;
    LcrtUpval** up;
    unsigned char marked;
    LcrtClosure* next;
};

struct LcrtUserdata {
    void* ptr;
    size_t size;
    LcrtTable* meta;
    void (*gc)(void* ptr);
    LcrtValue* uv;
    int nuv;
    unsigned char marked;
    unsigned char light;
    LcrtUserdata* next;
};

struct LcrtThread {
    LcrtState* S;
    LcrtCFunc body;
    LcrtClosure* closure;
    int status;
    LcrtRet yield;
    LcrtValue* resume_args;
    int resume_nargs;
#ifdef _WIN32
    LPVOID fiber;
    LPVOID caller;
#endif
    unsigned char marked;
    LcrtThread* next;
};

LcrtRet lcrt_str_find_aux(LcrtState* S, LcrtValue* args, int nargs, int find);
LcrtRet lcrt_str_gsub(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_str_gmatch(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_str_pack(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_str_unpack(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_str_packsize(LcrtState* S, LcrtValue* args, int nargs);
LcrtValue lcrt_eval_load(LcrtState* S, const char* source, const char* name);
LcrtRet lcrt_call_luaopen(LcrtState* S, void* openf, LcrtValue* args, int nargs);
void lcrt_install_official_libs(LcrtState* S);
LcrtRet lcrt_tab_insert(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_tab_remove(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_tab_concat(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_tab_unpack(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_tab_pack(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_tab_move(LcrtState* S, LcrtValue* args, int nargs);
LcrtRet lcrt_tab_sort(LcrtState* S, LcrtValue* args, int nargs);
