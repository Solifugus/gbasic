' a program's own `lines` is its own: the renamed builtin's name is free
function lines(t)
    return split(t, "\n")
end function
print lines("a\nb")
