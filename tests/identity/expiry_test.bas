' Idle and absolute expiry, with the WAITING done here and the TIMING done
' outside: gBASIC's clock has second resolution, so this file reports what it
' observed and tests/run_identity.sh holds it against the wall clock.
'
' The two deadlines are told APART rather than measured together. For the
' absolute case the session is validated repeatedly while it is alive, so each
' validation moves the idle deadline past the absolute one -- and when it
' finally stops validating, the idle deadline it carried was still in the
' future, so only the absolute deadline can account for it.
load identity as id
load identity_store_gsql as store
load webclient

program main( args )
    which = args[2]
    cfg = json_decode(read(join_path(args[0], "provider.json")))
    jwks = read(join_path(args[0], "jwks.json"))
    provider = { name: "fixture", flow: "oidc", issuer: cfg.issuer,
                 authorization_endpoint: cfg.base + "/authorize",
                 token_endpoint: cfg.base + "/token",
                 client_id: cfg.client_id, client_secret: cfg.client_secret,
                 redirect_uri: cfg.redirect_uri, jwks: jwks,
                 scopes: ["openid", "email"] }
    auth = id.authority({ store: store.open(args[1], { create: true }),
                          providers: { fixture: provider } })

    if which = "idle" then
        r = id.register_realm(auth, { id: "idle", kind: "consumer", methods: ["external"],
                                      idle_seconds: 2, absolute_seconds: 600,
                                      returns: ["/"] })
    else
        r = id.register_realm(auth, { id: "absolute", kind: "consumer", methods: ["external"],
                                      idle_seconds: 3, absolute_seconds: 4,
                                      returns: ["/"] })
    end if

    a = id.authenticate(auth, { realm: r, method: "external",
                                claim: reference_for(auth, r) })
    print "SIGNED-IN " + string(to_epoch(now()))
    s = id.validate(auth, a.session)
    print "START valid=true idle=" + string(to_epoch(s.idle_deadline)) + " absolute=" + string(to_epoch(s.absolute_deadline))

    if which = "idle" then
        ' Nothing touches it, so the idle deadline is the one that arrives.
        sleep(3)
        print "AFTER 3 seconds untouched: valid=" + string(not is_nothing(id.validate(auth, a.session)))
    else
        ' Touched every second, so the idle deadline keeps moving and only the
        ' absolute one can end it.
        last_idle = to_epoch(s.idle_deadline)
        for i = 1 to 3
            sleep(1)
            v = id.validate(auth, a.session)
            if is_nothing(v) then
                print "ENDED EARLY at touch " + string(i)
                exit(1)
            end if
            last_idle = to_epoch(v.idle_deadline)
        next
        print "LAST-IDLE " + string(last_idle) + " ABSOLUTE " + string(to_epoch(s.absolute_deadline))
        sleep(2)
        print "AFTER the absolute deadline: valid=" + string(not is_nothing(id.validate(auth, a.session)))
    end if
    print "DONE " + string(to_epoch(now()))
end program

function reference_for( auth, realm )
    b = id.begin_external(auth, { realm: realm, provider: "fixture" })
    back = webclient.get(b.location)
    h = json_decode(back.body)
    done = id.complete_external(auth, { realm: realm,
                                        callback: { state: h.state, code: h.code,
                                                    binding: b.cookies[0].value } })
    return done.reference
end function
