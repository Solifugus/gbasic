' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' oidc -- the OAuth 2.0 / OpenID Connect CLIENT's protocol, and nothing else.
'
' docs/identity_1_1_design.md is the contract; §10 is why this library is
' INTERNAL TO THE AUTHORITY rather than something an application loads. An
' application that performed its own exchange would hold the client secret and
' would be the place validation happened, which is exactly what the authority
' exists to prevent.
'
' EVERY FUNCTION HERE IS PURE. No storage, no network, no clock of its own: a
' caller passes the metadata, the keys and the instant. That is what makes the
' validation testable against the specification's own vectors instead of
' against a live provider, and it is why `keys` arrives already decoded -- the
' authority fetches a JWKS, bounds its cache and decides when to refresh (§9),
' and this library only ever judges what it is handed.
'
' THE DEFECTS THIS EXISTS TO PREVENT ARE NOT NOVEL. They are the ones RFC 9700
' and OIDC Core §3.1.3.7 name: a token signed with an algorithm the verifier did
' not choose, a token meant for somebody else, a replayed one, and an ACCESS
' token presented where an ID token belongs. Each is refused by its own branch
' with its own message, and tests/run_oidc.sh plants each one.
library oidc

    ' The algorithms a token may be signed with. "none" is not absent by
    ' oversight: a verifier that consults the header's `alg` and then trusts it
    ' is the algorithm-confusion bug, so the permitted set is the CALLER's and
    ' the header is only ever checked against it.
    ' RS384 IS ABSENT ON PURPOSE, and it was the oracle tier that said so: this
    ' runtime's `rsa_verify` takes sha256, sha512 and sha1, so a verifier
    ' advertising RS384 would refuse a correctly signed RS384 token with a
    ' message about its own argument rather than about the token. A verifier
    ' accepts exactly what it can verify. (Filed as a runtime enhancement in
    ' docs/identity_1_1_design.md §15; the day rsa_verify takes sha384, this
    ' list gains a member and the oracle's RS384 case changes side.)
    '
    ' ES256/384/512 need no digest argument: `ecdsa_verify` fixes the hash from
    ' the curve -- SHA-256 for p256, SHA-384 for p384, SHA-512 for p521 -- and
    ' JWA makes exactly the same pairing, so the two agree by construction.
    function algorithms()
        return ["RS256", "RS512", "ES256", "ES384", "ES512"]
    end function

    ' ---- PKCE (RFC 7636) ---------------------------------------------------
    ' The verifier is 32 random bytes as base64url, which is 43 characters --
    ' the length RFC 7636 §4.1 asks for, and well inside its 43-128 range.
    function pkce()
        v = base64url_encode(random_bytes(32))
        return { verifier: v, challenge: challenge_for(v), method: "S256" }
    end function

    ' Separated so a test can put RFC 7636 Appendix B's own verifier through it.
    function challenge_for(verifier)
        if not is_string(verifier) then
            error "oidc: a PKCE verifier is text"
        end if
        return base64url_encode(sha256(verifier))
    end function

    ' ---- the authorization request ----------------------------------------
    ' `p` is the provider record the AUTHORITY holds (§9a's `providers:`), never
    ' one an application assembled.
    function authorization_url(p, q)
        _need(p, ["authorization_endpoint", "client_id", "redirect_uri"], "provider")
        _need(q, ["state", "challenge"], "request")
        url = p.authorization_endpoint
        sep = "?"
        if contains(url, "?") then
            sep = "&"
        end if
        parts = ["response_type=code",
                 "client_id=" + _percent(p.client_id),
                 "redirect_uri=" + _percent(p.redirect_uri),
                 "state=" + _percent(q.state),
                 "code_challenge=" + _percent(q.challenge),
                 "code_challenge_method=S256"]
        if has(p, "scopes") then
            append(parts, "scope=" + _percent(join(p.scopes, " ")))
        end if
        ' A nonce is OIDC's, not OAuth's: GitHub has no ID token to bind one to.
        if has(q, "nonce") then
            if q.nonce != "" then
                append(parts, "nonce=" + _percent(q.nonce))
            end if
        end if
        return url + sep + join(parts, "&")
    end function

    ' ---- the ID token ------------------------------------------------------
    ' Answers the claims, or raises. `expect` carries what the authority knows
    ' and this library must not guess: { issuer, audience, nonce, keys, at }
    ' and optionally { algorithms, skew }. `keys` is an array of
    ' { kid, alg, n, e } with n and e ALREADY base64url-decoded to bytes.
    function validate_id_token(token, expect)
        _need(expect, ["issuer", "audience", "keys", "at"], "expect")
        allowed = algorithms()
        if has(expect, "algorithms") then
            allowed = expect.algorithms
        end if
        skew = 0
        if has(expect, "skew") then
            skew = expect.skew
        end if

        parts = split(token, ".")
        if len(parts) != 3 then
            error "oidc: an ID token has three dot-separated parts, not " + len(parts)
        end if
        header = _part(parts[0], "header")
        claims = _part(parts[1], "claims")

        ' 1. the algorithm is the VERIFIER's choice, checked against the header.
        if not has(header, "alg") then
            error "oidc: the token header names no algorithm"
        end if
        if is_nothing(find(allowed, header.alg)) then
            error "oidc: algorithm '" + header.alg + "' is not permitted here; this verifier accepts " + join(allowed, ", ")
        end if
        if has(header, "typ") then
            if upper(header.typ) != "JWT" then
                error "oidc: the token header says typ '" + header.typ + "', not JWT"
            end if
        end if

        ' 2. the key. A `kid` names one; without it there must be exactly one,
        ' because picking for the token is picking what it told us to pick.
        key = _key_for(expect.keys, header)

        ' 3. the signature, over the first two parts exactly as they arrived.
        signing_input = parts[0] + "." + parts[1]
        sig = base64url_decode(parts[2])
        if not _verify(key, header.alg, signing_input, sig) then
            error "oidc: the token's signature does not verify"
        end if

        ' 4. who issued it, and for whom. An ACCESS token presented here fails
        ' at one of these three: it is not for us, or it has no subject.
        if not has(claims, "iss") then
            error "oidc: the token names no issuer"
        end if
        if claims.iss != expect.issuer then
            error "oidc: the token was issued by '" + claims.iss + "', not '" + expect.issuer + "'"
        end if
        if not has(claims, "sub") then
            error "oidc: the token names no subject; an access token is not an ID token"
        end if
        if not _audience_ok(claims, expect.audience) then
            error "oidc: the token's audience is not '" + expect.audience + "'; an access token is not an ID token"
        end if
        ' azp: required by OIDC Core §2 when there is more than one audience.
        if is_array(claims["aud"]) then
            if len(claims.aud) > 1 then
                if not has(claims, "azp") then
                    error "oidc: the token has several audiences and no azp"
                end if
                if claims.azp != expect.audience then
                    error "oidc: the token's azp is '" + claims.azp + "', not '" + expect.audience + "'"
                end if
            end if
        end if

        ' 5. when. `at` is the authority's instant, never this library's.
        now_epoch = to_epoch(expect.at)
        if not has(claims, "exp") then
            error "oidc: the token has no expiry"
        end if
        if not is_number(claims.exp) then
            error "oidc: the token's expiry is not a number of seconds"
        end if
        if claims.exp + skew <= now_epoch then
            error "oidc: the token expired at " + string(from_epoch(claims.exp))
        end if
        if has(claims, "nbf") then
            if is_number(claims.nbf) then
                if claims.nbf - skew > now_epoch then
                    error "oidc: the token is not valid until " + string(from_epoch(claims.nbf))
                end if
            end if
        end if

        ' 6. the nonce, which is what ties this token to OUR request.
        if has(expect, "nonce") then
            if expect.nonce != "" then
                if not has(claims, "nonce") then
                    error "oidc: the token carries no nonce, and this request made one"
                end if
                if not byte_equal(claims.nonce, expect.nonce) then
                    error "oidc: the token's nonce is not this request's"
                end if
            end if
        end if
        return claims
    end function

    ' ---- the pieces --------------------------------------------------------

    function _part(piece, which)
        on error goto next
        raw = base64url_decode(piece)
        if error then
            error.clear()
            on error stop
            error "oidc: the token's " + which + " is not base64url"
        end if
        on error stop
        r = try_decode(raw)
        if not r.ok then
            error "oidc: the token's " + which + " is not JSON: " + r.message
        end if
        if not is_record(r.value) then
            error "oidc: the token's " + which + " is not a JSON object"
        end if
        return r.value
    end function

    function _key_for(ks, header)
        if not is_array(ks) then
            error "oidc: `keys` is an array of verifying keys"
        end if
        if len(ks) = 0 then
            error "oidc: no verifying key was supplied for this issuer"
        end if
        if has(header, "kid") then
            for each k in ks
                if k["kid"] = header.kid then
                    return k
                end if
            next
            error "oidc: no verifying key has the token's kid '" + header.kid + "'"
        end if
        if len(ks) != 1 then
            error "oidc: the token names no kid and " + len(ks) + " keys were supplied; which one it meant is not ours to guess"
        end if
        return ks[0]
    end function

    function _verify(key, alg, signing_input, sig)
        if starts_with(alg, "RS") then
            if not has(key, "n") then
                error "oidc: the key for '" + alg + "' is not an RSA key; it has no modulus"
            end if
            digest = "sha256"
            if ends_with(alg, "512") then
                digest = "sha512"
            end if
            return rsa_verify({ n: key.n, e: key.e }, signing_input, sig, digest)
        end if
        if starts_with(alg, "ES") then
            if not has(key, "curve") then
                error "oidc: the key for '" + alg + "' is not an EC key; it names no curve"
            end if
            ' JWA §3.4 pairs each ES algorithm with ONE curve, so a P-256 key
            ' offered for ES512 is a mismatch and not a longer hash: refuse it
            ' here rather than let the curve quietly choose the digest.
            want = _curve_for(alg)
            if key.curve != want then
                error "oidc: '" + alg + "' is signed on " + want + ", and this key is on " + key.curve
            end if
            ' A JWS ECDSA signature is r and s CONCATENATED at the curve's fixed
            ' width (RFC 7515 §3.3), not the DER sequence OpenSSL hands out.
            n = byte_count(sig)
            if mod(n, 2) != 0 then
                error "oidc: an ECDSA signature is r and s of equal width, and this one is " + n + " bytes"
            end if
            half = n / 2
            return ecdsa_verify(key, signing_input,
                                { r: byte_slice(sig, 0, half),
                                  s: byte_slice(sig, half, half) })
        end if
        error "oidc: no verifier for algorithm '" + alg + "'"
    end function

    function _curve_for(alg)
        if alg = "ES256" then
            return "p256"
        end if
        if alg = "ES384" then
            return "p384"
        end if
        if alg = "ES512" then
            return "p521"
        end if
        error "oidc: no curve for algorithm '" + alg + "'"
    end function

    function _audience_ok(claims, audience)
        a = claims["aud"]
        if is_string(a) then
            return byte_equal(a, audience)
        end if
        if is_array(a) then
            for each one in a
                if is_string(one) then
                    if byte_equal(one, audience) then
                        return true
                    end if
                end if
            next
            return false
        end if
        return false
    end function

    ' Percent-encoding (RFC 3986 §2.3's unreserved set). gBASIC has
    ' base64url_encode but no percent encoder, so this is the library's own --
    ' BYTE by byte, through byte_slice, because `chr` of a byte above 0x7F
    ' would make a codepoint and UTF-8 encode it into two.
    function _percent(s)
        out = ""
        n = byte_count(s)
        for i = 0 to n - 1
            one = byte_slice(s, i, 1)
            b = byte_at(s, i)
            keep = false
            if b >= 65 and b <= 90 then keep = true
            if b >= 97 and b <= 122 then keep = true
            if b >= 48 and b <= 57 then keep = true
            if b = 45 or b = 46 or b = 95 or b = 126 then keep = true
            if keep then
                out = out + one
            else
                out = out + "%" + upper(hex_encode(one))
            end if
        next
        return out
    end function

    ' Every record this library takes is checked by name, so a caller that
    ' forgets a field is told which, in the convention otp.bas set.
    function _need(r, fields, what)
        if not is_record(r) then
            error "oidc: `" + what + "` is a record, and this one is " + type(r)
        end if
        for each f in fields
            if not has(r, f) then
                error "oidc: `" + what + "` needs " + f + "; it takes " + join(fields, ", ")
            end if
        next
        return nothing
    end function


    ' ---- the issuer's own metadata ----------------------------------------
    ' The discovery document, judged. The caller fetched it (the network is the
    ' authority's); what matters here is that the document is not taken on its
    ' own word: a document is only ever read for an issuer the authority already
    ' configured as trusted, and the `issuer` INSIDE it must be that issuer, or
    ' a provider could hand us somebody else's endpoints (OIDC Discovery §4.3).
    function metadata( text, issuer )
        d = _json(text, "discovery document")
        for each f in ["issuer", "authorization_endpoint", "token_endpoint", "jwks_uri"]
            if not has(d, f) then
                error "oidc: the discovery document has no " + f
            end if
        next
        if not byte_equal(d.issuer, issuer) then
            error "oidc: the discovery document says its issuer is '" + d.issuer + "', not the '" + issuer + "' it was fetched for"
        end if
        for each f in ["authorization_endpoint", "token_endpoint", "jwks_uri"]
            if not starts_with(lower(d[f]), "https://") then
                error "oidc: the " + f + " is not https: '" + d[f] + "'"
            end if
        next
        m = { issuer: d.issuer,
              authorization_endpoint: d.authorization_endpoint,
              token_endpoint: d.token_endpoint,
              jwks_uri: d.jwks_uri }
        if has(d, "userinfo_endpoint") then
            m.userinfo_endpoint = d.userinfo_endpoint
        end if
        return m
    end function

    ' A JWKS read into verifying keys, with n and e DECODED here so that
    ' validate_id_token never does base64 on a key -- the decode's refusal
    ' belongs where the document is read, not where a token is judged.
    function keys_from_jwks( text )
        d = _json(text, "JWKS")
        if not has(d, "keys") then
            error "oidc: the JWKS has no keys"
        end if
        if not is_array(d.keys) then
            error "oidc: the JWKS's keys is not an array"
        end if
        out = []
        for each k in d.keys
            if is_record(k) then
                if _signing_key(k) then
                    vk = _jwk(k)
                    if has(k, "kid") then
                        vk.kid = k.kid
                    end if
                    append(out, vk)
                end if
            end if
        next
        if len(out) = 0 then
            error "oidc: the JWKS has no signing key this verifier can use"
        end if
        return out
    end function

    ' An RSA key is its modulus and exponent; an EC key is the curve and the
    ' UNCOMPRESSED point, which is what `ecdsa_verify` takes -- 0x04 then X then
    ' Y (SEC 1 §2.3.3). Both are decoded here, where the document is read.
    function _jwk( k )
        if k.kty = "RSA" then
            vk = { n: base64url_decode(k.n), e: base64url_decode(k.e), alg: "RS256" }
            if has(k, "alg") then
                vk.alg = k.alg
            end if
            return vk
        end if
        curve = _curve_named(k.crv)
        point = chr(4) + base64url_decode(k.x) + base64url_decode(k.y)
        vk = { curve: curve, public: point, alg: _alg_for_curve(curve) }
        if has(k, "alg") then
            vk.alg = k.alg
        end if
        return vk
    end function

    function _curve_named( crv )
        if crv = "P-256" then
            return "p256"
        end if
        if crv = "P-384" then
            return "p384"
        end if
        if crv = "P-521" then
            return "p521"
        end if
        error "oidc: curve '" + crv + "' is not one this verifier knows"
    end function

    function _alg_for_curve( curve )
        if curve = "p256" then
            return "ES256"
        end if
        if curve = "p384" then
            return "ES384"
        end if
        return "ES512"
    end function

    ' Which entries of a JWKS are verifying keys at all. `use: "enc"` is an
    ' encryption key and verifying with it is a category error; a `kty` this
    ' build has no verifier for is passed over rather than refused, because a
    ' provider publishing one alongside a usable key is not an error.
    function _signing_key( k )
        if not has(k, "kty") then
            return false
        end if
        if has(k, "use") then
            if k.use != "sig" then
                return false
            end if
        end if
        if k.kty = "RSA" then
            return has(k, "n") and has(k, "e")
        end if
        if k.kty = "EC" then
            if not has(k, "crv") then
                return false
            end if
            if is_nothing(find(["P-256", "P-384", "P-521"], k.crv)) then
                return false
            end if
            return has(k, "x") and has(k, "y")
        end if
        return false
    end function

    ' ---- the code exchange -------------------------------------------------
    ' THE ONLY FUNCTION HERE THAT TAKES A CLIENT SECRET, and the reason §10
    ' puts this library inside the authority: an application that called it
    ' would hold the secret. tests/run_oidc.sh's boundary tier asserts that no
    ' other function names one.
    function token_request( p, q )
        _need(p, ["token_endpoint", "client_id", "redirect_uri"], "provider")
        _need(q, ["code", "verifier"], "request")
        body = ["grant_type=authorization_code",
                "code=" + _percent(q.code),
                "redirect_uri=" + _percent(p.redirect_uri),
                "client_id=" + _percent(p.client_id),
                "code_verifier=" + _percent(q.verifier)]
        if has(p, "client_secret") then
            if p.client_secret != "" then
                append(body, "client_secret=" + _percent(p.client_secret))
            end if
        end if
        return { url: p.token_endpoint, method: "POST",
                 headers: { "Content-Type": "application/x-www-form-urlencoded",
                            "Accept": "application/json" },
                 body: join(body, "&") }
    end function

    ' The exchange's answer. An `error` here is the provider's own refusal and
    ' is reported as such rather than as a missing field.
    function token_response( text )
        d = _json(text, "token response")
        if has(d, "error") then
            m = string(d.error)
            if has(d, "error_description") then
                m = m + ": " + string(d.error_description)
            end if
            error "oidc: the token endpoint refused the exchange: " + m
        end if
        if not has(d, "access_token") then
            error "oidc: the token response carries no access_token"
        end if
        if has(d, "token_type") then
            if lower(d.token_type) != "bearer" then
                error "oidc: the token response is of type '" + d.token_type + "', not Bearer"
            end if
        end if
        r = { access_token: d.access_token, id_token: "" }
        if has(d, "id_token") then
            r.id_token = d.id_token
        end if
        if has(d, "refresh_token") then
            r.refresh_token = d.refresh_token
        end if
        if has(d, "expires_in") then
            r.expires_in = d.expires_in
        end if
        return r
    end function

    ' ---- the login transaction, and its browser binding (§8) ---------------
    ' Answers what the authority STORES, where it sends the browser, and the
    ' cookie that binds the two. The transaction keeps only the HASH of the
    ' binding value, so a reader of the authority's storage cannot complete a
    ' login -- the same discipline a password verifier has.
    function begin( p, q )
        _need(p, ["authorization_endpoint", "client_id", "redirect_uri"], "provider")
        _need(q, ["at"], "request")
        life = 600
        if has(q, "lifetime") then
            life = q.lifetime
        end if
        pk = pkce()
        state = base64url_encode(random_bytes(32))
        binding = base64url_encode(random_bytes(32))
        ' A nonce belongs to an ID token. GitHub is OAuth and issues none, so
        ' asking for one there would be asking for a field nothing can bind.
        nonce = ""
        if _opt(p, "flow", "oidc") = "oidc" then
            nonce = base64url_encode(random_bytes(32))
        end if
        txn = { state: state, nonce: nonce, verifier: pk.verifier,
                binding: _hash(binding),
                redirect_uri: p.redirect_uri,
                provider: _opt(p, "name", ""),
                return_to: _opt(q, "return_to", ""),
                operation: _opt(q, "operation", "authenticate"),
                expires: to_epoch(q.at) + life,
                consumed: false }
        loc = authorization_url(p, { state: state, challenge: pk.challenge, nonce: nonce })
        ' SameSite=Lax, not Strict: the callback is a top-level navigation from
        ' the provider and Strict drops the cookie on it (§8). A decision with
        ' a reason, which is why the suite asserts the attribute.
        cookie = { name: "txn", value: binding, path: "/", http_only: true,
                   secure: true, same_site: "Lax", max_age: life }
        return { transaction: txn, location: loc, cookies: [cookie] }
    end function

    ' The callback, judged against the stored transaction. `c` carries what the
    ' request had -- { state, code, error, binding, at } -- where `binding` is
    ' the txn cookie's value, or "" when the browser sent none.
    '
    ' THE ORDER IS DELIBERATE: the state names the transaction, so a callback
    ' whose state does not match is refused before anything about this
    ' transaction is revealed; the binding is checked IN ADDITION, never
    ' instead (§8), which is what the suite's control measures by removing it.
    function check_callback( txn, c )
        _need(txn, ["state", "binding", "expires", "consumed"], "transaction")
        _need(c, ["at"], "callback")
        if has(c, "error") then
            if c.error != "" then
                error "oidc: the provider refused the authorization: " + string(c.error)
            end if
        end if
        if not has(c, "state") then
            error "oidc: the callback carries no state"
        end if
        if not byte_equal(c.state, txn.state) then
            error "oidc: the callback's state is not this transaction's"
        end if
        if txn.consumed then
            error "oidc: this login transaction has already been completed"
        end if
        if to_epoch(c.at) >= txn.expires then
            error "oidc: this login transaction expired at " + string(from_epoch(txn.expires))
        end if
        if _opt(c, "binding", "") = "" then
            error "oidc: the callback carries no txn cookie; this browser did not begin this login"
        end if
        if not byte_equal(_hash(c.binding), txn.binding) then
            error "oidc: the txn cookie is another browser's; this browser did not begin this login"
        end if
        if not has(c, "code") then
            error "oidc: the callback carries no authorization code"
        end if
        return { code: c.code, verifier: txn.verifier, nonce: txn.nonce,
                 redirect_uri: txn.redirect_uri, return_to: txn.return_to }
    end function

    ' Single use is a property of the STORED transaction, so marking it is a
    ' value the authority writes back -- this library holds nothing.
    function consume( txn )
        t = txn
        t.consumed = true
        return t
    end function

    ' ---- the claim reference (§9b) -----------------------------------------
    ' A verified external claim is handed to an application as a REFERENCE, not
    ' as a record: a record could be assembled by the application, and then the
    ' validation above would be decoration. The authority stores the claim
    ' under the reference's HASH and answers the reference once.
    function claim_reference( q )
        _need(q, ["claim", "at"], "request")
        life = 120
        if has(q, "lifetime") then
            life = q.lifetime
        end if
        r = base64url_encode(random_bytes(32))
        return { reference: r,
                 stored: { hash: _hash(r), claim: q.claim,
                           expires: to_epoch(q.at) + life, consumed: false } }
    end function

    ' The store's key for a presented reference. The authority looks a claim up
    ' by this, so what it holds is never the credential itself.
    function reference_hash( r )
        return _hash(r)
    end function

    function check_claim_reference( stored, presented, at )
        if is_nothing(stored) then
            error "oidc: no claim is held under that reference"
        end if
        _need(stored, ["hash", "claim", "expires", "consumed"], "stored claim")
        if not byte_equal(_hash(presented), stored.hash) then
            error "oidc: that is not the reference this claim was issued under"
        end if
        if stored.consumed then
            error "oidc: that claim reference has already been used"
        end if
        if to_epoch(at) >= stored.expires then
            error "oidc: that claim reference expired at " + string(from_epoch(stored.expires))
        end if
        return stored.claim
    end function

    ' ---- the two providers 1.1 ships ---------------------------------------
    ' Metadata only: no secret, no endpoint an authority has not configured.
    ' Everything else about a provider -- client_id, client_secret, the exact
    ' registered redirect_uri -- comes from the authority's configuration (§9a).
    function google()
        return { name: "google", flow: "oidc",
                 issuer: "https://accounts.google.com",
                 discovery: "https://accounts.google.com/.well-known/openid-configuration",
                 scopes: ["openid", "email", "profile"] }
    end function

    ' GitHub is OAuth 2.0 and issues no ID token, so there is nothing to
    ' validate a signature on: the identity comes from an authenticated call to
    ' the user endpoint, made by the AUTHORITY with the access token. The scopes
    ' are a login's and no more -- no repository scope (§10).
    function github()
        return { name: "github", flow: "oauth",
                 issuer: "https://github.com",
                 authorization_endpoint: "https://github.com/login/oauth/authorize",
                 token_endpoint: "https://github.com/login/oauth/access_token",
                 userinfo_endpoint: "https://api.github.com/user",
                 emails_endpoint: "https://api.github.com/user/emails",
                 scopes: ["read:user", "user:email"] }
    end function

    ' An ID token's claims as the claim record the authority stores.
    function identity_from_claims( claims )
        _need(claims, ["iss", "sub"], "claims")
        return { issuer: claims.iss,
                 subject: string(claims.sub),
                 email: _opt(claims, "email", ""),
                 email_verified: _opt(claims, "email_verified", false),
                 attributes: { name: _opt(claims, "name", ""),
                               picture: _opt(claims, "picture", "") } }
    end function

    ' GitHub's user endpoint, and its emails endpoint when the scope allowed
    ' one. THE ACCOUNT ID IS THE IDENTITY, never the login: a login can be
    ' changed and the old one taken by somebody else, so an account bound by
    ' login would hand that person the first account.
    function github_identity( user_text, emails_text )
        u = _json(user_text, "GitHub user")
        if not has(u, "id") then
            error "oidc: GitHub's user endpoint answered no id"
        end if
        email = _opt(u, "email", "")
        verified = false
        if emails_text != "" then
            es = _json(emails_text, "GitHub emails")
            if is_array(es) then
                for each one in es
                    if is_record(one) then
                        if _opt(one, "primary", false) then
                            if _opt(one, "verified", false) then
                                email = _opt(one, "email", email)
                                verified = true
                            end if
                        end if
                    end if
                next
            end if
        end if
        return { issuer: "https://github.com",
                 subject: string(u.id),
                 email: email,
                 email_verified: verified,
                 attributes: { login: _opt(u, "login", ""),
                               name: _opt(u, "name", "") } }
    end function

    ' ---- more pieces -------------------------------------------------------

    function _json( text, what )
        r = try_decode(text)
        if not r.ok then
            error "oidc: the " + what + " is not JSON: " + r.message
        end if
        return r.value
    end function

    function _hash( s )
        return base64url_encode(sha256(s))
    end function

    function _opt( r, field, instead )
        if not is_record(r) then
            return instead
        end if
        if not has(r, field) then
            return instead
        end if
        if is_nothing(r[field]) then
            return instead
        end if
        return r[field]
    end function

end library
