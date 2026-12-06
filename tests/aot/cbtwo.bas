' A second library, so a callback crosses two.
library cbtwo
    function square(x)
        return x * x
    end function

    function call_with(f, x)
        return f(x) + 1
    end function
end library
