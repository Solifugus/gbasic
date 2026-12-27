' ID-token validation, judged by hand against OIDC Core §3.1.3.7 and RFC 9700.
'
' Every token here is BUILT in this file from a key made in this file, so the
' tier needs no provider and no network: what is being tested is the verifier's
' judgement, and a live issuer would only ever hand it valid tokens. The
' attacks are the point -- an algorithm the verifier did not choose, a token for
' somebody else, a replayed nonce, and an access token where an ID token
' belongs -- so each is assembled deliberately and must be refused BY NAME.
load oidc

program main( args )
    G = { passed: 0, failed: 0 }
    k = rsa_keypair(2048)
    pub = rsa_public(k)
    other = rsa_keypair(2048)
    keys = [{ kid: "k1", alg: "RS256", n: pub.n, e: pub.e }]
    at = now()
    base = { iss: "https://issuer.example", sub: "u-1", aud: "client-1",
             exp: to_epoch(at) + 300, iat: to_epoch(at), nonce: "n-1" }
    expect = { issuer: "https://issuer.example", audience: "client-1",
               nonce: "n-1", keys: keys, at: at }

    print "-- A VALID TOKEN --"
    t = signed(k, { alg: "RS256", typ: "JWT", kid: "k1" }, base)
    G = accepted(G, "a correctly signed token is accepted", t, expect, "u-1")

    print ""
    print "-- WHAT MUST BE REFUSED, AND BY NAME --"
    G = refused(G, "two parts instead of three", "a.b", expect, "three dot-separated parts")

    h = { alg: "none", typ: "JWT", kid: "k1" }
    G = refused(G, "alg none", unsigned(h, base), expect, "is not permitted here")

    h = { alg: "HS256", typ: "JWT", kid: "k1" }
    si = base64url_encode(json_encode(h)) + "." + base64url_encode(json_encode(base))
    hmacked = si + "." + base64url_encode(hmac_sha256(pub.n, si))
    G = refused(G, "HS256 signed with the public key as the secret", hmacked, expect, "is not permitted here")

    t = signed(other, { alg: "RS256", typ: "JWT", kid: "k1" }, base)
    G = refused(G, "signed by another key", t, expect, "signature does not verify")

    t = signed(k, { alg: "RS256", typ: "JWT", kid: "nope" }, base)
    G = refused(G, "a kid no supplied key has", t, expect, "no verifying key has the token's kid")

    G = refused(G, "another issuer", tweak(k, base, "iss", "https://evil.example"), expect, "was issued by")
    G = refused(G, "another audience", tweak(k, base, "aud", "someone-else"), expect, "audience is not")
    G = refused(G, "another nonce", tweak(k, base, "nonce", "n-2"), expect, "nonce is not this request's")
    G = refused(G, "already expired", tweak(k, base, "exp", to_epoch(at) - 1), expect, "expired at")
    G = refused(G, "not yet valid", tweak(k, base, "nbf", to_epoch(at) + 600), expect, "not valid until")

    ' An access token: the shape a resource server's token has -- our issuer,
    ' but an audience that is not us, and typically no subject of ours.
    acc = { iss: "https://issuer.example", aud: "https://api.example",
            exp: to_epoch(at) + 300, scope: "read" }
    G = refused(G, "an ACCESS token where an ID token belongs", signed(k, { alg: "RS256", typ: "JWT", kid: "k1" }, acc), expect, "names no subject")

    multi = { iss: "https://issuer.example", sub: "u-1",
              aud: ["client-1", "client-2"], exp: to_epoch(at) + 300 }
    G = refused(G, "several audiences and no azp", signed(k, { alg: "RS256", typ: "JWT", kid: "k1" }, multi), expect, "no azp")

    print ""
    print "-- PKCE, RFC 7636 APPENDIX B'S OWN VECTOR --"
    c = oidc.challenge_for("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk")
    G = same(G, "the challenge is the spec's", c, "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM")
    p = oidc.pkce()
    G = same(G, "a generated verifier is 43 characters", len(p.verifier), 43)
    G = same(G, "  and its challenge is its own digest", p.challenge, oidc.challenge_for(p.verifier))
    G = same(G, "  and the method is S256", p.method, "S256")

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

function signed( k, header, claims )
    si = base64url_encode(json_encode(header)) + "." + base64url_encode(json_encode(claims))
    return si + "." + base64url_encode(rsa_sign(k, si, "sha256"))
end function

function unsigned( header, claims )
    return base64url_encode(json_encode(header)) + "." + base64url_encode(json_encode(claims)) + "."
end function

function tweak( k, claims, field, value )
    c = claims
    c[field] = value
    return signed(k, { alg: "RS256", typ: "JWT", kid: "k1" }, c)
end function

function accepted( G, what, token, expect, want_sub )
    g = G
    on error goto next
    c = oidc.validate_id_token(token, expect)
    if error then
        print "  FAIL " + what + ": " + error.message
        g.failed = g.failed + 1
        return g
    end if
    if c.sub != want_sub then
        print "  FAIL " + what + ": sub was " + c.sub
        g.failed = g.failed + 1
        return g
    end if
    print "  ok   " + what
    g.passed = g.passed + 1
    return g
end function

function refused( G, what, token, expect, wanted )
    g = G
    on error goto next
    c = oidc.validate_id_token(token, expect)
    if error then
        m = error.message
        if contains(m, wanted) then
            print "  ok   " + what + " -- refused: " + m
            g.passed = g.passed + 1
        else
            print "  FAIL " + what + ": refused for the wrong reason: " + m
            g.failed = g.failed + 1
        end if
        return g
    end if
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
