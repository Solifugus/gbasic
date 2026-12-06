' A library for tests/check/calls.bas: its own calls resolve to itself, and
' one call names nothing (line 9), which --check reports in this file.
library callslib
    function double_it(x)
        return x * 2
    end function

    function broken(x)
        return tripple(x)
    end function

    ' a body that is only a refusal, but not a rename: --check leaves it to
    ' the run
    function refuse(x)
        error "callslib.refuse is not for this"
    end function
end library
