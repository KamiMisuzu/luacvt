local hits = 0
debug.sethook(function()
    hits = hits + 1
end, "l")
local x = 1
x = x + 1
debug.sethook()
print(hits > 0)
print(debug.getinfo(1).what == "main" or debug.getinfo(1).what == "Lua")
