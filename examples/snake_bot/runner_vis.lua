dofile("bot.lua")

local function delay(sec)
    local t = os.clock()
    while os.clock() - t < sec do
    end
end

local function run_demo(tag)
    game_reset()
    game_draw()
    print(tag .. " (ASCII)")
    local steps = 0
    while not game_over() do
        if game_food_x() == 0 and game_food_y() == 0 then
            break
        end
        local dir = bot_choose_dir()
        if not dir then
            break
        end
        if game_step(dir) < 0 then
            break
        end
        steps = steps + 1
        game_draw()
        delay(0.14)
    end
    print("done steps=" .. steps)
end

run_demo("snake_bot")