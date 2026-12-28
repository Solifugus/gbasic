#!/usr/bin/env python3
# A fixture OpenID Provider with a LIVE TOKEN ENDPOINT, for increment 2.
#
# Increment 1's oracle deliberately wrote its documents to disk, because
# fetching them is the authority's job and not the pure library's. That job is
# what increment 2 is, so here the endpoint is real: the authority posts a code
# exchange over loopback and gets back a signed ID token it has to verify.
#
# It serves two paths and nothing else:
#   POST /token     the code exchange. It CHECKS WHAT A PROVIDER CHECKS -- the
#                   client id, the client secret, the redirect_uri and the PKCE
#                   verifier against the challenge the authorization request
#                   carried -- so a defect in what the authority sends is a
#                   refusal here rather than a pass.
#   GET  /user      an OAuth provider's user endpoint, for the GitHub path.
#
# It prints its port on stdout so the suite never guesses one, and it signs
# with a key whose JWKS it writes beside the port.
import base64
import json
import os
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import parse_qs, urlparse

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import padding, rsa

ISSUER = "https://issuer.test"
CLIENT = "client-1"
SECRET = "the-client-secret"
REDIRECT = "https://app.test/auth/return"


def b64u(raw: bytes) -> str:
    return base64.urlsafe_b64encode(raw).decode().rstrip("=")


def part(obj) -> str:
    return b64u(json.dumps(obj, separators=(",", ":"), sort_keys=True).encode())


class Provider:
    def __init__(self):
        self.key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        pub = self.key.public_key().public_numbers()
        self.n = pub.n.to_bytes((pub.n.bit_length() + 7) // 8, "big")
        self.e = pub.e.to_bytes((pub.e.bit_length() + 7) // 8, "big")
        # code -> what the authorization request bound to it
        self.codes = {}
        self.exchanges = []

    def jwks(self):
        return {"keys": [{"kty": "RSA", "use": "sig", "alg": "RS256",
                          "kid": "fixture-1", "n": b64u(self.n), "e": b64u(self.e)}]}

    def id_token(self, nonce, subject="person-1", aud=CLIENT, iss=ISSUER):
        now = int(time.time())
        claims = {"iss": iss, "sub": subject, "aud": aud, "exp": now + 600,
                  "iat": now, "email": "person@issuer.test",
                  "email_verified": True, "name": "A Person"}
        if nonce:
            claims["nonce"] = nonce
        header = {"alg": "RS256", "typ": "JWT", "kid": "fixture-1"}
        si = (part(header) + "." + part(claims)).encode()
        sig = self.key.sign(si, padding.PKCS1v15(), hashes.SHA256())
        return si.decode() + "." + b64u(sig)


P = Provider()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def _send(self, code, obj, kind="application/json"):
        body = json.dumps(obj).encode() if kind == "application/json" else obj
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        path = urlparse(self.path).path
        if path != "/token":
            return self._send(404, {"error": "not_found"})
        n = int(self.headers.get("Content-Length", "0"))
        form = parse_qs(self.rfile.read(n).decode())
        got = {k: v[0] for k, v in form.items()}
        P.exchanges.append(got)
        # What a provider actually checks. A defect in what the authority sends
        # is refused here rather than quietly accepted.
        if got.get("client_id") != CLIENT:
            return self._send(401, {"error": "invalid_client"})
        if got.get("client_secret") != SECRET:
            return self._send(401, {"error": "invalid_client",
                                    "error_description": "wrong or missing secret"})
        if got.get("grant_type") != "authorization_code":
            return self._send(400, {"error": "unsupported_grant_type"})
        bound = P.codes.get(got.get("code", ""))
        if bound is None:
            return self._send(400, {"error": "invalid_grant",
                                    "error_description": "no such code"})
        if got.get("redirect_uri") != bound["redirect_uri"]:
            return self._send(400, {"error": "invalid_grant",
                                    "error_description": "redirect_uri differs"})
        verifier = got.get("code_verifier", "")
        import hashlib
        challenge = b64u(hashlib.sha256(verifier.encode()).digest())
        if challenge != bound["challenge"]:
            return self._send(400, {"error": "invalid_grant",
                                    "error_description": "PKCE verifier does not match"})
        del P.codes[got["code"]]        # a code is single use at the provider too
        answer = {"access_token": "at-" + b64u(os.urandom(9)),
                  "token_type": "Bearer", "expires_in": 3599}
        if bound["flow"] == "oidc":
            answer["id_token"] = P.id_token(bound.get("nonce", ""),
                                            subject=bound.get("subject", "person-1"),
                                            aud=bound.get("aud", CLIENT),
                                            iss=bound.get("iss", ISSUER))
        return self._send(200, answer)

    def do_GET(self):
        u = urlparse(self.path)
        path = u.path
        if path == "/user":
            return self._send(200, {"id": 4830291, "login": "someone",
                                    "name": "A Person", "email": None})
        if path == "/user/emails":
            return self._send(200, [{"email": "person@issuer.test",
                                     "primary": True, "verified": True}])
        if path == "/jwks":
            return self._send(200, P.jwks())
        # /authorize stands in for the provider's consent page: it records what
        # the request bound and hands back a code, as a redirect would.
        if path == "/authorize":
            q = {k: v[0] for k, v in parse_qs(u.query).items()}
            code = "code-" + b64u(os.urandom(9))
            P.codes[code] = {"challenge": q.get("code_challenge", ""),
                             "redirect_uri": q.get("redirect_uri", ""),
                             "nonce": q.get("nonce", ""),
                             "flow": q.get("flow", "oidc"),
                             "subject": q.get("as_subject", "person-1"),
                             "aud": q.get("as_aud", CLIENT),
                             "iss": q.get("as_iss", ISSUER)}
            return self._send(200, {"code": code, "state": q.get("state", "")})
        return self._send(404, {"error": "not_found"})


def main(outdir):
    os.makedirs(outdir, exist_ok=True)
    srv = HTTPServer(("127.0.0.1", 0), Handler)
    port = srv.server_address[1]
    with open(os.path.join(outdir, "jwks.json"), "w") as fh:
        json.dump(P.jwks(), fh)
    with open(os.path.join(outdir, "provider.json"), "w") as fh:
        json.dump({"port": port, "issuer": ISSUER, "client_id": CLIENT,
                   "client_secret": SECRET, "redirect_uri": REDIRECT,
                   "base": f"http://127.0.0.1:{port}"}, fh)
    print(port, flush=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        while True:
            time.sleep(3600)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main(sys.argv[1])
