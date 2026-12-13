' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' One line by the watch, then the watch over and the terminal opened: the
' first key typed must be the program's, not the end of a line still read.
load term

program main(args)
    g = { line: "", done: false }
    watch w(stdin.lines)
        while count(stdin.lines) > 0
            g.line = take_first(stdin.lines)
            g.done = true
        end while
    end watch
    wait until g.done for 30
    print "watched [" + g.line + "]"
    wait_a_little()     ' the watch goes on, so the next read has begun
    unwatch w
    wait_a_little()
    term.open()
    key = term.wait(20)
    term.close()
    print "key [" + key.key + "]"
end program

function wait_a_little()
    g = { over: false }
    t = timer.after(0.2)
    watch tk(timer.ticks)
        while count(timer.ticks) > 0
            x = take_first(timer.ticks)
            g.over = true
        end while
    end watch
    wait until g.over for 5
end function
