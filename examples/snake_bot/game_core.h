#pragma once

#include <string.h>

#define SNAKE_W 25
#define SNAKE_H 16
#define SNAKE_MAX 256

static const char* const SNAKE_MAP[SNAKE_H] = {
    "#########################",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#.......................#",
    "#########################",
};

static int g_sx[SNAKE_MAX];
static int g_sy[SNAKE_MAX];
static int g_snake_len;
static int g_food_x, g_food_y;
static int g_over;
static int g_eaten;

static inline char snake_map_at(int x, int y) {
    if (y < 1 || y > SNAKE_H || x < 1 || x > SNAKE_W) return '#';
    return SNAKE_MAP[y - 1][x - 1];
}

static inline int snake_on_body(int x, int y, int skip_tail) {
    int end = g_snake_len - (skip_tail ? 1 : 0);
    for (int i = 0; i < end; ++i) {
        if (g_sx[i] == x && g_sy[i] == y) return 1;
    }
    return 0;
}

static inline void snake_spawn_food(void) {
    for (int y = 1; y <= SNAKE_H; ++y) {
        for (int x = 1; x <= SNAKE_W; ++x) {
            if (snake_map_at(x, y) == '#' || snake_on_body(x, y, 0)) continue;
            g_food_x = x;
            g_food_y = y;
            return;
        }
    }
    g_food_x = 0;
    g_food_y = 0;
}

static inline void snake_core_reset(void) {
    g_snake_len = 4;
    g_sx[0] = 8;
    g_sy[0] = 8;
    g_sx[1] = 7;
    g_sy[1] = 8;
    g_sx[2] = 6;
    g_sy[2] = 8;
    g_sx[3] = 5;
    g_sy[3] = 8;
    g_over = 0;
    g_eaten = 0;
    g_food_x = 12;
    g_food_y = 8;
    if (snake_on_body(g_food_x, g_food_y, 0)) snake_spawn_food();
}

static inline int snake_core_width(void) { return SNAKE_W; }
static inline int snake_core_height(void) { return SNAKE_H; }
static inline int snake_core_wall(int x, int y) { return snake_map_at(x, y) == '#'; }
static inline int snake_core_len(void) { return g_snake_len; }
static inline int snake_core_head_x(void) { return g_sx[0]; }
static inline int snake_core_head_y(void) { return g_sy[0]; }
static inline int snake_core_tail_x(void) { return g_sx[g_snake_len - 1]; }
static inline int snake_core_tail_y(void) { return g_sy[g_snake_len - 1]; }
static inline int snake_core_seg_x(int i) { return (i >= 1 && i <= g_snake_len) ? g_sx[i - 1] : 0; }
static inline int snake_core_seg_y(int i) { return (i >= 1 && i <= g_snake_len) ? g_sy[i - 1] : 0; }
static inline int snake_core_food_x(void) { return g_food_x; }
static inline int snake_core_food_y(void) { return g_food_y; }
static inline int snake_core_over(void) { return g_over; }
static inline int snake_core_eaten(void) { return g_eaten; }

static inline int snake_core_blocked(int x, int y) {
    if (snake_core_wall(x, y)) return 1;
    if (x == snake_core_tail_x() && y == snake_core_tail_y()) return 0;
    return snake_on_body(x, y, 0);
}

static inline int snake_core_step(const char* dir) {
    if (g_over) return -1;
    int dx = 0, dy = 0;
    if (strcmp(dir, "N") == 0) dy = -1;
    else if (strcmp(dir, "S") == 0) dy = 1;
    else if (strcmp(dir, "E") == 0) dx = 1;
    else if (strcmp(dir, "W") == 0) dx = -1;
    int nx = g_sx[0] + dx;
    int ny = g_sy[0] + dy;
    if (snake_core_wall(nx, ny) || snake_on_body(nx, ny, 1)) {
        g_over = 1;
        return -1;
    }
    int ate = (nx == g_food_x && ny == g_food_y);
    if (ate) {
        if (g_snake_len >= SNAKE_MAX) {
            g_over = 1;
            return -1;
        }
        for (int i = g_snake_len; i >= 1; --i) {
            g_sx[i] = g_sx[i - 1];
            g_sy[i] = g_sy[i - 1];
        }
        g_sx[0] = nx;
        g_sy[0] = ny;
        g_snake_len++;
        g_eaten++;
        snake_spawn_food();
        return 1;
    }
    for (int i = g_snake_len - 1; i >= 1; --i) {
        g_sx[i] = g_sx[i - 1];
        g_sy[i] = g_sy[i - 1];
    }
    g_sx[0] = nx;
    g_sy[0] = ny;
    return 0;
}