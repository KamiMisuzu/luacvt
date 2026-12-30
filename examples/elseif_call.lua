local function pick(n)
    if n == 1 then
        return "one"
    elseif n == 2 then
        return "two"
    elseif n == 3 then
        return "three"
    else
        return "other"
    end
end

print(pick(1), pick(2), pick(3), pick(9))
