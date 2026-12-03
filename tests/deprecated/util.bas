' A library with an old name and its new one, for run_deprecated.sh.
library util
    function twice(x)
        return x * 2
    end function

    function double(x)
        return x * 2
    end function

    ' its own call of a deprecated name, said at this line
    function size(t)
        return len(t)
    end function
end library
