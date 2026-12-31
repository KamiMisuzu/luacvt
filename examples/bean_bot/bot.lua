-- 吃豆辅助：BFS 找最近豆子，返回第一步方向（与引擎无关，只依赖 game_* API）。

local DX = { N = 0, S = 0, E = 1, W = -1 }
local DY = { N = -1, S = 1, E = 0, W = 0 }
local ORDER = { "N", "E", "S", "W" }

local function key(x, y)
    return x .. "," .. y
end

function bot_choose_dir()
    local px, py = game_pac_x(), game_pac_y()
    local vis = {}
    vis[key(px, py)] = true
    local qx = { px }
    local qy = { py }
    local qd = { nil }
    local head, tail = 1, 1

    while head <= tail do
        local cx, cy = qx[head], qy[head]
        local first = qd[head]
        head = head + 1
        local i = 1
        while i <= #ORDER do
            local dir = ORDER[i]
            local nx = cx + DX[dir]
            local ny = cy + DY[dir]
            local k = key(nx, ny)
            if not vis[k] and not game_wall(nx, ny) then
                local step_dir = first or dir
                if game_bean(nx, ny) then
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
    return nil
end