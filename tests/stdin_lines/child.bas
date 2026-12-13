' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' Runs a child that shares this program's standard input while a line is
' awaited, then echoes the line. The child is the python3 given as argument 1,
' whose start asks what its standard input is; gbasic's own does not, and so
' never showed the hang this looks for.
program main(args)
    g = { ran: false }
    t = timer.after(0.5)
    watch tk(timer.ticks)
        while count(timer.ticks) > 0
            x = take_first(timer.ticks)
            if not g.ran then
                g.ran = true
                r = process.run({ command: args[0], args: ["-c", "print(1)"] })
                print "child " + string(r.exit_code) + " " + string(len(r.stdout) > 0)
            end if
        end while
    end watch
    watch w(stdin.lines)
        while count(stdin.lines) > 0
            print "line " + take_first(stdin.lines)
        end while
    end watch
end program
