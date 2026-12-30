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
    int narray;
    LcrtPair** buckets;
    int nbuckets;
    int nentries;
    LcrtTable* meta;
    unsigned char marked;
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
