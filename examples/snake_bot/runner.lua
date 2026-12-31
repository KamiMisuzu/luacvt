dofile("bot.lua")

local function run_demo(tag)
    game_reset()
    print(tag)
    print("map " .. game_width() .. "x" .. game_height() .. " len=" .. game_snake_len())
    local steps = 0
    while not game_over() do
        local fx, fy = game_food_x(), game_food_y()
        if fx == 0 and fy == 0 then
            print("board full eaten=" .. game_eaten())
            break
        end
        local dir = bot_choose_dir()
        if not dir then
            print("stuck at step " .. steps)
            break
        end
        local hx, hy = game_head_x(), game_head_y()
        local rc = game_step(dir)
        if rc < 0 then
            print(string.format("%03d %s from(%d,%d) DEAD len=%d", steps + 1, dir, hx, hy, game_snake_len()))
            break
        end
        steps = steps + 1
        print(string.format(
            "%03d %s from(%d,%d) ate=%d len=%d eaten=%d",
            steps, dir, hx, hy, rc, game_snake_len(), game_eaten()
        ))
    end
    print("done steps=" .. steps .. " eaten=" .. game_eaten() .. " over=" .. tostring(game_over()))
end

run_demo("snake_bot")