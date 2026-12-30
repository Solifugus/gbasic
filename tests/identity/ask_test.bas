' One question to an authority, answered in one line
' (docs/identity_1_1_design.md §12 increment 2).
'
'   gbasic ask_test.bas CONFIG VERB [ARG]
'
' VERB is `validate`, `revoke`, `capabilities` or `administer`. The answer is a
' line the runner reads, and a refusal is a line too -- `REFUSED <code>` --
' because these tiers measure WHEN an answer changes and what kind it is, not
' whether a process survived.
'
' `administer` is `register_realm` under a name nobody has used, which is §9b's
' administrative row; `capabilities` is the row that is refused never, being
' how a caller discovers the rest. The failover tier asks both while the
' storage is gone, because "a privileged request denied, a public request still
' served" is a claim about those two answers differing.
load identity as id

program main( args )
    auth = obtain(args[0])
    verb = args[1]
    if verb = "capabilities" then
        c = id.capabilities(auth)
        print "ANSWERED " + c.transport + " interface " + string(c.interface)
        exit(0)
    end if
    arg = ""
    if len(args) > 2 then
        arg = args[2]
    end if
    application = ""
    secret = ""
    if len(args) > 3 then
        application = args[3]
    end if
    if len(args) > 4 then
        secret = args[4]
    end if
    r = ask(auth, verb, arg, application, secret)
    if not r.ok then
        print "REFUSED " + r.failure
        exit(0)
    end if
    if verb = "validate" then
        if is_nothing(r.value) then
            print "DENIED"
        else
            print "VALID " + r.value.realm
        end if
        exit(0)
    end if
    print "ANSWERED " + string(r.value)
end program

' Even obtaining the authority can refuse -- §9d's whole point -- so it is
' reported rather than left as a stack trace.
function obtain( config )
    on error goto next
    auth = id.authority({ config: config })
    if error then
        m = error.message
        error.clear()
        print "REFUSED_START " + m
        exit(0)
    end if
    return auth
end function

function ask( auth, verb, arg, application, secret )
    on error goto next
    if verb = "validate" then
        v = id.validate(auth, arg)
    end if
    if verb = "revoke" then
        v = id.revoke_session(auth, arg)
    end if
    if verb = "administer" then
        ' THE CREDENTIAL COMES FROM THE CALLER (§9b): registering a realm is
        ' administrative, so over the socket it takes the calling application's
        ' identity as well as its arguments.
        v = id.register_realm(auth, { id: arg, kind: "consumer",
                                      methods: ["external"], realm: arg,
                                      application: application, secret: secret })
    end if
    if error then
        f = ""
        d = error.details
        if is_record(d) then
            if has(d, "failure") then
                f = d.failure
            end if
        end if
        error.clear()
        if f = "" then
            f = "ERROR"
        end if
        return { ok: false, value: nothing, failure: f }
    end if
    return { ok: true, value: v, failure: "" }
end function
