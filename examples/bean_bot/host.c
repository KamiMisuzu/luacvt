#include "lcrt.h"

#include "game_core.h"

static LcrtRet hg_reset(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    game_core_reset();
    return lcrt_ret0();
}

static LcrtRet hg_width(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    (void)S;
    return lcrt_ret1(lcrt_integer(game_core_width()));
}

static LcrtRet hg_height(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    (void)S;
    return lcrt_ret1(lcrt_integer(game_core_height()));
}

static LcrtRet hg_wall(LcrtState* S, LcrtValue* args, int nargs) {
    int x = nargs > 0 && args[0].type == LCRT_INTEGER ? (int)args[0].as.i : 0;
    int y = nargs > 1 && args[1].type == LCRT_INTEGER ? (int)args[1].as.i : 0;
    (void)S;
    return lcrt_ret1(lcrt_bool(game_core_wall(x, y)));
}

static LcrtRet hg_bean(LcrtState* S, LcrtValue* args, int nargs) {
    int x = nargs > 0 && args[0].type == LCRT_INTEGER ? (int)args[0].as.i : 0;
    int y = nargs > 1 && args[1].type == LCRT_INTEGER ? (int)args[1].as.i : 0;
    (void)S;
    return lcrt_ret1(lcrt_bool(game_core_bean(x, y)));
}

static LcrtRet hg_pac_x(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(game_core_pac_x()));
}

static LcrtRet hg_pac_y(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(game_core_pac_y()));
}

static LcrtRet hg_beans_left(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(game_core_beans_left()));
}

static LcrtRet hg_step(LcrtState* S, LcrtValue* args, int nargs) {
    const char* dir = nargs > 0 ? lcrt_tostring(S, args[0]) : "";
    return lcrt_ret1(lcrt_integer(game_core_step(dir)));
}

void lcrt_host_init(LcrtState* S) {
    lcrt_register(S, "game_reset", hg_reset);
    lcrt_register(S, "game_width", hg_width);
    lcrt_register(S, "game_height", hg_height);
    lcrt_register(S, "game_wall", hg_wall);
    lcrt_register(S, "game_bean", hg_bean);
    lcrt_register(S, "game_pac_x", hg_pac_x);
    lcrt_register(S, "game_pac_y", hg_pac_y);
    lcrt_register(S, "game_beans_left", hg_beans_left);
    lcrt_register(S, "game_step", hg_step);
}