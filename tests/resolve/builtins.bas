' Builtin calls, by a count given on the command line: names early in the
' builtin chain (lower), in the middle (starts_with, mid) and at its end (len,
' max, a native module's verb). tests/run_resolve.sh runs it twice, at N and
' 2N, so what startup and the first call at each site cost cancels out.
program main()
    n = number(env("RESOLVE_N"))
    xs = [3, 1, 2]
    hits = 0
    ' A pid that is certainly alive: our own. It was 1, which is init on Linux
    ' and NOTHING on Windows, so `process.alive` answered false there and the
    ' total came out 15 instead of 18 -- a fact about the machine's pid space,
    ' not about resolving a call. Read once, outside the loop, so the loop still
    ' makes exactly one native verb call a pass.
    me = process.self().pid
    for i = 1 to n
        s = lower("ABC")
        if starts_with(s, "ab") then hits = hits + 1
        t = mid(s, 2, 1)
        hits = hits + len(t) + max(xs)
        if process.alive(me) then hits = hits + 1
    next
    print hits
end program
