#pragma once

#include <string.h>

#define GAME_H 11
#define GAME_W 15

static const char* const GAME_MAP[GAME_H] = {
    "###############",
    "#.............#",
    "#.###.###.###.#",
    "#.#.....#.....#",
    "#.#.###.#.###.#",
    "#.....#...#...#",
    "###.#.###.#.###",
    "#...#.....#...#",
    "#.#########.#.#",
    "#...........#.#",
    "###############",
};

static int g_pac_x;
static int g_pac_y;
static unsigned char g_beans[GAME_H][GAME_W];

static inline char game_core_map_at(int x, int y) {
    if (y < 1 || y > GAME_H || x < 1 || x > GAME_W) return '#';
    return GAME_MAP[y - 1][x - 1];
}

static inline int game_core_eat_at(int x, int y) {
    if (x < 1 || x > GAME_W || y < 1 || y > GAME_H) return 0;
    if (g_beans[y - 1][x - 1]) {
        g_beans[y - 1][x - 1] = 0;
        return 1;
    }
    return 0;
}

static inline void game_core_reset(void) {
    g_pac_x = 2;
    g_pac_y = 2;
    for (int y = 0; y < GAME_H; ++y) {
        for (int x = 0; x < GAME_W; ++x) {
            g_beans[y][x] = (GAME_MAP[y][x] == '.') ? 1 : 0;
        }
    }
    game_core_eat_at(g_pac_x, g_pac_y);
}

static inline int game_core_width(void) { return GAME_W; }
static inline int game_core_height(void) { return GAME_H; }

static inline int game_core_wall(int x, int y) {
    return game_core_map_at(x, y) == '#';
}

static inline int game_core_bean(int x, int y) {
    if (game_core_map_at(x, y) == '#') return 0;
    if (x < 1 || x > GAME_W || y < 1 || y > GAME_H) return 0;
    return g_beans[y - 1][x - 1] != 0;
}

static inline int game_core_pac_x(void) { return g_pac_x; }
static inline int game_core_pac_y(void) { return g_pac_y; }

static inline int game_core_beans_left(void) {
    int n = 0;
    for (int y = 0; y < GAME_H; ++y) {
        for (int x = 0; x < GAME_W; ++x) {
            if (g_beans[y][x]) ++n;
        }
    }
    return n;
}

static inline int game_core_step(const char* dir) {
    int dx = 0, dy = 0;
    if (strcmp(dir, "N") == 0) dy = -1;
    else if (strcmp(dir, "S") == 0) dy = 1;
    else if (strcmp(dir, "E") == 0) dx = 1;
    else if (strcmp(dir, "W") == 0) dx = -1;
    int nx = g_pac_x + dx;
    int ny = g_pac_y + dy;
    if (game_core_map_at(nx, ny) == '#') return -1;
    g_pac_x = nx;
    g_pac_y = ny;
    return game_core_eat_at(g_pac_x, g_pac_y);
}