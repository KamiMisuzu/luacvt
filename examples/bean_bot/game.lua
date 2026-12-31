-- 迷你吃豆网格：纯 Lua 参考实现，与 host.c 中同名 API 行为一致。

local MAP = {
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
}

local H = #MAP
local W = #MAP[1]

local pac_x, pac_y
local beans = {}

local function map_at(x, y)
    local row = MAP[y]
    if not row then
        return "#"
    end
    local ch = row:sub(x, x)
    if ch == "" then
        return "#"
    end
    return ch
end

local function eat_at(x, y)
    if beans[y] and beans[y][x] then
        beans[y][x] = false
        return 1
    end
    return 0
end

function game_reset()
    pac_x, pac_y = 2, 2
    beans = {}
    local y = 1
    while y <= H do
        beans[y] = {}
        local x = 1
        while x <= W do
            beans[y][x] = map_at(x, y) == "."
            x = x + 1
        end
        y = y + 1
    end
    eat_at(pac_x, pac_y)
end

function game_width()
    return W
end

function game_height()
    return H
end

function game_wall(x, y)
    return map_at(x, y) == "#"
end

function game_bean(x, y)
    if game_wall(x, y) then
        return false
    end
    return beans[y] and beans[y][x] or false
end

function game_pac_x()
    return pac_x
end

function game_pac_y()
    return pac_y
end

function game_beans_left()
    local n = 0
    local y = 1
    while y <= H do
        local x = 1
        while x <= W do
            if beans[y][x] then
                n = n + 1
            end
            x = x + 1
        end
        y = y + 1
    end
    return n
end

local DX = { N = 0, S = 0, E = 1, W = -1 }
local DY = { N = -1, S = 1, E = 0, W = 0 }

function game_step(dir)
    local dx = DX[dir] or 0
    local dy = DY[dir] or 0
    local nx = pac_x + dx
    local ny = pac_y + dy
    if game_wall(nx, ny) then
        return -1
    end
    pac_x, pac_y = nx, ny
    return eat_at(pac_x, pac_y)
end

function game_draw()
    local lines = {}
    local y = 1
    while y <= H do
        local row = ""
        local x = 1
        while x <= W do
            if x == pac_x and y == pac_y then
                row = row .. "O"
            elseif game_wall(x, y) then
                row = row .. "#"
            elseif game_bean(x, y) then
                row = row .. "."
            else
                row = row .. " "
            end
            x = x + 1
        end
        lines[y] = row
        y = y + 1
    end
    if game_draw_hook then
        game_draw_hook(lines)
        return
    end
    os.execute("cls 2>nul")
    y = 1
    while y <= H do
        print(lines[y])
        y = y + 1
    end
    print("beans=" .. game_beans_left())
end