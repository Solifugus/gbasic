' The one dispatch table, asked directly (docs/identity_1_1_design.md §3).
'
' `identity` reaches a verb BY NAME, embedded and over a socket alike, so a
' verb this authority does not have must be refused BY NAME rather than
' ignored -- a client built against a later interface has to hear that, and
' `capabilities` is how it should have asked first. This fixture talks to the
' core rather than through `identity`, because `identity` has no way to name a
' verb that does not exist, which is itself the point: an application cannot
' reach one by accident.
load identity_authority as core
load identity_store_gsql as store

program main( args )
    passed = 0
    c = core.start({ store: store.open(args[0], { create: true }) })

    ' Every verb the table says it dispatches is reachable, so the list and
    ' the table cannot drift apart.
    for each v in core.verbs()
        on error goto next
        answered = core.perform(c, v, nothing)
        if error then
            f = "ERROR"
            d = error.details
            if is_record(d) then
                if has(d, "failure") then
                    f = d.failure
                end if
            end if
            error.clear()
            if f = "NO_SUCH_VERB" then
                print "FAIL '" + v + "' is in verbs() and perform does not dispatch it"
                exit(1)
            end if
        end if
        passed = passed + 1
    next
    print "  ok   every verb in verbs() is dispatched: " + string(passed)

    on error goto next
    answered2 = core.perform(c, "sign_everyone_in", nothing)
    if error then
        m = error.message
        f2 = "ERROR"
        d2 = error.details
        if is_record(d2) then
            if has(d2, "failure") then
                f2 = d2.failure
            end if
        end if
        error.clear()
        if f2 != "NO_SUCH_VERB" then
            print "FAIL an unknown verb was refused as " + f2 + ", not NO_SUCH_VERB"
            exit(1)
        end if
        if not contains(m, "sign_everyone_in") then
            print "FAIL the refusal does not name the verb: " + m
            exit(1)
        end if
        print "  ok   an unknown verb is refused by name: " + m
        print "checks: " + string(passed + 1)
        exit(0)
    end if
    print "FAIL an unknown verb was ANSWERED (" + type(answered2) + ")"
    exit(1)
end program
