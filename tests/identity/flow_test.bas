' The whole external sign-in, against a provider that is really listening.
'
' tests/identity/provider.py serves a token endpoint that checks what a
' provider checks -- the client id, the client secret, the redirect_uri, and
' the PKCE verifier against the challenge the authorization request carried --
' so a defect in what the authority sends is a refusal from the other end
' rather than a pass. Nothing here assembles a token; the provider signs one.
load identity as id
load identity_store_gsql as store
load webclient

program main( args )
    G = { passed: 0, failed: 0 }
    cfg = json_decode(read(join_path(args[0], "provider.json")))
    jwks = read(join_path(args[0], "jwks.json"))

    provider = { name: "fixture", flow: "oidc",
                 issuer: cfg.issuer,
                 authorization_endpoint: cfg.base + "/authorize",
                 token_endpoint: cfg.base + "/token",
                 client_id: cfg.client_id,
                 client_secret: cfg.client_secret,
                 redirect_uri: cfg.redirect_uri,
                 jwks: jwks,
                 scopes: ["openid", "email"] }

    auth = id.authority({ store: store.open(args[1], { create: true }),
                          providers: { fixture: provider } })

    print "-- THE AUTHORITY SAYS WHAT IT IS --"
    c = id.capabilities(auth)
    G = same(G, "interface 1", c.interface, 1)
    G = same(G, "embedded", c.transport, "embedded")
    G = same(G, "it issues no tokens", c.issues_tokens, false)
    G = same(G, "it does not synchronize", c.synchronizes, false)
    G = same(G, "and it names the provider it was configured with", join(c.providers, ","), "fixture")

    realm = id.register_realm(auth, { id: "site", kind: "consumer",
                                      methods: ["external"],
                                      idle_seconds: 1800, absolute_seconds: 43200,
                                      returns: ["/dashboard"] })
    G = same(G, "the realm is registered", realm, "site")

    print ""
    print "-- BEGIN: WHERE TO SEND THE BROWSER, AND WHAT BINDS IT (§8) --"
    b = id.begin_external(auth, { realm: "site", provider: "fixture",
                                  return_to: "/dashboard" })
    G = same(G, "the location is the provider's", starts_with(b.location, cfg.base + "/authorize"), true)
    G = same(G, "  with a PKCE challenge", contains(b.location, "code_challenge_method=S256"), true)
    G = same(G, "  and no client secret in it", contains(b.location, cfg.client_secret), false)
    G = same(G, "one cookie, the txn binding", len(b.cookies), 1)
    G = same(G, "  HttpOnly and SameSite=Lax", string(b.cookies[0].http_only) + "/" + b.cookies[0].same_site, "true/Lax")
    G = refused(G, "a return destination the realm does not allow",
                auth, { realm: "site", provider: "fixture", return_to: "https://evil.test/" },
                "RETURN_TO")
    G = refused(G, "a provider nobody configured",
                auth, { realm: "site", provider: "nobody" }, "NO_PROVIDER")

    print ""
    print "-- THE PROVIDER AUTHENTICATES SOMEBODY AND REDIRECTS BACK --"
    back = webclient.get(b.location)
    G = same(G, "the provider answered the authorization request", back.status, 200)
    handoff = json_decode(back.body)
    G = same(G, "  and echoed our state", handoff.state, b.state)

    print ""
    print "-- COMPLETE: THE EXCHANGE AND EVERY VALIDATION, INSIDE THE AUTHORITY --"
    done = id.complete_external(auth, { realm: "site",
                                        callback: { state: handoff.state,
                                                    code: handoff.code,
                                                    binding: b.cookies[0].value } })
    G = same(G, "the subject is the provider's", done.subject, "person-1")
    G = same(G, "  with the verified email", done.email + "/" + string(done.email_verified), "person@issuer.test/true")
    G = same(G, "  the strength is what was actually done", done.strength, "external")
    G = same(G, "  the return destination survives the round trip", done.return_to, "/dashboard")
    G = same(G, "  and the reference is opaque, 43 characters", len(done.reference), 43)
    G = differs(G, "  it is not the subject, nor anything about it", done.reference, done.subject)

    print ""
    print "-- AUTHENTICATE TAKES THE REFERENCE, AND ONLY THE REFERENCE (§9b) --"
    a = id.authenticate(auth, { realm: "site", method: "external", claim: done.reference })
    G = same(G, "signed in", a.ok, true)
    G = same(G, "  with an opaque session id", len(a.session), 43)
    G = same(G, "  and a principal the authority minted", len(a.principal), 43)
    G = same(G, "  at the strength the claim carried", a.strength, "external")

    print ""
    print "-- VALIDATE: THE HOT PATH --"
    s = id.validate(auth, a.session)
    G = same(G, "the session validates", is_nothing(s), false)
    G = same(G, "  to the same principal", s.principal, a.principal)
    G = same(G, "  in its realm", s.realm, "site")
    G = same(G, "  at its strength", s.strength, "external")
    ' §6 rule 4: the deadlines are the AUTHORITY'S instants, and this fixture
    ' never adds a duration to its own clock to check them.
    G = same(G, "  with an idle deadline before the absolute one",
             to_epoch(s.idle_deadline) < to_epoch(s.absolute_deadline), true)
    G = same(G, "an unknown session is nothing, not a reason", is_nothing(id.validate(auth, "nope")), true)
    G = same(G, "  and so is the empty one", is_nothing(id.validate(auth, "")), true)

    print ""
    print "-- REPLAY: EVERY SINGLE-USE THING, USED TWICE --"
    G = auth_refused(G, "the SAME claim reference a second time",
                     auth, { realm: "site", method: "external", claim: done.reference },
                     "NO_CLAIM")
    G = complete_refused(G, "the SAME callback a second time",
                         auth, { realm: "site", callback: { state: handoff.state,
                                                            code: handoff.code,
                                                            binding: b.cookies[0].value } },
                         "NO_TRANSACTION")
    G = complete_refused(G, "a state no transaction ever had",
                         auth, { realm: "site", callback: { state: "made-up",
                                                            code: "c", binding: "x" } },
                         "NO_TRANSACTION")

    print ""
    print "-- TRUST: A CLAIM RECORD WHERE A REFERENCE BELONGS (§9b) --"
    ' THE ATTACK THE REFERENCE EXISTS TO PREVENT: if a claim record were
    ' accepted here, any caller could assemble one and sign anybody in, and
    ' every validation in the authority would be decoration.
    G = auth_refused(G, "a forged claim record",
                     auth, { realm: "site", method: "external",
                             claim: { issuer: cfg.issuer, subject: "somebody-else",
                                      email: "evil@x", email_verified: true } },
                     "CLAIM_NOT_A_REFERENCE")
    G = auth_refused(G, "a realm that does not exist",
                     auth, { realm: "nowhere", method: "external", claim: "x" }, "NO_REALM")
    G = auth_refused(G, "a method the realm does not allow",
                     auth, { realm: "site", method: "password", account: "a", secret: "b" },
                     "METHOD")

    print ""
    print "-- ROTATION: A NEW IDENTIFIER OVER THE SAME LOGIN (§10) --"
    rotated = id.rotate_session(auth, a.session)
    G = differs(G, "the identifier changed", rotated, a.session)
    s2 = id.validate(auth, rotated)
    G = same(G, "  the login is the same principal", s2.principal, a.principal)
    G = same(G, "  the absolute deadline did NOT move, so rotating cannot extend a session",
             to_epoch(s2.absolute_deadline), to_epoch(s.absolute_deadline))
    G = same(G, "  and the old identifier is worthless", is_nothing(id.validate(auth, a.session)), true)

    print ""
    print "-- REVOCATION --"
    G = same(G, "revoking the session reports one", id.revoke_session(auth, rotated), 1)
    G = same(G, "  and it stops validating at once", is_nothing(id.validate(auth, rotated)), true)
    G = same(G, "  revoking it again reports none", id.revoke_session(auth, rotated), 0)

    second = id.authenticate(auth, { realm: "site", method: "external",
                                     claim: fresh_reference(auth, cfg, b.cookies[0].name) })
    third = id.authenticate(auth, { realm: "site", method: "external",
                                    claim: fresh_reference(auth, cfg, b.cookies[0].name) })
    G = same(G, "two more sessions for one person", second.principal, third.principal)
    G = same(G, "  one external account is ONE principal, never two", second.principal, a.principal)
    G = same(G, "revoking the principal's sessions reports both",
             id.revoke_sessions(auth, { realm: "site", principal: a.principal }), 2)
    G = same(G, "  and neither validates", is_nothing(id.validate(auth, second.session)) and is_nothing(id.validate(auth, third.session)), true)

    print ""
    print "-- AUTHORIZE: DERIVED FROM EVIDENCE, NEVER FROM A CALLER'S CLAIM --"
    live = id.authenticate(auth, { realm: "site", method: "external",
                                   claim: fresh_reference(auth, cfg, b.cookies[0].name) })
    d = id.authorize(auth, { session: live.session, organization: "acme",
                             operation: "report.read", resource: "r-1" })
    G = same(G, "the principal comes back DERIVED", d.principal, a.principal)
    G = same(G, "  with the strength the session was established at", d.strength, "external")
    ' DEFAULT DENY, and since increment 4 it is the GRANT TABLE that says so:
    ' this principal signed in perfectly and belongs to no organization, which
    ' is §1's invariant -- identity is not membership, and nothing on this path
    ' creates the membership it did not find.
    G = same(G, "  and belonging to nothing means DENY", d.allowed, false)
    G = same(G, "  saying which of the two questions failed", d.reason, "no such organization in this realm")
    bad = id.authorize(auth, { session: "not-a-session", organization: "acme",
                               operation: "report.read" })
    G = same(G, "evidence that does not validate is denied", bad.allowed, false)
    G = same(G, "  and names no principal at all", is_nothing(bad.principal), true)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' A whole fresh sign-in, for the tiers that need a second or third session.
function fresh_reference( auth, cfg, cookie_name )
    b = id.begin_external(auth, { realm: "site", provider: "fixture", return_to: "/dashboard" })
    back = webclient.get(b.location)
    h = json_decode(back.body)
    done = id.complete_external(auth, { realm: "site",
                                        callback: { state: h.state, code: h.code,
                                                    binding: b.cookies[0].value } })
    return done.reference
end function

function refused( G, what, auth, q, failure )
    g = G
    on error goto next
    b = id.begin_external(auth, q)
    if error then
        return judge(g, what, error.details, error.message, failure)
    end if
    on error stop
    print "  FAIL " + what + ": ACCEPTED, and must not be"
    g.failed = g.failed + 1
    return g
end function

function auth_refused( G, what, auth, q, failure )
    g = G
    on error goto next
    a = id.authenticate(auth, q)
    if error then
        return judge(g, what, error.details, error.message, failure)
    end if
    on error stop
    print "  FAIL " + what + ": ACCEPTED, and must not be"
    g.failed = g.failed + 1
    return g
end function

function complete_refused( G, what, auth, q, failure )
    g = G
    on error goto next
    c = id.complete_external(auth, q)
    if error then
        return judge(g, what, error.details, error.message, failure)
    end if
    on error stop
    print "  FAIL " + what + ": ACCEPTED, and must not be"
    g.failed = g.failed + 1
    return g
end function

' §6 rule 7: a caller branches on the NAMED CODE, not on the prose.
function judge( G, what, details, message, failure )
    g = G
    error.clear()
    on error stop
    got = ""
    if is_record(details) then
        if has(details, "failure") then
            got = details.failure
        end if
    end if
    if got = failure then
        print "  ok   " + what + " -- refused " + got + ": " + message
        g.passed = g.passed + 1
    else
        print "  FAIL " + what + ": refused [" + got + "], wanted [" + failure + "]: " + message
        g.failed = g.failed + 1
    end if
    return g
end function

function same( G, what, got, want )
    g = G
    if got = want then
        print "  ok   " + what
        g.passed = g.passed + 1
    else
        print "  FAIL " + what + ": " + string(got) + " != " + string(want)
        g.failed = g.failed + 1
    end if
    return g
end function

function differs( G, what, got, want )
    g = G
    if got != want then
        print "  ok   " + what
        g.passed = g.passed + 1
    else
        print "  FAIL " + what + ": both are " + string(got)
        g.failed = g.failed + 1
    end if
    return g
end function
