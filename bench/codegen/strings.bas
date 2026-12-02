' building, splitting and searching text
function run(n)
    parts = []
    for i = 1 to n
        append(parts, "item" + string(i))
    next
    t = join(parts, ",")
    back = split(t, ",")
    hits = 0
    for each p in back
        if contains(p, "99") then
            hits = hits + 1
        end if
    end for
    return hits
end function
print run(300000)
