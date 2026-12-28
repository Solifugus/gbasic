' The authorization request's encoding, printed for an external oracle.
'
' gBASIC has base64url_encode but NO percent encoder, so stdlib/oidc.bas
' carries its own (RFC 3986 §2.3's unreserved set, byte by byte). An encoder
' written here must therefore be judged by something that was not: this file
' prints what we encode each sample to, and tests/oidc/url_oracle.py compares
' every one against Python's urllib.parse.quote, which nobody here wrote.
load oidc

program main( args )
    samples = json_decode(read(join_path(args[0], "samples.json")))
    p = { authorization_endpoint: "https://issuer.test/authorize",
          client_id: "client-1", redirect_uri: "https://app.test/return" }
    i = 0
    for each s in samples
        url = oidc.authorization_url(p, { state: s, challenge: "C" })
        for each part in split(url, "&")
            if starts_with(part, "state=") then
                print string(i) + chr(9) + mid(part, 6, len(part) - 6)
            end if
        next
        i = i + 1
    next

    ' And the structure, judged here, where the published rule is plain.
    print "STRUCTURE"
    q = { state: "s-1", challenge: "c-1", nonce: "n-1" }
    full = { authorization_endpoint: "https://issuer.test/authorize?tenant=a",
             client_id: "client 1", redirect_uri: "https://app.test/return?x=1",
             scopes: ["openid", "email address"] }
    print oidc.authorization_url(full, q)
    print oidc.authorization_url(p, { state: "s-1", challenge: "c-1" })
end program
