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
    function algorithms()
        return ["RS256", "RS384", "RS512", "ES256", "ES384", "ES512"]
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
        digest = "sha256"
        if ends_with(alg, "384") then
            digest = "sha384"
        end if
        if ends_with(alg, "512") then
            digest = "sha512"
        end if
        if starts_with(alg, "RS") then
            if not has(key, "n") then
                error "oidc: an RS key needs n and e"
            end if
            return rsa_verify({ n: key.n, e: key.e }, signing_input, sig, digest)
        end if
        if starts_with(alg, "ES") then
            return ecdsa_verify(key, signing_input, sig, digest)
        end if
        error "oidc: no verifier for algorithm '" + alg + "'"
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

end library
