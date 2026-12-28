' The login transaction: its browser binding (§8), replay, and the boundary
' that keeps a client secret out of everything an application can see (§10).
'
' SOME ANSWERS HERE ARE PRINTED RATHER THAN JUDGED. tests/run_oidc.sh runs this
' file three times -- once against stdlib, once against a copy with the binding
' check cut out, and once against a copy that leaks the client secret into the
' authorization URL -- and holds the VERDICT lines to a different table each
' time. That is the control §8 asks for: a binding test that cannot be made to
' fail is measuring nothing, so the suite makes it fail on purpose.
load oidc

program main( args )
    G = { passed: 0, failed: 0 }
    secret = "SECRET-THAT-MUST-NOT-TRAVEL"
    p = { name: "google", flow: "oidc",
          authorization_endpoint: "https://issuer.test/authorize",
          token_endpoint: "https://issuer.test/token",
          client_id: "client-1", client_secret: secret,
          redirect_uri: "https://app.test/auth/google/return",
          scopes: ["openid", "email"] }
    at = now()

    print "-- WHAT begin WRITES, AND WHAT IT SENDS --"
    b = oidc.begin(p, { at: at, return_to: "/dashboard", lifetime: 600 })
    t = b.transaction
    G = same(G, "the transaction is not consumed", t.consumed, false)
    G = same(G, "it expires 600 seconds from the given instant", t.expires, to_epoch(at) + 600)
    G = same(G, "it remembers where to return", t.return_to, "/dashboard")
    G = same(G, "the exact registered redirect_uri is the transaction's", t.redirect_uri, p.redirect_uri)
    G = same(G, "the state is 32 bytes of base64url", len(t.state), 43)
    G = same(G, "the verifier is RFC 7636's 43 characters", len(t.verifier), 43)
    G = same(G, "a nonce was made for an OIDC provider", len(t.nonce), 43)
    ' THE STORED BINDING IS A HASH. A reader of the authority's storage must not
    ' be able to complete a login, which is the same discipline a password
    ' verifier has.
    G = same(G, "the stored binding is the cookie's HASH, not its value",
             t.binding, base64url_encode(sha256(b.cookies[0].value)))
    G = differs(G, "  and so is not the cookie", t.binding, b.cookies[0].value)

    c = b.cookies[0]
    G = same(G, "the cookie is named txn", c.name, "txn")
    G = same(G, "  HttpOnly", c.http_only, true)
    G = same(G, "  Secure", c.secure, true)
    ' Lax, not Strict: the callback is a top-level navigation FROM the provider
    ' and Strict drops the cookie on it (§8). A decision, so it is asserted.
    G = same(G, "  SameSite=Lax, because Strict drops it on the callback", c.same_site, "Lax")
    G = same(G, "  host-only, path /", c.path, "/")
    G = same(G, "  and it dies with the transaction", c.max_age, 600)

    print ""
    print "-- AN OAUTH PROVIDER GETS NO NONCE --"
    gh = oidc.github()
    gh.client_id = "gh-client"
    gh.redirect_uri = "https://app.test/auth/github/return"
    gb = oidc.begin(gh, { at: at })
    G = same(G, "github's transaction carries no nonce", gb.transaction.nonce, "")
    G = same(G, "  and the URL asks for none", contains(gb.location, "nonce="), false)
    G = same(G, "  the scopes are a login's", join(gh.scopes, " "), "read:user user:email")
    G = same(G, "  and name no repository", contains(join(gh.scopes, " "), "repo"), false)

    print ""
    print "-- THE BROWSER BINDING: FOUR CASES AND THE CONTROL (§8) --"
    print verdict("case1 correct state, correct cookie",
                  b.transaction, { at: at, state: t.state, binding: c.value, code: "code-1" })
    print verdict("case2 correct state, NO cookie",
                  b.transaction, { at: at, state: t.state, binding: "", code: "code-1" })
    other = oidc.begin(p, { at: at })
    print verdict("case3 correct state, another browser's cookie",
                  b.transaction, { at: at, state: t.state, binding: other.cookies[0].value, code: "code-1" })
    print verdict("case4 correct cookie, a consumed transaction",
                  oidc.consume(b.transaction), { at: at, state: t.state, binding: c.value, code: "code-1" })
    stale = oidc.begin(p, { at: at, lifetime: 0 })
    print verdict("case5 correct cookie, an expired transaction",
                  stale.transaction, { at: at, state: stale.transaction.state,
                                       binding: stale.cookies[0].value, code: "code-1" })
    print verdict("case6 another transaction's state",
                  b.transaction, { at: at, state: other.transaction.state, binding: c.value, code: "code-1" })

    print ""
    print "-- WHAT A COMPLETED CALLBACK HANDS THE EXCHANGE --"
    ok = oidc.check_callback(b.transaction, { at: at, state: t.state, binding: c.value, code: "code-1" })
    G = same(G, "the code comes back", ok.code, "code-1")
    G = same(G, "  with the verifier the challenge was made from", ok.verifier, t.verifier)
    G = same(G, "  the nonce the token must carry", ok.nonce, t.nonce)
    G = same(G, "  and the redirect_uri the exchange must repeat", ok.redirect_uri, p.redirect_uri)
    G = refused(G, "a callback the provider itself refused",
                b.transaction, { at: at, state: t.state, binding: c.value, error: "access_denied" },
                "the provider refused the authorization: access_denied")
    G = refused(G, "a callback with no code at all",
                b.transaction, { at: at, state: t.state, binding: c.value },
                "no authorization code")

    print ""
    print "-- REPLAY: THE CLAIM REFERENCE IS THE CREDENTIAL (§9b) --"
    claim = { issuer: "https://issuer.test", subject: "oracle-subject",
              email: "someone@issuer.test", email_verified: true }
    cr = oidc.claim_reference({ claim: claim, at: at, lifetime: 120 })
    G = differs(G, "the stored claim holds a hash, not the reference", cr.stored.hash, cr.reference)
    G = same(G, "  and the store's key is that hash", oidc.reference_hash(cr.reference), cr.stored.hash)
    got = oidc.check_claim_reference(cr.stored, cr.reference, at)
    G = same(G, "the first presentation answers the claim", got.subject, "oracle-subject")
    used = cr.stored
    used.consumed = true
    G = ref_refused(G, "the SECOND presentation of the same reference", used, cr.reference, at,
                    "already been used")
    G = ref_refused(G, "a reference that is not this claim's", cr.stored,
                    base64url_encode(random_bytes(32)), at, "not the reference this claim was issued under")
    dead = oidc.claim_reference({ claim: claim, at: at, lifetime: 0 })
    G = ref_refused(G, "a reference past its lifetime", dead.stored, dead.reference, at, "expired at")
    G = ref_refused(G, "no claim held at all", nothing, cr.reference, at, "no claim is held under that reference")

    print ""
    print "-- THE BOUNDARY: NO CLIENT SECRET WHERE AN APPLICATION CAN SEE IT --"
    ' The authorization URL and the cookies are the only things `begin` gives an
    ' application to pass on, and the callback's answer the only thing
    ' `check_callback` does. tests/run_oidc.sh plants the secret into the URL in
    ' a copy of the library: these three lines must then say `found`.
    print "VERDICT secret-in-location " + found_in(b.location, secret)
    print "VERDICT secret-in-cookie " + found_in(c.value, secret)
    print "VERDICT secret-in-callback " + found_in(string(ok), secret)
    ' And the one place it belongs: the exchange, which is the authority's.
    tr = oidc.token_request(p, { code: ok.code, verifier: ok.verifier })
    G = same(G, "the exchange DOES carry it, because that is its job",
             contains(tr.body, "client_secret=" + secret), true)
    G = same(G, "  and repeats the registered redirect_uri", contains(tr.body, "redirect_uri="), true)
    G = same(G, "  and the PKCE verifier", contains(tr.body, "code_verifier=" + ok.verifier), true)
    G = same(G, "  as a form body", tr.headers["Content-Type"], "application/x-www-form-urlencoded")

    print ""
    print "-- WHAT THE TOKEN ENDPOINT ANSWERS --"
    r = oidc.token_response("{\"access_token\":\"at-1\",\"token_type\":\"Bearer\",\"id_token\":\"t\",\"expires_in\":3599}")
    G = same(G, "a bearer token is read", r.access_token, "at-1")
    G = same(G, "  with its id_token", r.id_token, "t")
    G = tr_refused(G, "a provider's own error is reported as one",
                   "{\"error\":\"invalid_grant\",\"error_description\":\"code used\"}",
                   "refused the exchange: invalid_grant: code used")
    G = tr_refused(G, "a response with no access_token", "{\"token_type\":\"Bearer\"}", "no access_token")
    G = tr_refused(G, "a token type that is not Bearer",
                   "{\"access_token\":\"a\",\"token_type\":\"mac\"}", "not Bearer")
    G = tr_refused(G, "an answer that is not JSON at all", "<html>503</html>", "not JSON")

    print ""
    print "-- GITHUB'S IDENTITY IS THE ACCOUNT ID, NEVER THE LOGIN --"
    gid = oidc.github_identity("{\"id\":4830291,\"login\":\"someone\",\"name\":\"A Person\",\"email\":null}",
                               "[{\"email\":\"old@x.test\",\"primary\":false,\"verified\":true}," +
                               " {\"email\":\"someone@x.test\",\"primary\":true,\"verified\":true}]")
    G = same(G, "the subject is the immutable account id", gid.subject, "4830291")
    G = same(G, "  the login is an attribute, not an identity", gid.attributes.login, "someone")
    G = same(G, "  and the primary verified address is the email", gid.email, "someone@x.test")
    G = same(G, "  said to be verified", gid.email_verified, true)
    unver = oidc.github_identity("{\"id\":7,\"login\":\"x\",\"email\":\"x@y.test\"}",
                                 "[{\"email\":\"x@y.test\",\"primary\":true,\"verified\":false}]")
    G = same(G, "an unverified address is not called verified", unver.email_verified, false)

    print ""
    print "-- AND AN ID TOKEN'S CLAIMS AS THE SAME SHAPE --"
    idn = oidc.identity_from_claims({ iss: "https://issuer.test", sub: "u-9",
                                      email: "u9@issuer.test", email_verified: true,
                                      name: "Niner" })
    G = same(G, "the issuer and subject are the identity", idn.issuer + "/" + idn.subject,
             "https://issuer.test/u-9")
    G = same(G, "  with the name as an attribute", idn.attributes.name, "Niner")

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' A case the SUITE judges, not this file: printed as a verdict so the same
' fixture can be run against a deliberately broken copy of the library.
function verdict( what, txn, c )
    on error goto next
    r = oidc.check_callback(txn, c)
    if error then
        m = error.message
        error.clear()
        on error stop
        return "VERDICT " + what + " refused -- " + m
    end if
    on error stop
    return "VERDICT " + what + " completed"
end function

function found_in( haystack, needle )
    if contains(haystack, needle) then
        return "found"
    end if
    return "absent"
end function

function refused( G, what, txn, c, wanted )
    g = G
    on error goto next
    r = oidc.check_callback(txn, c)
    if error then
        m = error.message
        error.clear()
        on error stop
        return judge(g, what, m, wanted)
    end if
    on error stop
    print "  FAIL " + what + ": ACCEPTED, and must not be"
    g.failed = g.failed + 1
    return g
end function

function ref_refused( G, what, stored, presented, at, wanted )
    g = G
    on error goto next
    claim = oidc.check_claim_reference(stored, presented, at)
    if error then
        m = error.message
        error.clear()
        on error stop
        return judge(g, what, m, wanted)
    end if
    on error stop
    print "  FAIL " + what + ": ACCEPTED, and must not be"
    g.failed = g.failed + 1
    return g
end function

function tr_refused( G, what, text, wanted )
    g = G
    on error goto next
    r = oidc.token_response(text)
    if error then
        m = error.message
        error.clear()
        on error stop
        return judge(g, what, m, wanted)
    end if
    on error stop
    print "  FAIL " + what + ": ACCEPTED, and must not be"
    g.failed = g.failed + 1
    return g
end function

function judge( G, what, message, wanted )
    g = G
    if contains(message, wanted) then
        print "  ok   " + what + " -- refused: " + message
        g.passed = g.passed + 1
    else
        print "  FAIL " + what + ": refused for the wrong reason: " + message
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
