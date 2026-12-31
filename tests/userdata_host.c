#include "lcrt.h"

#include <stdlib.h>

static void box_gc(void* ptr) {
    free(ptr);
}

static LcrtRet host_box(LcrtState* S, LcrtValue* args, int nargs) {
    int* p = (int*)malloc(sizeof(int));
    *p = nargs > 0 && args[0].type == LCRT_INTEGER ? (int)args[0].as.i : 0;
    LcrtValue u = lcrt_newuserdata(S, p, sizeof(int));
    lcrt_userdata_set_gc(u, box_gc);
    return lcrt_ret1(u);
}

static LcrtRet host_unbox(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    if (nargs < 1 || args[0].type != LCRT_USERDATA) return lcrt_ret1(lcrt_nil());
    int* p = (int*)lcrt_userdata_ptr(args[0]);
    return lcrt_ret1(lcrt_integer(p ? *p : 0));
}

void lcrt_host_init(LcrtState* S) {
    lcrt_register(S, "host_box", host_box);
    lcrt_register(S, "host_unbox", host_unbox);
}
