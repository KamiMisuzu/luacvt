dofile("bot.lua")

local function delay(sec)
    local t = os.clock()
    while os.clock() - t < sec do
    end
end

local function run_demo(tag)
    game_reset()
    game_draw()
    print(tag .. " (ASCII) — beans=" .. game_beans_left())
    local steps = 0
    while game_beans_left() > 0 do
        local dir = bot_choose_dir()
        if not dir then
            print("stuck left=" .. game_beans_left())
            break
        end
        local ate = game_step(dir)
        if ate < 0 then
            break
        end
        steps = steps + 1
        game_draw()
        delay(0.04)
    end
    print("done steps=" .. steps)
end

run_demo("bean_bot")