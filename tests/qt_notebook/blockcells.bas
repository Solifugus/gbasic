' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' A library's function as an asking table block's `ask` (tone_test.bas): a
' block keeps the function by name, so a library's must be found by its
' library as well.

library blockcells
    function cell(row, column)
        ' seen by the runner in the fixture's output: the program cannot see
        ' this library's calls, and an unfound function draws an empty cell
        print "library asked " + string(row) + "," + string(column)
        return "lib " + string(row) + "," + string(column)
    end function
end library
