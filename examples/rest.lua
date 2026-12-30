print(utf8.len("你好"), utf8.offset("你好", 2), utf8.codepoint("A"))
for p, c in utf8.codes("Hi") do
    print(p, c)
end

local t = os.date("*t")
print(t.year > 2000)

local w = coroutine.wrap(function(x)
    coroutine.yield(x + 1)
    return x + 2
end)
print(w(10), w())

local f = io.popen("echo hello", "r")
print(f:read("l"))
f:close()

print(package.path)
local mf = io.open("moddemo.lua", "w")
mf:write("return { answer = 42 }\n")
mf:close()
print(require("moddemo").answer)
