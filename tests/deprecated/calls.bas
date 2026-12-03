' run_deprecated.sh: calls of names GBASIC_TEST_DEPRECATE marks deprecated
' -- a builtin (len), a library's function (util.twice), a builtin with only
' advice (left), a module's verb through a handle (h.wait) and the library's
' own call (util.size's len) -- each said once a site, at the site, however
' often it runs, and each still working.
load util

program main(args)
    total = 0
    for i = 1 to 3
        total = total + len("abc")
    end for
    print total
    print util.twice(21)
    print util.size("four")
    print left("deprecated", 3)
    print len("again")
    h = process.start({ command: "true" })
    done = h.wait()
    print done.running
end program
