#include "lcrt.h"

#include "game_core.h"

static LcrtRet hg_reset(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    snake_core_reset();
    return lcrt_ret0();
}

static LcrtRet hg_width(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    (void)S;
    return lcrt_ret1(lcrt_integer(snake_core_width()));
}

static LcrtRet hg_height(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    (void)S;
    return lcrt_ret1(lcrt_integer(snake_core_height()));
}

static LcrtRet hg_wall(LcrtState* S, LcrtValue* args, int nargs) {
    int x = nargs > 0 && args[0].type == LCRT_INTEGER ? (int)args[0].as.i : 0;
    int y = nargs > 1 && args[1].type == LCRT_INTEGER ? (int)args[1].as.i : 0;
    (void)S;
    return lcrt_ret1(lcrt_bool(snake_core_wall(x, y)));
}

static LcrtRet hg_head_x(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_head_x()));
}

static LcrtRet hg_head_y(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_head_y()));
}

static LcrtRet hg_tail_x(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_tail_x()));
}

static LcrtRet hg_tail_y(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_tail_y()));
}

static LcrtRet hg_snake_len(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_len()));
}

static LcrtRet hg_snake_x(LcrtState* S, LcrtValue* args, int nargs) {
    int i = nargs > 0 && args[0].type == LCRT_INTEGER ? (int)args[0].as.i : 0;
    (void)S;
    return lcrt_ret1(lcrt_integer(snake_core_seg_x(i)));
}

static LcrtRet hg_snake_y(LcrtState* S, LcrtValue* args, int nargs) {
    int i = nargs > 0 && args[0].type == LCRT_INTEGER ? (int)args[0].as.i : 0;
    (void)S;
    return lcrt_ret1(lcrt_integer(snake_core_seg_y(i)));
}

static LcrtRet hg_food_x(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_food_x()));
}

static LcrtRet hg_food_y(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_food_y()));
}

static LcrtRet hg_over(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_bool(snake_core_over()));
}

static LcrtRet hg_eaten(LcrtState* S, LcrtValue* args, int nargs) {
    (void)S;
    (void)args;
    (void)nargs;
    return lcrt_ret1(lcrt_integer(snake_core_eaten()));
}

static LcrtRet hg_blocked(LcrtState* S, LcrtValue* args, int nargs) {
    int x = nargs > 0 && args[0].type == LCRT_INTEGER ? (int)args[0].as.i : 0;
    int y = nargs > 1 && args[1].type == LCRT_INTEGER ? (int)args[1].as.i : 0;
    (void)S;
    return lcrt_ret1(lcrt_bool(snake_core_blocked(x, y)));
}

static LcrtRet hg_step(LcrtState* S, LcrtValue* args, int nargs) {
    const char* dir = nargs > 0 ? lcrt_tostring(S, args[0]) : "";
    return lcrt_ret1(lcrt_integer(snake_core_step(dir)));
}

void lcrt_host_init(LcrtState* S) {
    lcrt_register(S, "game_reset", hg_reset);
    lcrt_register(S, "game_width", hg_width);
    lcrt_register(S, "game_height", hg_height);
    lcrt_register(S, "game_wall", hg_wall);
    lcrt_register(S, "game_head_x", hg_head_x);
    lcrt_register(S, "game_head_y", hg_head_y);
    lcrt_register(S, "game_tail_x", hg_tail_x);
    lcrt_register(S, "game_tail_y", hg_tail_y);
    lcrt_register(S, "game_snake_len", hg_snake_len);
    lcrt_register(S, "game_snake_x", hg_snake_x);
    lcrt_register(S, "game_snake_y", hg_snake_y);
    lcrt_register(S, "game_food_x", hg_food_x);
    lcrt_register(S, "game_food_y", hg_food_y);
    lcrt_register(S, "game_over", hg_over);
    lcrt_register(S, "game_eaten", hg_eaten);
    lcrt_register(S, "game_blocked", hg_blocked);
    lcrt_register(S, "game_step", hg_step);
}