' The oracle: documents and tokens made by tests/oidc/issuer.py, judged here.
'
' Nothing in this file assembles a token. The key, the signatures, the
' discovery document and the JWKS all come from python3's `cryptography`, and
' every verdict reached here is also reached independently by PyJWT -- so a
' defect would have to be present in two implementations written by different
' people, in the same direction, to go unseen.
'
' Where the two must legitimately differ, the case says so in `oidc_only` and
' prints the reason, because a disagreement silently allowed is a disagreement
' nobody will remember later. PyJWT is a JWT library; `nonce` and `azp` are
' OpenID Connect's, and it knows neither.
load oidc

program main( args )
    dir = args[0]
    G = { passed: 0, failed: 0 }

    print "-- THE DISCOVERY DOCUMENT --"
    m = oidc.metadata(read(join_path(dir, "discovery.json")), "https://issuer.test")
    G = same(G, "the token endpoint is the document's", m.token_endpoint, "https://issuer.test/token")
    G = same(G, "the jwks uri is the document's", m.jwks_uri, "https://issuer.test/jwks")
    G = refused(G, "a document whose own issuer is somebody else's",
                read(join_path(dir, "discovery_wrong_issuer.json")), "https://issuer.test",
                "not the 'https://issuer.test' it was fetched for")
    G = refused(G, "a token endpoint that is not https",
                read(join_path(dir, "discovery_plain_http.json")), "https://issuer.test",
                "is not https")

    print ""
    print "-- THE JWKS --"
    ks = oidc.keys_from_jwks(read(join_path(dir, "jwks.json")))
    G = same(G, "four signing keys, so a kid has to be resolved", len(ks), 4)
    G = same(G, "  the RSA key keeps its kid", ks[0].kid, "oracle-1")
    G = same(G, "  and 256 bytes of modulus, decoded here", byte_count(ks[0].n), 256)
    ' An EC key is the curve and the uncompressed point: 0x04, then X and Y at
    ' the curve's width -- 65 bytes for P-256, 133 for P-521.
    G = same(G, "  the P-256 key is on p256", ks[1].curve, "p256")
    G = same(G, "  its point is 0x04 and two 32-byte coordinates", byte_count(ks[1].public), 65)
    G = same(G, "  and the P-521 key's is two 66-byte ones", byte_count(ks[3].public), 133)
    on error goto next
    bad = oidc.keys_from_jwks(read(join_path(dir, "jwks_enc_only.json")))
    if error then
        if contains(error.message, "no signing key this verifier can use") then
            print "  ok   a JWKS of encryption keys only -- refused: " + error.message
            G.passed = G.passed + 1
        else
            print "  FAIL a JWKS of encryption keys only: wrong reason: " + error.message
            G.failed = G.failed + 1
        end if
        error.clear()
    else
        print "  FAIL a JWKS of encryption keys only: ACCEPTED"
        G.failed = G.failed + 1
    end if
    on error stop

    print ""
    print "-- EVERY TOKEN THE ISSUER WROTE, AND PyJWT'S VERDICT ON IT --"
    spec = json_decode(read(join_path(dir, "cases.json")))
    expect = { issuer: spec.issuer, audience: spec.audience, nonce: spec.nonce,
               keys: ks, at: now() }
    for each c in spec.cases
        G = judged(G, c, expect)
    next

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' One token, three verdicts: ours, what the issuer says it built, and PyJWT's.
function judged( G, c, expect )
    g = G
    on error goto next
    claims = oidc.validate_id_token(c.token, expect)
    message = ""
    accepted = true
    if error then
        accepted = false
        message = error.message
        error.clear()
    end if
    on error stop

    if accepted != c.valid then
        if c.valid then
            print "  FAIL " + c.name + ": refused a token the issuer signed correctly: " + message
        else
            print "  FAIL " + c.name + ": ACCEPTED, and the issuer built it to be refused"
        end if
        g.failed = g.failed + 1
        return g
    end if
    ' A refusal must be for the reason the attack is, not any reason at all.
    if not c.valid then
        if not contains(message, c.why) then
            print "  FAIL " + c.name + ": refused for the wrong reason: " + message
            g.failed = g.failed + 1
            return g
        end if
    end if
    ' And the independent client must have said the same, unless the case is
    ' one only an OIDC client can decide.
    if c.oidc_only = "" then
        if c.pyjwt != accepted then
            print "  FAIL " + c.name + ": PyJWT said " + string(c.pyjwt) + ", we said " + string(accepted)
            g.failed = g.failed + 1
            return g
        end if
        if accepted then
            print "  ok   " + c.name + " -- accepted, PyJWT too"
        else
            print "  ok   " + c.name + " -- refused: " + message
        end if
    else
        print "  ok   " + c.name + " -- refused: " + message
        print "         (PyJWT accepts it: " + c.oidc_only + ")"
    end if
    g.passed = g.passed + 1
    return g
end function

function refused( G, what, text, issuer, wanted )
    g = G
    on error goto next
    m = oidc.metadata(text, issuer)
    if error then
        msg = error.message
        error.clear()
        on error stop
        if contains(msg, wanted) then
            print "  ok   " + what + " -- refused: " + msg
            g.passed = g.passed + 1
        else
            print "  FAIL " + what + ": refused for the wrong reason: " + msg
            g.failed = g.failed + 1
        end if
        return g
    end if
    on error stop
    print "  FAIL " + what + ": ACCEPTED, and must not be"
    g.failed = g.failed + 1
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
