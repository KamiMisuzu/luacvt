print(string.find("hello world", "w%a+"))
print(string.match("abc123", "%a+(%d+)"))
print(string.gsub("a-b-c", "%-", "+"))
for w in string.gmatch("one two", "%a+") do
    print(w)
end

local closed = false
do
    local x <close> = setmetatable({}, {
        __close = function() closed = true end
    })
end
print(closed)

local ok, err = pcall(function() error("boom") end)
print(ok, err)
print(debug.traceback("trace"))

local f = load("return 7 + 8")
print(f())
