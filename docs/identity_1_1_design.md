# gBASIC 1.1: identity, sessions and sign-in — a design to build from

**Status: Proposal.** Nothing here is built. It turns Matthew's
`gBASIC-1.1-Identity-Services-Draft-0.2.docx` into something a session can pick
up and start on: the decisions that block a first commit are proposed with
their reasons, the surfaces the first three increments need are specified, and
everything else is named as a contract rather than sketched.

**What it does not do.** It does not restate Draft 0.2, which remains the
architecture of record for the wider services library — the registry, typed
capabilities, MCP bridging, connectors and the organizational service families.
This page covers §8 (identity and trust), the parts of §9, §12 and §13 that
identity cannot be built without, and the §18 decisions that must be settled
before code.

---

## 1. The 1.1 cut

| ships in 1.1 | deliberately not in 1.1 |
|---|---|
| `oidc` — OAuth 2.0 / OIDC **client**: code flow with PKCE S256, trusted-issuer metadata, ID-token validation | operating an issuer; `.well-known` endpoints; anything that signs tokens for other parties |
| `identity` — principals, realms, revocable server-side sessions, the authorization check | clustering, failover, multi-region |
| `accounts` — consumer entry: registration, local credentials, TOTP and recovery codes, linked identities, closure | WebAuthn (see §7), passkeys, email magic links |
| Google and GitHub adapters | Microsoft personal, Apple, arbitrary providers |
| A single-site consumer proof and a native organization proof | the `accounts.tedderland.com` broker, cross-site SSO |
| LDAP bind as an organizational source, through the existing module | enterprise OIDC federation adapters, SCIM provisioning |

**The rule that keeps the two halves apart**, taken from Draft 0.2 §8.2 and
treated here as an invariant with a test: *an unrecognized identity arriving on
an organization route cannot create a membership, and cannot silently register
a public account.* Consumer sign-in establishes **who you are**. Tenant
membership is a **separate lookup** from an external (issuer, subject) pair to a
tenant principal. Nothing may collapse those two steps.

**`organization` stays mandatory** in the authorization evaluator. A consumer
principal is not a tenantless organizational principal; it is a principal in a
*consumer realm*, which is a different kind with its own identifier space. The
one change this design refuses to make is turning default-deny into "default
deny unless the organization is absent".

---

## 2. Decisions proposed, with reasons

These are §18's open items. Each is a **proposal** — Matthew's to confirm — but
each is answered, because a design that leaves them open is not buildable.

**2.1 Write it in gBASIC against the specifications; no broker in 1.1.**
Draft 0.2 §18 offers "maintained libraries or a broker" as a symmetric choice.
It is not symmetric here: there are no third-party gBASIC libraries to adopt, so
"maintained library" means a foreign runtime on the critical path of every
login. The project's own precedent is the other way and it has held — SOAP's
WS-Security, `xml.canonicalize`, `otp` and the crypto builtins were each written
against the specification **with the specification as the oracle and an
independent implementation as the check**. That is the method proposed here,
and §8's suites are what make it honest. A broker remains the right answer for
cross-site SSO, which 1.1 does not attempt.

**2.2 gBASIC is an OIDC *client* in 1.1 and never an issuer.**
Draft 0.2 §8.6 already says "OIDC client support alone does not supply an
identity provider". Stated as scope: nothing in 1.1 mints a token another party
validates.

**2.3 No self-issued tokens at all — sessions are opaque and server-side.**
This is the decision that removes the hardest open items from 1.1. Draft 0.2
§18 asks for "token format, asymmetric key custody, distribution, refresh and
rotation"; a consumer login needs none of it. The cookie carries a signed,
opaque session identifier and nothing else; every claim about the session is
read from storage at use. JWKS distribution and key custody return when, and
only when, gBASIC issues tokens for someone else to check.

`stdlib/crypto.bas`'s HS256 `jwt_encode`/`jwt_verify` is therefore **not** on
this path, which is consistent with Draft 0.2 §14's own note that a symmetric
helper cannot substitute for federation.

**2.4 Sessions live in G-SQL, owned by one process, reached by workers as
clients.** `stdlib/web.bas` has no session concept today, and `web.serve`'s
`workers: N` pool is multi-**process**: a supervisor holds the listener and
spawns workers. A revocable store must therefore be visible to every worker,
and G-SQL's existing model already provides exactly that — one owning process,
others reaching it through the owner's socket. No new mechanism is invented;
§12's ownership rule is simply applied.

**2.5 The second factor in 1.1 is TOTP plus recovery codes.** Both ship today
(`stdlib/otp.bas`, RFC 4226 and RFC 6238 vectors, replay refused structurally
through a required `last_counter`). WebAuthn is deferred — see §7.

**2.6 Three libraries, not one.** `oidc` is pure protocol and holds no storage.
`identity` owns realms, principals, sessions and the authorization check.
`accounts` is the consumer entry point and depends on both. An organization
deployment loads `identity` without `accounts`; a public site loads all three.
Draft 0.2 §5's wider packages (`services.*`, connectors, MCP bridge) sit above
`identity` and are out of scope here.

---

## 3. Storage

One G-SQL database, owned by one process, which is a service the web workers
call rather than a file they open. Tables, as the first increment needs them:

| table | holds |
|---|---|
| `realm` | realm id, kind (`consumer` or `organization`), allowed sign-in methods, session policy, return-destination allowlist |
| `principal` | principal id, realm, kind (`user`, `service_account`, `workload`), state, created |
| `credential` | principal, kind (`password`, `totp`, `recovery`), verifier, version, cost parameters, created, last used |
| `linked_identity` | principal, issuer, subject, provider namespace, linked at — **unique on (realm, issuer, subject)** |
| `session` | session id, principal, realm, created, last seen, idle and absolute deadlines, authentication strength, device label, revoked at |
| `transaction` | the single-use login transaction of §4: id, provider, PKCE verifier, state, nonce, redirect URI, return destination, intended operation, expiry, consumed at |
| `audit` | actor, action, subject, outcome, at — and never a secret |

Two invariants worth stating because they are what a suite can hold:
`linked_identity` is unique on `(realm, issuer, subject)`, so one external
account cannot silently become two principals; and `transaction` rows are
**consumed**, not deleted, so a replay is refused rather than merely missed.

---

## 4. The flow, and what each step enforces

```basic
load oidc
load identity as id
load accounts

google = oidc.provider({
    issuer:       "https://accounts.google.com",
    client_id:    env("GOOGLE_CLIENT_ID"),
    client_secret: env("GOOGLE_CLIENT_SECRET"),
    redirect_uri: "https://tedderland.com/auth/google/return",
    scopes:       ["openid", "email"]
})
```

**Begin.** `oidc.begin(provider, store, options)` writes one `transaction` row
and answers where to send the browser:

```basic
start = oidc.begin(google, db, { return_to: "/dashboard" })
return webserver.redirect(req, start.location)
```

The transaction binds, in storage and not in the URL: the PKCE verifier
(S256), `state`, a fresh `nonce`, the exact registered `redirect_uri`, the
intended operation, the return destination (which must already be on the
realm's allowlist), and an expiry. It is single use.

**Complete.** `oidc.complete(provider, store, req)` performs every check Draft
0.2 §8.3 lists and answers a *claim*, or raises:

```basic
claim = oidc.complete(google, db, req)
' claim.issuer, claim.subject, claim.email, claim.email_verified,
' claim.attributes, claim.authentication_strength
```

What it refuses, each with its own message and its own test: an unknown or
consumed `state`; an expired transaction; a `redirect_uri` that is not the
registered one; metadata from an issuer that is not configured as trusted; a
signature that does not verify; an algorithm outside the permitted set
(`alg: "none"` and a public key used as an HMAC secret are the two named
cases); a wrong `aud` or `azp`; a missing or mismatched `nonce`; an expired or
not-yet-valid token; and **an access token presented where an ID token
belongs**. If trust cannot be established it fails closed.

GitHub is an OAuth provider rather than OIDC: the adapter exchanges the code and
reads the authenticated-user endpoint, binds the returned account id under the
`github` namespace, and requests no repository scope for a login.

**Sign in.** `accounts` maps a claim to a principal, applying §1's rule:

```basic
s = accounts.sign_in_external(realm, claim, req)   ' links, or registers if the
                                                   ' realm allows it, or refuses
s = accounts.sign_in_local(realm, email, password, req)
```

**Serve.** The session plugs into the web layer's existing seam. `check`
already takes the request and answers a principal record, so no new web
machinery is needed:

```basic
server site( auth: { scheme: "cookie", cookie: "sid", check: signed_in } )
    get "/dashboard"( req ):page
    get "/"( req ) public
end server

function signed_in( req )
    return accounts.principal(realm, req)    ' a record, or nothing for a 401
end function
```

**Sessions.** Secure, HttpOnly, host-only cookie; `SameSite` chosen per flow
and stated at the realm; the identifier rotated after login and after any
privilege change; idle and absolute deadlines both enforced; CSRF required on
state change (`crypto.csrf_token`/`csrf_check` already exist). Authentication
*strength* is recorded on the session, separately from the methods the account
has enrolled — what was done at this login, not what could have been.

**Out.** `accounts.sign_out(realm, req)` ends one device;
`id.revoke_sessions(realm, principal)` ends them all. Each protected operation
checks revocation before acting, and a store that cannot be reached denies a
privileged request rather than assuming it is still valid.

---

## 5. Refusals

In the house idiom — `error "oidc: …"` — so a caller sees which library
refused. New warnings take codes from **2135**, the next free number after
`2134`. Every refusal below is a test case before it is a line of code:

| | |
|---|---|
| `oidc` | eleven validation refusals of §4, each phrased to name what was wrong and what it was expected to be |
| `oidc.provider` | an option the record does not take, listing the ones it does — the convention `otp.bas` already follows |
| `accounts` | a sign-in method the realm does not allow; a return destination not on the allowlist; a registration where the realm forbids it; an organization route reached by an unknown identity |
| `accounts` | uniform public answers for an unknown account and for a recovery request, so neither enumerates |
| `identity` | an authorization evaluation missing an organization; a session whose store cannot be reached, on a privileged operation |

---

## 6. Increments, and what each one proves

Each is a commit that could be pushed on its own, with the suite that holds it.

**0. The audit.** Draft 0.2 §14 is an inventory taken from a transcript. Recheck
it against the current tree and report the gaps: the HS256 helper's
unsuitability (already established), `otp`'s replay persistence under concurrent
requests and restarts, whether a `password_hash` written on Linux verifies on
Windows — the Linux build links libxcrypt and the Windows build uses yescrypt —
and what `docs/ldap_design.md` and `docs/gbasic_site_auth_plan.md` still
describe accurately. Deliverable: a gap analysis, not code.

**1. `oidc`, with Google and GitHub.** `tests/run_oidc.sh`. Tiers: *vectors*
(PKCE verifier and challenge against RFC 7636's own test vector); *validation*
(ID tokens assembled by hand from OIDC Core §3.1.3.7 and judged by hand, each
field wrong in turn); *oracle* (a python3 fixture issuer serving discovery and
JWKS and signing real tokens, with an independent client checking the same
tokens); *refusals* (the eleven of §4, each beside the working neighbour it
differs from); *replay* (a consumed transaction, a second callback, a stale
`state`); *valgrind*. The fixture issuer must be able to produce the attacks —
`alg: "none"`, a token signed with the public key as an HMAC key, an access
token offered as an ID token — or the refusals are untested.

**2. `identity` sessions.** `tests/run_sessions.sh`. Tiers: *lifecycle*
(rotation after login, idle and absolute expiry timed from outside the
interpreter, because its clock has second resolution); *revocation*
(a second process revokes and the first sees it before its next protected
operation); *cookie* (attributes asserted on the wire, not in the library);
*pool* (two workers under `web.serve`, one session, proving §2.4's claim rather
than asserting it); *unreachable* (the store stopped: a privileged request is
denied, a public one still answers).

**3. `accounts`: local credentials and factors.** Registration, password
verification, per-attempt rate limiting, uniform responses, TOTP enrollment with
atomically persisted replay state, single-use recovery codes with protected
verifiers, recent-authentication required before a factor changes, and
notify-and-revoke after recovery. Tiers include the control that matters: two
concurrent presentations of the same TOTP code, one of which must lose.

**4. The native organization proof** (Draft 0.2 §13.1). Create a tenant, a local
user and an application principal, register a native service, grant scoped
access, and exercise it — **with no Google, GitHub or GCorp anywhere in the
run**. This is the proof that the organizational path does not depend on an
external platform.

**5. The single-site consumer proof** (§13.2). Tedderland signs a person in with
a local account, with Google and with GitHub; the account page lists linked
identities; sign-out works per device and realm-wide; closure removes profile
data and revokes grants. **Single site, no broker** — §13.3's bridge is proved
separately and later, so the first consumer deliverable is not coupled to new
infrastructure.

---

## 7. WebAuthn, and why it is not in 1.1

Draft 0.2 §3 puts WebAuthn in the first proof column for privileged access. The
cryptography is present — `rsa_verify`, `ecdsa_verify` and `base64url_decode`
all answer true in a full build — but **CBOR does not exist anywhere in the
tree**, and verification needs it for the attestation object, the authenticator
data and COSE keys. That is a decoder with its own specification, its own
oracle and its own refusals: a suite of its own, not a tier of someone else's.

Proposed: TOTP plus recovery codes carry 1.1, a CBOR decoder is scoped as its
own increment, and WebAuthn follows it. If privileged administration must have
a phishing-resistant factor before public launch, that is an argument for
scoping CBOR **first**, not for folding WebAuthn into increment 3.

---

## 8. What remains Matthew's to decide

Not blockers for increments 0 to 2, but they shape 3 onwards:

- Realm boundaries and session lifetimes — proposed defaults are 30 minutes
  idle and 12 hours absolute for a consumer realm, and shorter for anything
  privileged; both belong in the realm record rather than in code.
- Recovery policy, invitation rules, moderation, and the deletion or
  anonymization retention applied to community posts on closure.
- Whether Knowledgefoyer opts into shared sign-in — which decides whether
  §13.3's bridge is 1.1 or later.
- The connector priority and extension ABI of Draft 0.2 §18, which this page
  does not touch.

## References

The five Draft 0.2 cites, which are the right five: OpenID Connect Core 1.0
§§3.1 and 5.7; RFC 9700 (OAuth 2.0 security best current practice); GitHub's
OAuth app documentation; the OWASP authentication cheat sheet; and W3C Web
Authentication Level 2. Add RFC 7636 (PKCE) for increment 1's vectors, and
RFC 6265bis for the cookie attributes increment 2 asserts.
