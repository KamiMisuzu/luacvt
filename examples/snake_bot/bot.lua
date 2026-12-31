-- 贪吃蛇辅助：BFS 朝食物走一步（仅用 game_* API，可 LuaCvt AOT）

local DX = { N = 0, S = 0, E = 1, W = -1 }
local DY = { N = -1, S = 1, E = 0, W = 0 }
local ORDER = { "E", "W", "N", "S" }

local function key(x, y)
    return x .. "," .. y
end

function bot_choose_dir()
    if game_over() then
        return nil
    end
    local hx, hy = game_head_x(), game_head_y()
    local fx, fy = game_food_x(), game_food_y()
    if fx == 0 and fy == 0 then
        return nil
    end
    local vis = {}
    vis[key(hx, hy)] = true
    local qx = { hx }
    local qy = { hy }
    local qd = { nil }
    local head, tail = 1, 1

    while head <= tail do
        local cx, cy = qx[head], qy[head]
        local first = qd[head]
        head = head + 1
        if cx == fx and cy == fy and first then
            return first
        end
        local i = 1
        while i <= #ORDER do
            local dir = ORDER[i]
            local nx = cx + DX[dir]
            local ny = cy + DY[dir]
            local k = key(nx, ny)
            if not vis[k] and not game_blocked(nx, ny) then
                local step_dir = first or dir
                if nx == fx and ny == fy then
                    return step_dir
                end
                vis[k] = true
                tail = tail + 1
                qx[tail] = nx
                qy[tail] = ny
                qd[tail] = step_dir
            end
            i = i + 1
        end
    end

    local j = 1
    while j <= #ORDER do
        local dir = ORDER[j]
        local nx = hx + DX[dir]
        local ny = hy + DY[dir]
        if not game_blocked(nx, ny) then
            return dir
        end
        j = j + 1
    end
    return nil
end