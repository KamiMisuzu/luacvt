print(_VERSION)

print(1 + 2)
print(7 / 2)
print(7 // 2)
print(-7 // 2)
print(1 & 3)
print(1 | 2)
print(1 << 3)
print(~0)

local t = {10, 20, 30}
for i, v in ipairs(t) do
    print(i, v)
end

local n = 0
::again::
n = n + 1
if n < 3 then
    goto again
end
print(n)

function add(...)
    return ...
end
print(add(42))
