-- 贪吃蛇（纯 Lua 参考，与 game_core.h / host 同步）

local MAP = {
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
}

local W = #MAP[1]
local H = #MAP
local MAX_LEN = 256

local sx, sy
local snake_len
local food_x, food_y
local over, eaten

local function map_at(x, y)
    local row = MAP[y]
    if not row then
        return "#"
    end
    return row:sub(x, x) or "#"
end

local function on_body(x, y, skip_tail)
    local end_i = snake_len - (skip_tail and 1 or 0)
    local i = 1
    while i <= end_i do
        if sx[i] == x and sy[i] == y then
            return true
        end
        i = i + 1
    end
    return false
end

local function spawn_food()
    local y = 1
    while y <= H do
        local x = 1
        while x <= W do
            if map_at(x, y) ~= "#" and not on_body(x, y, false) then
                food_x, food_y = x, y
                return
            end
            x = x + 1
        end
        y = y + 1
    end
    food_x, food_y = 0, 0
end

function game_reset()
    snake_len = 4
    sx = { 8, 7, 6, 5 }
    sy = { 8, 8, 8, 8 }
    over = false
    eaten = 0
    food_x, food_y = 12, 8
    if on_body(food_x, food_y, false) then
        spawn_food()
    end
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

function game_head_x()
    return sx[1]
end

function game_head_y()
    return sy[1]
end

function game_tail_x()
    return sx[snake_len]
end

function game_tail_y()
    return sy[snake_len]
end

function game_snake_len()
    return snake_len
end

function game_snake_x(i)
    return sx[i] or 0
end

function game_snake_y(i)
    return sy[i] or 0
end

function game_food_x()
    return food_x
end

function game_food_y()
    return food_y
end

function game_over()
    return over
end

function game_eaten()
    return eaten
end

function game_blocked(x, y)
    if game_wall(x, y) then
        return true
    end
    if x == game_tail_x() and y == game_tail_y() then
        return false
    end
    return on_body(x, y, false)
end

local DX = { N = 0, S = 0, E = 1, W = -1 }
local DY = { N = -1, S = 1, E = 0, W = 0 }

function game_step(dir)
    if over then
        return -1
    end
    local dx = DX[dir] or 0
    local dy = DY[dir] or 0
    local nx = sx[1] + dx
    local ny = sy[1] + dy
    if game_wall(nx, ny) or on_body(nx, ny, true) then
        over = true
        return -1
    end
    local ate = (nx == food_x and ny == food_y)
    if ate then
        if snake_len >= MAX_LEN then
            over = true
            return -1
        end
        snake_len = snake_len + 1
        local i = snake_len
        while i >= 2 do
            sx[i] = sx[i - 1]
            sy[i] = sy[i - 1]
            i = i - 1
        end
        sx[1], sy[1] = nx, ny
        eaten = eaten + 1
        spawn_food()
        return 1
    end
    local i = snake_len
    while i >= 2 do
        sx[i] = sx[i - 1]
        sy[i] = sy[i - 1]
        i = i - 1
    end
    sx[1], sy[1] = nx, ny
    return 0
end

function game_draw()
    local lines = {}
    local y = 1
    while y <= H do
        local row = ""
        local x = 1
        while x <= W do
            local ch = " "
            if map_at(x, y) == "#" then
                ch = "#"
            else
                local i = 1
                while i <= snake_len do
                    if sx[i] == x and sy[i] == y then
                        ch = (i == 1) and "@" or "o"
                        break
                    end
                    i = i + 1
                end
                if ch == " " and x == food_x and y == food_y then
                    ch = "*"
                end
            end
            row = row .. ch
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
    print("len=" .. snake_len .. " eaten=" .. eaten)
end