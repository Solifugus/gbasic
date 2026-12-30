' Two sessions over one store, for the pressure tiers to ask about
' (docs/identity_1_1_design.md §12 increment 2).
'
'   gbasic setup_test.bas PROVIDER_DIR CONFIG
'
' Prints `LIVE <id>` and `REVOKED <id>`. The revoked one exists because §12's
' failover tier orders its assertions "never a wrong answer" first: a tier that
' only ever asks about a GOOD session cannot discover that storage trouble
' turned a revoked one into a valid one.
'
' The realm is registered if it is not there already, because these tiers run
' several processes against ONE store and whichever starts first makes it.
load identity as id
load webclient

program main( args )
    cfg = json_decode(read(join_path(args[0], "provider.json")))
    auth = id.authority({ config: args[1] })
    ignored = ensure_realm(auth, args[2], args[3])
    print "LIVE " + sign_in(auth, cfg)
    s = sign_in(auth, cfg)
    n = id.revoke_session(auth, s)
    if n != 1 then
        print "FAIL revoking the second session revoked " + string(n)
        exit(1)
    end if
    print "REVOKED " + s
    ignored2 = id.release(auth)
end program

function ensure_realm( auth, application, secret )
    on error goto next
    r = id.register_realm(auth, { id: "site", kind: "consumer",
                                  methods: ["external"],
                                  returns: ["/dashboard"],
                                  realm: "site",
                                  application: application, secret: secret })
    if error then
        error.clear()
        return "already there"
    end if
    return r
end function

' The whole external sign-in, through the authority, which is the only way to
' get a session id: nothing here mints one.
function sign_in( auth, cfg )
    b = id.begin_external(auth, { realm: "site", provider: "fixture",
                                  return_to: "/dashboard" })
    back = webclient.get(b.location)
    handoff = json_decode(back.body)
    done = id.complete_external(auth, { realm: "site",
                                        callback: { state: handoff.state,
                                                    code: handoff.code,
                                                    binding: b.cookies[0].value } })
    s = id.authenticate(auth, { realm: "site", method: "external",
                                claim: done.reference })
    return s.session
end function
