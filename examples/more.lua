local s = string.pack("<i4i4", 7, 11)
print(string.packsize("<i4i4"))
print(string.unpack("<i4i4", s))

local path = "out/more_io.txt"
local f = assert(io.open(path, "w"))
f:write("hello\n", "world\n")
f:close()
f = assert(io.open(path, "r"))
print(f:read("l"))
print(f:read("a"))
f:close()
print(io.type(f))

print(debug.getinfo(1).what)
print(debug.getregistry() ~= nil)

local closed = 0
do
    local x <close> = setmetatable({}, { __close = function() closed = closed + 1 end })
    goto done
end
::done::
print(closed)
