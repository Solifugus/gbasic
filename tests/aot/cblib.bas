' The library tests/aot/callbacks.bas hands functions to and takes them from.
library cblib
    load cbtwo from "cbtwo.bas"

    ' a function value from the caller, called here
    function apply(f, x)
        return f(x)
    end function

    function apply_each(f, xs)
        s = ""
        for each x in xs
            s = s + string(f(x)) + " "
        next
        return s
    end function

    ' named as the root's function is: the root's value must stay the root's
    function twice(x)
        return x * 1000
    end function

    ' a function of another library, handed back as a value
    function square_fn()
        return cbtwo.square
    end function

    ' this library's own function, handed to the other library
    function through_two(x)
        return cbtwo.call_with(halve, x)
    end function

    function halve(x)
        return x / 2
    end function
end library
