' §6 rule 2, measured rather than asserted: "Every verb answers a PLAIN VALUE.
' Never a cursor, a live object, a connection, or a store's own error. A value
' can cross a socket; the others cannot."
'
' That last clause is literally testable, because `serialize` refuses what
' cannot cross -- "serialize: database connections cannot be serialized". So
' every verb's answer goes through it here. A verb that handed back a
' connection, a cursor, or a record holding one would fail at the only place
' it ever matters, which is the socket it will have to cross in local-service
' mode.
'
' It is also the behavioural half of the `surface` tier. The source half is in
' tests/run_identity.sh, which reads stdlib/identity.bas and plants four
' violations as the control.
load identity as id
load identity_store_gsql as store
load otp
load identity_keys_local as kp
load webclient

program main( args )
    G = { passed: 0, failed: 0 }
    cfg = json_decode(read(join_path(args[0], "provider.json")))
    provider = { name: "fixture", flow: "oidc", issuer: cfg.issuer,
                 authorization_endpoint: cfg.base + "/authorize",
                 token_endpoint: cfg.base + "/token",
                 client_id: cfg.client_id, client_secret: cfg.client_secret,
                 redirect_uri: cfg.redirect_uri,
                 jwks: read(join_path(args[0], "jwks.json")),
                 scopes: ["openid", "email"] }
    auth = id.authority({ store: store.open(args[1], { create: true }),
                          keys: kp.open(args[1] + "-keys", { create: true }),
                          providers: { fixture: provider } })
    r = id.register_realm(auth, { id: "site", kind: "consumer", methods: ["external"],
                                  idle_seconds: 1800, absolute_seconds: 43200,
                                  returns: ["/dashboard"] })

    print "-- EVERY VERB'S ANSWER MUST CROSS A SOCKET --"
    G = crosses(G, "capabilities", id.capabilities(auth))
    G = crosses(G, "health", id.health(auth))
    G = crosses(G, "register_realm", r)
    G = crosses(G, "realm", id.realm(auth, "site"))
    b = id.begin_external(auth, { realm: "site", provider: "fixture", return_to: "/dashboard" })
    G = crosses(G, "begin_external", b)
    back = json_decode(webclient.get(b.location).body)
    done = id.complete_external(auth, { realm: "site",
                                        callback: { state: back.state, code: back.code,
                                                    binding: b.cookies[0].value } })
    G = crosses(G, "complete_external", done)
    a = id.authenticate(auth, { realm: "site", method: "external", claim: done.reference })
    G = crosses(G, "authenticate", a)
    G = crosses(G, "validate", id.validate(auth, a.session))
    G = crosses(G, "authorize", id.authorize(auth, { session: a.session,
                                                     organization: "acme",
                                                     operation: "report.read" }))
    ' THE FACTOR VERBS' ANSWERS CROSS TOO, which is worth asserting for exactly
    ' one of them: `enroll_factor` answers a SECRET, and the shape of an answer
    ' carrying one is where a cursor or a handle would most easily be slipped in.
    ' The enrollment is confirmed with the PREVIOUS step's code so the current
    ' one is still unspent and this tier need not wait out a period.
    e = id.enroll_factor(auth, { session: a.session, method: "totp" })
    G = crosses(G, "enroll_factor", e)
    G = crosses(G, "confirm_factor",
                id.confirm_factor(auth, { session: a.session, method: "totp",
                                          code: code_at(e, -1) }))
    shown = id.present_factor(auth, { session: a.session, method: "totp",
                                      code: code_at(e, 0) })
    G = crosses(G, "present_factor", shown)
    G = crosses(G, "generate_recovery_codes",
                id.generate_recovery_codes(auth, { session: shown.session }))
    G = crosses(G, "rotate_keys", id.rotate_keys(auth))
    G = crosses(G, "notices", id.notices(auth, { realm: "site", principal: a.principal }))
    ' A presentation rotates the session (§10), so what follows uses the
    ' identifier it answered rather than the one it revoked.
    a.session = shown.session
    G = crosses(G, "rotate_session", id.rotate_session(auth, a.session))
    G = crosses(G, "revoke_sessions", id.revoke_sessions(auth, { realm: "site", principal: a.principal }))
    G = crosses(G, "revoke_session", id.revoke_session(auth, a.session))
    G = crosses(G, "validate of nothing", id.validate(auth, "no-such-thing"))

    print ""
    print "-- AND THE CONTROL: THE THING THAT MUST NOT CROSS --"
    ' If this serialized, the tier above would prove nothing: it would be
    ' measuring that records serialize, which they always do.
    st = store.open(args[1] + "-control", { create: true })
    on error goto next
    bytes = serialize(st.handle)
    if error then
        print "  ok   a store's own connection does NOT serialize: " + error.message
        G.passed = G.passed + 1
        error.clear()
    else
        print "  FAIL a connection serialized, so the tier above measures nothing"
        G.failed = G.failed + 1
    end if
    on error stop

    print ""
    print "-- IDENTIFIERS ARE OPAQUE TEXT OF A STATED SHAPE (§6 rule 3) --"
    ' Nothing about a realm, a principal or a time may be readable in an id, or
    ' a remote authority's ids would be distinguishable from a local one's.
    G = opaque(G, "a session id", a.session, ["site", a.principal, "2026"])
    G = opaque(G, "a principal id", a.principal, ["site", "user", "2026"])
    G = opaque(G, "a claim reference", done.reference, ["person-1", "issuer", "site"])

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' A code as an authenticator app would make one: from the secret, under the
' parameters the enrollment stated, `shift` whole steps from this instant.
function code_at( e, shift )
    o = { digits: e.digits, period: e.period, algorithm: e.algorithm }
    return otp.totp(e.secret, to_epoch(now()) + (shift * e.period), o)
end function

function crosses( G, what, answer )
    g = G
    on error goto next
    bytes = serialize(answer)
    if error then
        m = error.message
        error.clear()
        on error stop
        print "  FAIL " + what + ": its answer cannot cross a socket: " + m
        g.failed = g.failed + 1
        return g
    end if
    on error stop
    print "  ok   " + what + " -> " + type(answer) + ", " + string(byte_count(bytes)) + " bytes"
    g.passed = g.passed + 1
    return g
end function

function opaque( G, what, value, must_not_contain )
    g = G
    if len(value) != 43 then
        print "  FAIL " + what + " is " + string(len(value)) + " characters, not the stated 43"
        g.failed = g.failed + 1
        return g
    end if
    for each needle in must_not_contain
        if contains(value, needle) then
            print "  FAIL " + what + " contains '" + needle + "', so it is not opaque"
            g.failed = g.failed + 1
            return g
        end if
    next
    print "  ok   " + what + " is 43 opaque characters and reveals none of " + join(must_not_contain, ", ")
    g.passed = g.passed + 1
    return g
end function
