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

#define CELL 32
#define BAR_H 36
#define TIMER_ID 1
#define TIMER_MS 120
#define WM_APP_STEP (WM_APP + 1)

static LcrtState* g_S;
static HWND g_hwnd;
static int g_steps;
static int g_running = 1;
static char g_status[160];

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

static void paint_board(HDC hdc) {
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    HBRUSH bg = CreateSolidBrush(RGB(12, 12, 28));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HBRUSH wall = CreateSolidBrush(RGB(36, 52, 150));
    HBRUSH floor = CreateSolidBrush(RGB(18, 18, 36));
    HBRUSH bean = CreateSolidBrush(RGB(255, 184, 72));
    HBRUSH pac = CreateSolidBrush(RGB(255, 232, 64));

    for (int y = 1; y <= GAME_H; ++y) {
        for (int x = 1; x <= GAME_W; ++x) {
            int left = (x - 1) * CELL;
            int top = (y - 1) * CELL;
            RECT cell = { left + 1, top + 1, left + CELL - 1, top + CELL - 1 };
            if (game_core_wall(x, y)) {
                FillRect(hdc, &cell, wall);
            } else {
                FillRect(hdc, &cell, floor);
                if (game_core_bean(x, y)) {
                    int cx = left + CELL / 2;
                    int cy = top + CELL / 2;
                    int r = CELL / 7;
                    HGDIOBJ prev = SelectObject(hdc, bean);
                    Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);
                    SelectObject(hdc, prev);
                }
            }
        }
    }

    {
        int px = game_core_pac_x();
        int py = game_core_pac_y();
        int left = (px - 1) * CELL;
        int top = (py - 1) * CELL;
        int pad = CELL / 6;
        HGDIOBJ prev = SelectObject(hdc, pac);
        Ellipse(hdc, left + pad, top + pad, left + CELL - pad, top + CELL - pad);
        SelectObject(hdc, prev);
    }

    DeleteObject(wall);
    DeleteObject(floor);
    DeleteObject(bean);
    DeleteObject(pac);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(210, 220, 255));
    TextOutA(hdc, 8, GAME_H * CELL + 10, g_status, (int)strlen(g_status));
}

static void update_status(const char* note) {
    snprintf(g_status, sizeof(g_status), "LuaCvt bean bot | steps=%d beans=%d | %s | Space pause  R reset  Esc quit",
             g_steps, game_core_beans_left(), note ? note : "");
}

static int call_bot_step(void) {
    LcrtValue fn = lcrt_getglobal(g_S, "bot_choose_dir");
    if (fn.type != LCRT_FUNCTION) {
        update_status("bot_choose_dir missing");
        return 0;
    }
    LcrtRet r = lcrt_call_ret0(g_S, fn);
    if (r.n < 1 || r.v[0].type == LCRT_NIL) {
        update_status(game_core_beans_left() == 0 ? "all beans eaten" : "bot stuck");
        return 0;
    }
    const char* dir = lcrt_tostring(g_S, r.v[0]);
    if (game_core_step(dir) < 0) {
        update_status("blocked");
        return 0;
    }
    g_steps++;
    return 1;
}

static void gui_reset(void) {
    game_core_reset();
    g_steps = 0;
    g_running = 1;
    update_status("AOT bot running");
    InvalidateRect(g_hwnd, NULL, FALSE);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            gui_reset();
            SetTimer(hwnd, TIMER_ID, TIMER_MS, NULL);
            return 0;
        case WM_TIMER:
            if (wp == TIMER_ID && g_running && game_core_beans_left() > 0) {
                if (!call_bot_step()) {
                    g_running = 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                DestroyWindow(hwnd);
            } else if (wp == VK_SPACE) {
                g_running = !g_running;
                update_status(g_running ? "running" : "paused");
                InvalidateRect(hwnd, NULL, FALSE);
            } else if (wp == 'R' || wp == 'r') {
                gui_reset();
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
    game_core_reset();
    g_steps = 0;

    HINSTANCE inst = GetModuleHandleA(NULL);
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "LuaCvtBeanBot";
    RegisterClassA(&wc);

    int cw = GAME_W * CELL;
    int ch = GAME_H * CELL + BAR_H;
    RECT wr = {0, 0, cw, ch};
    AdjustWindowRect(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    HWND hwnd = CreateWindowA(
        "LuaCvtBeanBot",
        "LuaCvt Bean Bot (Lua AOT)",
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
    lcrt_register(S, "game_bean", hg_bean);
    lcrt_register(S, "game_pac_x", hg_pac_x);
    lcrt_register(S, "game_pac_y", hg_pac_y);
    lcrt_register(S, "game_beans_left", hg_beans_left);
    lcrt_register(S, "game_step", hg_step);
    lcrt_register(S, "game_run_gui", hg_run_gui);
}