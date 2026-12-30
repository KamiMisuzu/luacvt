local base = 10

function add(x)
    return base + x
end

local function fact(n)
    if n <= 1 then
        return 1
    end
    return n * fact(n - 1)
end

print(add(5))
print(fact(5))
