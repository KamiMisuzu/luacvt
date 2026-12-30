print(_VERSION)

-- closures / upvalues
local function counter()
    local n = 0
    return function()
        n = n + 1
        return n
    end
end
local c = counter()
print(c(), c(), c())

-- metatables
local mt = {
    __add = function(a, b) return a.x + b.x end,
    __index = { greet = function(self) return "hi " .. self.name end }
}
local a = setmetatable({ x = 2, name = "lua" }, mt)
local b = setmetatable({ x = 3 }, mt)
print(a + b)
print(a:greet())

-- pcall
local ok, err = pcall(function() error("boom") end)
print(ok, err)

-- stdlib
print(string.upper("lua"), string.sub("abcdef", 2, 4), string.format("%s-%d", "v", 54))
local t = {3, 1, 2}
table.sort(t)
print(table.concat(t, ","))
print(math.floor(3.9), math.max(1, 8, 3), math.type(1), math.type(1.0))
print(utf8.len("abc"))

-- coroutine
local co = coroutine.create(function(x)
    local y = coroutine.yield(x + 1)
    return y + 1
end)
print(coroutine.resume(co, 10))
print(coroutine.resume(co, 20))
print(coroutine.status(co))
