dofile("bot.lua")

local function run_demo(tag)
    game_reset()
    print(tag)
    print("map " .. game_width() .. "x" .. game_height() .. " beans=" .. game_beans_left())
    local steps = 0
    while game_beans_left() > 0 do
        local dir = bot_choose_dir()
        if not dir then
            print("stuck left=" .. game_beans_left())
            break
        end
        local x0, y0 = game_pac_x(), game_pac_y()
        local ate = game_step(dir)
        if ate < 0 then
            print("blocked at (" .. x0 .. "," .. y0 .. ") dir=" .. dir)
            break
        end
        steps = steps + 1
        print(string.format(
            "%03d %s from(%d,%d) ate=%d left=%d",
            steps, dir, x0, y0, ate, game_beans_left()
        ))
    end
    print("done steps=" .. steps .. " left=" .. game_beans_left())
end

run_demo("bean_bot")