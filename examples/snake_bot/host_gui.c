#include "lcrt.h"

#include "game_core.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef _WIN32
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#endif

#include <stdio.h>
#include <string.h>

#define CELL 22
#define BAR_H 40
#define TIMER_ID 1
#define TIMER_MS 280

static LcrtState* g_S;
static HWND g_hwnd;
static int g_ticks;
static int g_running = 1;
static char g_status[192];

/* --- lcrt game API (same as host.c) --- */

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

static void fill_cell(HDC hdc, int x, int y, HBRUSH brush) {
    int left = (x - 1) * CELL;
    int top = (y - 1) * CELL;
    RECT cell = { left + 1, top + 1, left + CELL - 1, top + CELL - 1 };
    FillRect(hdc, &cell, brush);
}

static void paint_board(HDC hdc) {
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    HBRUSH bg = CreateSolidBrush(RGB(10, 14, 22));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HBRUSH wall = CreateSolidBrush(RGB(48, 64, 140));
    HBRUSH floor = CreateSolidBrush(RGB(16, 22, 34));
    HBRUSH body = CreateSolidBrush(RGB(64, 200, 96));
    HBRUSH head = CreateSolidBrush(RGB(140, 255, 120));
    HBRUSH food = CreateSolidBrush(RGB(255, 72, 72));

    int y, x;
    for (y = 1; y <= SNAKE_H; ++y) {
        for (x = 1; x <= SNAKE_W; ++x) {
            fill_cell(hdc, x, y, snake_core_wall(x, y) ? wall : floor);
        }
    }

    if (snake_core_food_x() > 0) {
        int fx = snake_core_food_x();
        int fy = snake_core_food_y();
        int cx = (fx - 1) * CELL + CELL / 2;
        int cy = (fy - 1) * CELL + CELL / 2;
        int r = CELL / 4;
        HGDIOBJ p = SelectObject(hdc, food);
        Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);
        SelectObject(hdc, p);
    }

    {
        int i, len = snake_core_len();
        for (i = 1; i <= len; ++i) {
            int sx = snake_core_seg_x(i);
            int sy = snake_core_seg_y(i);
            int pad = (i == 1) ? 2 : 4;
            int left = (sx - 1) * CELL + pad;
            int top = (sy - 1) * CELL + pad;
            int right = sx * CELL - pad;
            int bottom = sy * CELL - pad;
            HGDIOBJ p = SelectObject(hdc, (i == 1) ? head : body);
            RoundRect(hdc, left, top, right, bottom, 6, 6);
            SelectObject(hdc, p);
        }
    }

    DeleteObject(wall);
    DeleteObject(floor);
    DeleteObject(body);
    DeleteObject(head);
    DeleteObject(food);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(200, 220, 255));
    TextOutA(hdc, 8, SNAKE_H * CELL + 12, g_status, (int)strlen(g_status));
}

static void update_status(const char* note) {
    snprintf(g_status, sizeof(g_status),
             "Snake Lua AOT | len=%d eaten=%d tick=%d | %s | Space pause  R reset  +/- speed  Esc quit",
             snake_core_len(), snake_core_eaten(), g_ticks, note ? note : "");
}

static int call_bot_step(void) {
    if (snake_core_over()) return 0;
    LcrtValue fn = lcrt_getglobal(g_S, "bot_choose_dir");
    if (fn.type != LCRT_FUNCTION) {
        update_status("bot missing");
        return 0;
    }
    LcrtRet r = lcrt_call_ret0(g_S, fn);
    if (r.n < 1 || r.v[0].type == LCRT_NIL) {
        update_status("no move");
        return 0;
    }
    const char* dir = lcrt_tostring(g_S, r.v[0]);
    if (snake_core_step(dir) < 0) {
        update_status("game over");
        return 0;
    }
    g_ticks++;
    return 1;
}

static UINT g_timer_ms = TIMER_MS;

static void gui_reset(void) {
    snake_core_reset();
    g_ticks = 0;
    g_running = 1;
    g_timer_ms = TIMER_MS;
    KillTimer(g_hwnd, TIMER_ID);
    SetTimer(g_hwnd, TIMER_ID, g_timer_ms, NULL);
    update_status("running");
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            gui_reset();
            return 0;
        case WM_TIMER:
            if (wp == TIMER_ID && g_running && !snake_core_over()) {
                call_bot_step();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) DestroyWindow(hwnd);
            else if (wp == VK_SPACE) {
                g_running = !g_running;
                update_status(g_running ? "running" : "paused");
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (wp == 'R' || wp == 'r') gui_reset();
            else if (wp == VK_OEM_PLUS || wp == VK_ADD) {
                if (g_timer_ms > 80) g_timer_ms -= 40;
                KillTimer(hwnd, TIMER_ID);
                SetTimer(hwnd, TIMER_ID, g_timer_ms, NULL);
                update_status("faster");
            } else if (wp == VK_OEM_MINUS || wp == VK_SUBTRACT) {
                if (g_timer_ms < 800) g_timer_ms += 40;
                KillTimer(hwnd, TIMER_ID);
                SetTimer(hwnd, TIMER_ID, g_timer_ms, NULL);
                update_status("slower");
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            paint_board(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd, TIMER_ID);
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static LcrtRet hg_run_gui(LcrtState* S, LcrtValue* args, int nargs) {
    (void)args;
    (void)nargs;
    g_S = S;
    snake_core_reset();
    g_ticks = 0;

    HINSTANCE inst = GetModuleHandleA(NULL);
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "LuaCvtSnakeBot";
    RegisterClassA(&wc);

    int cw = SNAKE_W * CELL;
    int ch = SNAKE_H * CELL + BAR_H;
    RECT wr = {0, 0, cw, ch};
    AdjustWindowRect(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    HWND hwnd = CreateWindowA(
        "LuaCvtSnakeBot", "LuaCvt Snake Bot (Lua AOT)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, inst, NULL);
    if (!hwnd) {
        lcrt_error(S, "CreateWindow failed");
        return lcrt_ret0();
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    return lcrt_ret0();
}

void lcrt_host_init(LcrtState* S) {
    g_S = S;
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
    lcrt_register(S, "game_run_gui", hg_run_gui);
}