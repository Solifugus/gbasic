' A library with data beside it, in stamps/ (tests/aot/here/main.bas).
library stamps
    function dir()
        return here()
    end function

    function greeting()
        return trim(read(join_path(here(), "stamps/greeting.txt")))
    end function

    function deeper()
        return trim(read(join_path(here(), "stamps/more/deeper.txt")))
    end function

    function maker()
        r = { n: 1 }
        function r.where()
            return here()
        end function
        return r
    end function
end library
