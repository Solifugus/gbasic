' A program's own `here` wins over the builtin, as any name of its own does.
function here()
    return "the program's own here"
end function

print here()
