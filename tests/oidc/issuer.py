#!/usr/bin/env python3
# A fixture OpenID Provider, and an INDEPENDENT CLIENT for the same tokens.
#
# Two jobs, deliberately in one file:
#
#   1. It is the issuer. It makes an RSA key, writes a discovery document and a
#      JWKS exactly as a provider publishes them, and SIGNS REAL TOKENS with
#      `cryptography` -- so stdlib/oidc.bas is judging bytes it had no hand in
#      making, which is the whole point of an oracle.
#
#   2. It is an independent client. Every token it writes, it also verifies with
#      PyJWT (a library written by other people, for other reasons) and records
#      that verdict. tests/oidc/oracle_test.bas must reach the SAME verdict on
#      every token, or one of the two is wrong.
#
# AND IT PRODUCES THE ATTACKS. docs/identity_1_1_design.md §12: "The fixture
# issuer must be able to produce the attacks -- alg: "none", a token signed with
# the public key as an HMAC key, an access token offered as an ID token -- or
# the refusals are untested." A provider that only ever emits valid tokens
# measures one branch of a verifier.
#
# Where PyJWT and an OIDC client must legitimately disagree, the case says so in
# `oidc_only` with its reason: PyJWT is a JWT library and knows nothing of
# `azp`, which OIDC Core §2 requires once there is more than one audience.
import base64
import hashlib
import hmac
import json
import os
import sys
import time

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, padding, rsa
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature

import jwt  # PyJWT: the independent client


def b64u(raw: bytes) -> str:
    return base64.urlsafe_b64encode(raw).decode().rstrip("=")


def part(obj) -> str:
    return b64u(json.dumps(obj, separators=(",", ":"), sort_keys=True).encode())


ISSUER = "https://issuer.test"
CLIENT = "client-1"
NONCE = "n-oracle"


def main(outdir: str) -> int:
    os.makedirs(outdir, exist_ok=True)
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    pub = key.public_key().public_numbers()
    n_raw = pub.n.to_bytes((pub.n.bit_length() + 7) // 8, "big")
    e_raw = pub.e.to_bytes((pub.e.bit_length() + 7) // 8, "big")
    other = rsa.generate_private_key(public_exponent=65537, key_size=2048)

    discovery = {
        "issuer": ISSUER,
        "authorization_endpoint": ISSUER + "/authorize",
        "token_endpoint": ISSUER + "/token",
        "jwks_uri": ISSUER + "/jwks",
        "userinfo_endpoint": ISSUER + "/userinfo",
        "response_types_supported": ["code"],
        "subject_types_supported": ["public"],
        "id_token_signing_alg_values_supported": ["RS256", "RS384", "RS512"],
        "code_challenge_methods_supported": ["S256"],
    }
    # Four keys in one set, so resolving by `kid` is exercised rather than
    # assumed: a verifier that picks the only key cannot be wrong about which.
    ec_keys = {}
    ec_jwks = []
    for kid, curve, crv, coord in (("ec256", ec.SECP256R1(), "P-256", 32),
                                   ("ec384", ec.SECP384R1(), "P-384", 48),
                                   ("ec521", ec.SECP521R1(), "P-521", 66)):
        k = ec.generate_private_key(curve)
        nums = k.public_key().public_numbers()
        ec_keys[kid] = (k, coord)
        ec_jwks.append({"kty": "EC", "use": "sig", "kid": kid, "crv": crv,
                        "x": b64u(nums.x.to_bytes(coord, "big")),
                        "y": b64u(nums.y.to_bytes(coord, "big"))})
    jwks = {"keys": [{
        "kty": "RSA", "use": "sig", "alg": "RS256", "kid": "oracle-1",
        "n": b64u(n_raw), "e": b64u(e_raw),
    }] + ec_jwks}
    write(outdir, "discovery.json", discovery)
    write(outdir, "jwks.json", jwks)
    # A second document whose own `issuer` is somebody else's: OIDC Discovery
    # §4.3's check, which is the only thing standing between a configured
    # issuer and a provider handing over another issuer's endpoints.
    write(outdir, "discovery_wrong_issuer.json", dict(discovery, issuer="https://evil.test"))
    write(outdir, "discovery_plain_http.json",
          dict(discovery, token_endpoint="http://issuer.test/token"))
    write(outdir, "jwks_enc_only.json", {"keys": [dict(jwks["keys"][0], use="enc")]})

    now = int(time.time())
    base = {"iss": ISSUER, "sub": "oracle-subject", "aud": CLIENT,
            "exp": now + 600, "iat": now, "nonce": NONCE}

    cases = []

    def signed(name, claims, *, header=None, signer=None, alg="RS256",
               valid=True, why="", oidc_only="", digest=None):
        h = {"alg": alg, "typ": "JWT", "kid": "oracle-1"}
        if header:
            h.update(header)
        si = (part(h) + "." + part(claims)).encode()
        k = signer if signer is not None else key
        algo = digest or {"RS256": hashes.SHA256(), "RS384": hashes.SHA384(),
                          "RS512": hashes.SHA512()}[alg]
        sig = k.sign(si, padding.PKCS1v15(), algo)
        cases.append({"name": name, "token": si.decode() + "." + b64u(sig),
                      "valid": valid, "why": why, "oidc_only": oidc_only})

    def es(name, kid, alg, claims, *, valid=True, why="", oidc_only="",
           header=None):
        k, coord = ec_keys[kid]
        h = {"alg": alg, "typ": "JWT", "kid": kid}
        if header:
            h.update(header)
        si = (part(h) + "." + part(claims)).encode()
        md = {"ES256": hashes.SHA256(), "ES384": hashes.SHA384(),
              "ES512": hashes.SHA512()}[alg]
        r, sv = decode_dss_signature(k.sign(si, ec.ECDSA(md)))
        # A JWS ECDSA signature is r and s CONCATENATED at the curve's fixed
        # width (RFC 7515 §3.3), never OpenSSL's DER sequence.
        raw = r.to_bytes(coord, "big") + sv.to_bytes(coord, "big")
        cases.append({"name": name, "token": si.decode() + "." + b64u(raw),
                      "valid": valid, "why": why, "oidc_only": oidc_only})

    signed("a token signed by the issuer's own key", base)
    signed("RS512", base, alg="RS512")
    # RS384 is CORRECTLY SIGNED and must still be refused: this runtime's
    # rsa_verify takes no sha384, so stdlib/oidc.bas does not advertise RS384
    # and refuses it as an algorithm the verifier did not choose. PyJWT, which
    # has sha384, accepts it -- which is exactly why the case is recorded as a
    # known difference rather than left out.
    signed("RS384, correctly signed and deliberately not advertised", base,
           alg="RS384", valid=False, why="is not permitted here",
           oidc_only="PyJWT verifies RS384; this runtime's rsa_verify takes "
                     "sha256, sha512 and sha1, so the verifier does not offer it")
    es("ES256, on P-256", "ec256", "ES256", base)
    es("ES384, on P-384", "ec384", "ES384", base)
    es("ES512, on P-521", "ec521", "ES512", base)
    # MEASURED, not assumed: PyJWT accepts this. It maps ES256 to SHA-256 and
    # then verifies with whatever curve the key is on, where JWA §3.4 pairs
    # ES256 with P-256 and nothing else. stdlib/oidc.bas is the stricter of the
    # two here, and the difference is recorded rather than smoothed over.
    es("ES256 claimed over a P-384 key", "ec384", "ES256", base,
       valid=False, why="is signed on p256, and this key is on p384",
       oidc_only="PyJWT takes the digest from the alg and the curve from the "
                 "key, so it accepts a pairing JWA §3.4 does not define")
    es("ES256, signed and then the payload swapped", "ec256", "ES256", base,
       valid=False, why="signature does not verify")
    # ... and swap it: the signature stays, the claims do not.
    sw = cases[-1]
    head, _, tail = sw["token"].split(".")[0], None, sw["token"].split(".")[2]
    sw["token"] = head + "." + part(dict(base, sub="somebody-else")) + "." + tail
    signed("signed by a key the JWKS does not publish", base, signer=other,
           valid=False, why="signature does not verify")
    signed("a kid the JWKS does not publish", base, header={"kid": "nope"},
           valid=False, why="no verifying key has the token's kid")
    signed("another issuer", dict(base, iss="https://evil.test"),
           valid=False, why="was issued by")
    signed("another audience", dict(base, aud="someone-else"),
           valid=False, why="audience is not")
    signed("another nonce", dict(base, nonce="n-other"),
           valid=False, why="nonce is not this request's",
           oidc_only="a nonce is OIDC Core §3.1.3.7's binding of a token to a "
                     "request; PyJWT has no notion of one and accepts this")
    signed("expired", dict(base, exp=now - 1), valid=False, why="expired at")
    signed("not yet valid", dict(base, nbf=now + 600),
           valid=False, why="not valid until")

    # The three §12 names outright.
    unsigned_h = {"alg": "none", "typ": "JWT", "kid": "oracle-1"}
    cases.append({
        "name": 'alg "none", unsigned',
        "token": part(unsigned_h) + "." + part(base) + ".",
        "valid": False, "why": "is not permitted here", "oidc_only": "",
    })
    # The public key, as published in the JWKS, used as an HMAC SECRET. This is
    # algorithm confusion: every byte of it is public, so a verifier that reads
    # `alg` from the header and believes it has no secret left.
    hs_h = {"alg": "HS256", "typ": "JWT", "kid": "oracle-1"}
    si = (part(hs_h) + "." + part(base)).encode()
    mac = hmac.new(jwks["keys"][0]["n"].encode(), si, hashlib.sha256).digest()
    cases.append({
        "name": "HS256, signed with the published public key as the secret",
        "token": si.decode() + "." + b64u(mac),
        "valid": False, "why": "is not permitted here", "oidc_only": "",
    })
    # An ACCESS token: this issuer's, correctly signed, and for an API rather
    # than for us. Nothing about its signature is wrong; what is wrong is that
    # it is not an ID token, and a verifier that checks only the signature
    # cannot tell.
    signed("an ACCESS token offered as an ID token",
           {"iss": ISSUER, "aud": ISSUER + "/api", "exp": now + 600,
            "iat": now, "scope": "read", "client_id": CLIENT},
           valid=False, why="names no subject")

    signed("several audiences and no azp",
           {"iss": ISSUER, "sub": "oracle-subject", "aud": [CLIENT, "client-2"],
            "exp": now + 600, "iat": now, "nonce": NONCE},
           valid=False, why="no azp",
           oidc_only="PyJWT is a JWT library: azp is OIDC Core §2's, so it accepts this")
    signed("several audiences with the right azp",
           {"iss": ISSUER, "sub": "oracle-subject", "aud": [CLIENT, "client-2"],
            "azp": CLIENT, "exp": now + 600, "iat": now, "nonce": NONCE})

    # ---- the independent client's verdict on every one of them -------------
    # The key is resolved by `kid` through PyJWT'S OWN jwk-set API, not by this
    # script, so "a kid the JWKS does not publish" is PyJWT's refusal and not a
    # lookup written here to agree with ours.
    jwkset = jwt.PyJWKSet.from_dict(jwks)
    for c in cases:
        try:
            kid = jwt.get_unverified_header(c["token"]).get("kid")
            jwt.decode(
                c["token"], jwkset[kid].key,
                algorithms=["RS256", "RS384", "RS512",
                            "ES256", "ES384", "ES512"],
                audience=CLIENT, issuer=ISSUER,
                options={"require": ["exp", "iss", "aud", "sub"]},
            )
            c["pyjwt"] = True
            c["pyjwt_why"] = ""
        except Exception as exc:  # noqa: BLE001 -- the verdict is the point
            c["pyjwt"] = False
            c["pyjwt_why"] = f"{type(exc).__name__}: {exc}"

    write(outdir, "cases.json", {"issuer": ISSUER, "audience": CLIENT,
                                 "nonce": NONCE, "cases": cases})

    disagree = [c for c in cases
                if c["pyjwt"] != c["valid"] and not c["oidc_only"]]
    for c in disagree:
        print(f"ISSUER DISAGREES WITH PyJWT: {c['name']}: expected "
              f"{c['valid']}, PyJWT said {c['pyjwt']} ({c['pyjwt_why']})")
    print(f"issuer: {len(cases)} tokens, "
          f"{sum(1 for c in cases if c['valid'])} of them valid, "
          f"{sum(1 for c in cases if c['oidc_only'])} OIDC-only")
    return 1 if disagree else 0


def write(outdir, name, obj):
    with open(os.path.join(outdir, name), "w") as fh:
        json.dump(obj, fh, indent=1)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
