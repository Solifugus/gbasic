' VALIDATIONS UNDER PRESSURE, and the one thing that must never happen
' (docs/identity_1_1_design.md §12 increment 2: concurrency, propagation,
' failover).
'
'   gbasic pressure_test.bas CONFIG SESSION REVOKED COUNT [MODE]
'
' SESSION is a live session's id and REVOKED one that has been revoked. Every
' pass asks about both, because the ordering of the assertions in §12 is not
' decorative: "never a wrong answer" comes first, and a revoked session that
' validated once in ten thousand passes is a worse outcome than every pass
' failing. The counts are printed so the runner judges them; a revoked session
' that validates ENDS THE RUN at once rather than being counted.
'
' TIMING IS DONE HERE because gBASIC's wall clock stops at seconds by design,
' and `monotonic()` does not -- it answers fractional seconds from a clock that
' cannot go backwards, which is what a latency figure needs. The RUNNER still
' times the whole process from outside; these are the per-request numbers it
' cannot see.
'
' MODE `survive` expects storage to come and go: a refusal whose named code is
' STORAGE is counted rather than fatal, because that is what the failover tier
' arranges. In the default mode any refusal is fatal.
load identity as id

program main( args )
    auth = id.authority({ config: args[0] })
    live = args[1]
    revoked = args[2]
    count_wanted = number(args[3])
    survive = false
    if len(args) > 4 then
        survive = args[4] = "survive"
    end if

    ok = 0
    storage = 0
    waits = []
    began = monotonic()
    i = 0
    while i < count_wanted
        ' THE REVOKED ONE FIRST. If this ever answers a record the run ends
        ' here, whatever else was measured.
        before = monotonic()
        r = ask(auth, revoked, survive)
        if r.answered then
            print "FAIL a REVOKED session validated on pass " + string(i)
            exit(1)
        end if
        v = ask(auth, live, survive)
        waits = append(waits, monotonic() - before)
        if v.answered then
            ok = ok + 1
        end if
        if v.storage or r.storage then
            storage = storage + 1
        end if
        i = i + 1
    end while
    seconds = monotonic() - began

    waits = sort(waits)
    at = count(waits) - 1
    if count(waits) > 1 then
        at = floor(count(waits) * 0.99)
        if at > count(waits) - 1 then
            at = count(waits) - 1
        end if
    end if
    print "passes: " + string(count_wanted)
    print "validated: " + string(ok)
    print "storage_refusals: " + string(storage)
    print "seconds: " + string(seconds)
    print "p99_seconds: " + string(waits[at])
    ignored = id.release(auth)
end program

' One validation, in a frame of its own so `on error goto next` cannot reach
' the caller's statements. Answers what happened rather than raising, because
' the point of these runs is to COUNT outcomes.
function ask( auth, session, survive )
    on error goto next
    v = id.validate(auth, session)
    if error then
        m = error.message
        f = ""
        d = error.details
        if is_record(d) then
            if has(d, "failure") then
                f = d.failure
            end if
        end if
        error.clear()
        if f = "STORAGE" and survive then
            return { answered: false, storage: true }
        end if
        print "FAIL validate refused: " + f + " " + m
        exit(1)
    end if
    return { answered: not is_nothing(v), storage: false }
end function
