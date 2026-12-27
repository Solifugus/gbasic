# G-Integrator 1.1: identity, sessions and sign-in — a design to build from

**Status: Proposal.** Nothing here is built. It turns Matthew's
`gBASIC-1.1-Identity-Services-Draft-0.2.docx` into something a session can pick
up and start on.

**The shape of the thing, decided 2026-12-27.** G-Integrator is intended as a
reusable **identity authority** that can run embedded in an application, as a
local service, or as an independent distributed service serving several
applications and containers. 1.1 builds the smallest finishable version of
that — embedded and local, G-SQL behind it, opaque sessions, no token issuance
— **behind an interface wide enough that the rest arrives without breaking the
application-facing API.** The interface is designed now; only its first
implementation is built now. Those two sentences are the whole discipline of
this page, and §6 is the list that holds it.

**What it does not do.** It does not restate Draft 0.2, which remains the
architecture of record for the wider services library — the registry, typed
capabilities, MCP bridging, connectors and the organizational service families.
This page covers §8 (identity and trust), the parts of §9, §12 and §13 identity
cannot be built without, and the §18 decisions that must be settled before code.

---

## 1. The 1.1 cut

| ships in 1.1 | designed but not built in 1.1 | not designed yet |
|---|---|---|
| the authority **interface** (§3) and its four operation classes | remote transport, replication, failover | clustering, multi-region |
| `identity` — realms, principals, revocable server-side sessions, the authorization check | token issuance, delegated credentials, service identities as first-class | operating an issuer with `.well-known` endpoints |
| `identity_store_gsql` — the first storage implementation (§5) | a second store behind the same driver contract | |
| `oidc` — OAuth 2.0 / OIDC **client**: code flow, PKCE S256, trusted-issuer metadata, ID-token validation | more providers behind the same adapter contract | |
| `accounts` — consumer entry: registration, local credentials, TOTP, recovery codes, linked identities, closure | WebAuthn (§10), passkeys, email links | |
| Google and GitHub adapters | Microsoft personal, Apple | |
| embedded and local-service deployment (§4) | the `accounts.tedderland.com` broker, cross-site SSO | |
| a single-site consumer proof and a native organization proof | the membership bridge proof | |

**The rule that keeps the two halves apart**, from Draft 0.2 §8.2 and treated
here as an invariant with a test: *an unrecognized identity arriving on an
organization route cannot create a membership, and cannot silently register a
public account.* Consumer sign-in establishes **who you are**. Tenant
membership is a **separate lookup** from an external `(issuer, subject)` pair to
a tenant principal. Nothing may collapse those two steps.

**`organization` stays mandatory** in the authorization evaluator. A consumer
principal is not a tenantless organizational principal; it is a principal in a
*consumer realm*, a different realm kind with its own identifier space. The one
change this design refuses outright is turning default-deny into "default deny
unless the organization is absent".

---

## 2. Decisions

**2.1 Opaque, revocable, server-side sessions; no self-issued tokens in 1.1.**
**Approved by Matthew, 2026-12-27.** The cookie carries a signed, opaque session
identifier and nothing else; every fact about a session is read from the
authority at the moment of use. This removes Draft 0.2 §18's hardest items —
token format, asymmetric key custody, distribution, refresh and rotation — from
1.1, because nothing in 1.1's scope needs a credential a third party validates
offline. The reasoning in full: a signed token's one advantage is validation
without a round trip, and §8.5 and §8.6's revocation requirements — device
sign-out, realm-wide revocation, revocation checked before protected
operations — force a server-side lookup anyway, which hands that advantage
back. What this does **not** mean is that no keys are managed; see §9.

**2.2 Written in gBASIC against the specifications; no broker in 1.1.** Draft
0.2 §18 offers "maintained libraries or a broker" as a symmetric choice. It is
not symmetric here: there are no third-party gBASIC libraries to adopt, so
"maintained library" means a foreign runtime on the critical path of every
login. The project's precedent runs the other way and has held — WS-Security,
`xml.canonicalize`, `otp` and the crypto builtins were each written against the
specification **with the specification as the oracle and an independent
implementation as the check**. A broker remains the right answer for cross-site
SSO, which 1.1 does not attempt.

**2.3 An OIDC *client* in 1.1, never an issuer.** Draft 0.2 §8.6 already says
"OIDC client support alone does not supply an identity provider". Stated as
scope: nothing in 1.1 mints a credential another party validates.

**2.4 The second factor in 1.1 is TOTP plus recovery codes.** Both ship today
(`stdlib/otp.bas`, RFC 4226 and RFC 6238 vectors, replay refused structurally
through a required `last_counter`). WebAuthn is deferred — §10.

**2.5 Four libraries.** `oidc` is pure protocol and holds no storage.
`identity` is the authority: realms, principals, sessions, authorization.
`identity_store_gsql` is storage behind the driver contract. `accounts` is the
consumer entry point. An organization deployment loads `identity` and a store
without `accounts`.

---

## 3. The authority interface

**One interface, four operation classes.** They are named apart because they
differ in frequency, cost and failure semantics, and because conflating them is
how an identity layer becomes impossible to move behind a network later.

| class | question | frequency | on failure of the authority |
|---|---|---|---|
| **authenticate** | who is this, given evidence? | rare, per login | refuse the login |
| **validate** | is this session still good, and how strongly was it established? | **the hot path** — every request | deny privileged, allow public |
| **authorize** | may this principal do this, to this, here? | per protected operation | deny |
| **synchronize** | reconcile identity state with another authority or directory | background; **not in 1.1** | retry; never block a login |

An application holds an **authority**, obtained once and passed to every call:

```basic
load identity as id
load identity_store_gsql as store

auth = id.authority({ transport: "embedded", store: store.open("var/identity") })
```

The verbs, by class:

```basic
' authenticate
r = id.authenticate(auth, { realm: realm, method: "password",
                            account: email, secret: password, request: req })
r = id.authenticate(auth, { realm: realm, method: "external", claim: claim,
                            request: req })
r = id.present_factor(auth, { session: r.session, method: "totp", code: code })

' validate -- the hot path
s = id.validate(auth, session_id)     ' a record, or nothing
' s.principal, s.realm, s.strength, s.idle_deadline, s.absolute_deadline

' authorize
d = id.authorize(auth, { principal: s.principal, organization: org,
                         operation: "report.read", resource: report_id })
' d.allowed, d.reason

' lifecycle
id.revoke_session(auth, session_id)
id.revoke_sessions(auth, { realm: realm, principal: p })
id.capabilities(auth)
```

**The authority advertises what it can do**, so an application asks rather than
assumes — Draft 0.2's descriptor idea applied to the authority itself:

```basic
c = id.capabilities(auth)
' { interface: 1, transport: "embedded", operations: ["authenticate",
'   "validate", "authorize"], issues_tokens: false, delegates: false,
'   replicates: false, synchronizes: false, strengths: ["password", "totp"] }
```

**The interface is versioned.** An authority reports `interface`, and a library
that does not know that major version refuses rather than guesses:
`"identity: this authority speaks interface 2; this library knows 1"`. That
refusal is what lets a remote authority be upgraded independently of its
callers.

---

## 4. Deployment modes

The same application code, three arrangements. 1.1 builds the first two.

| mode | where the authority runs | what the application holds | 1.1 |
|---|---|---|---|
| **embedded** | in the application's own process | an authority over a local store | **built** |
| **local service** | a separate process on the same machine, reached over a Unix socket | an authority over a transport | **built** |
| **remote** | another host or container, over TLS | the same, with a different transport | **designed only** |

Only `transport:` changes at the call site. Everything in §3 is defined so that
nothing else has to:

```basic
auth = id.authority({ transport: "local", socket: "/run/g-integrator.sock" })
auth = id.authority({ transport: "remote", url: "https://identity.example/",
                      verify: ca })        ' not in 1.1
```

**Why local-service mode is built in 1.1 rather than deferred with remote.**
It is what proves the interface is genuinely a boundary. An embedded-only
implementation can leak storage assumptions everywhere and still pass every
test; the moment one call has to cross a socket, every leak becomes a failure.
It is the cheapest possible proof of §6's compatibility claims, and it is also
what a container deployment needs first.

---

## 5. Storage behind the interface

**G-SQL is the first implementation, not the interface.** The authority core
calls a narrow **store driver**; it never writes SQL, and the driver never makes
policy. Policy (what a session's deadlines are, whether an identity may
register, what strength an authentication earned) lives in the core; the driver
only persists and retrieves.

The driver contract, as the first increments need it:

```
open(path or connection) -> store
create_session(store, record) -> id        read_session(store, id) -> record or nothing
touch_session(store, id, seen_at)          revoke_session(store, id, at)
revoke_principal_sessions(store, realm, principal, at) -> count
put_transaction / take_transaction         ' take CONSUMES, single use
find_linked_identity(store, realm, issuer, subject) -> principal or nothing
link_identity / unlink_identity            put_credential / read_credential
append_audit(store, record)
health(store) -> record
```

`take_transaction` consumes rather than reads, so a replay is **refused** rather
than merely unlikely. `health` exists so §8's failover tier has something
honest to ask.

One G-SQL database, owned by one process, which is a service rather than a file
others open — Draft 0.2 §12's rule, applied rather than reinvented.
`stdlib/web.bas` has no session concept, and `web.serve`'s `workers: N` pool is
multi-**process**: a supervisor holds the listener and spawns workers. So a
revocable store has to be visible to every worker, and G-SQL's ownership model
already is exactly that.

### Tables

| table | holds |
|---|---|
| `realm` | id, kind (`consumer` / `organization`), allowed sign-in methods, session policy, return-destination allowlist |
| `principal` | id, realm, kind (`user` / `service_account` / `workload`), state, created |
| `credential` | principal, kind (`password` / `totp` / `recovery`), verifier, version, cost parameters, created, last used |
| `linked_identity` | principal, issuer, subject, provider namespace, linked at — **unique on (realm, issuer, subject)** |
| `session` | id, principal, realm, created, last seen, idle and absolute deadlines, **strength**, device label, revoked at |
| `transaction` | id, provider, PKCE verifier, state, nonce, **browser binding hash**, redirect URI, return destination, intended operation, expiry, consumed at |
| `audit` | actor, action, subject, outcome, at — and never a secret |

`linked_identity`'s uniqueness is what stops one external account quietly
becoming two principals.

---

## 6. What an application may depend on, and what may change

This section is the provision. Everything in it is a rule about the
**application-facing API**, so that remote authorities, delegated credentials,
service identities, token issuance, replication and failover can arrive later
without a rewrite.

**The seven rules.**

1. **Every verb takes the authority first.** No verb reaches a store, a socket
   or a connection of its own.
2. **Every verb answers a plain value.** Never a cursor, a live object, a
   connection, or a store's own error. A value can cross a socket; the others
   cannot.
3. **Identifiers are opaque text of a stated shape.** An id minted by a remote
   authority must be indistinguishable from a local one. No application may
   parse an id, and nothing in the API invites it to.
4. **Deadlines are absolute instants, supplied by the authority.** Never
   durations a caller adds to its own clock — a remote authority's clock is not
   the caller's, and that is exactly the bug that appears only in production.
5. **No verb exposes a transaction, an ordering or a lock.** Those are the
   store's, and a replicated store will have different ones.
6. **New abilities arrive as capabilities, never as changed signatures.**
   `id.capabilities(auth)` gains a key; existing calls keep their shape.
7. **Errors are named codes**, so a caller can branch on them without reading
   prose that a different implementation would word differently.

**What each future addition needs, under those rules.**

| addition | what it changes | why no API break |
|---|---|---|
| remote authorities | a transport and its credentials | rule 1: only `authority()`'s argument differs |
| delegated credentials | `authenticate` gains a method, `authorize` gains a delegation chain in its decision record | rules 2 and 6 |
| service identities | a `principal.kind` already provided for | the enum exists in 1.1's schema |
| token issuance | a new verb **and** a capability key | rule 6; validation stays the authority's job, so callers need not change |
| replication | the store driver, behind the core | rule 5: no caller holds an ordering assumption |
| failover | the transport and the health check | rules 2 and 4: a caller already handles "the authority cannot answer" (§3's table) |

**The enforcement, not the intention.** A `surface` tier reads the
application-facing library's source and fails if it names a table, writes SQL,
returns a `gsql` handle, or computes a deadline from `now()`. Planted
violations of each are the control.

---

## 7. Applications never reach identity storage

Stated as an invariant because Matthew asked for it as one, and because it is
the property that makes the other three deployment modes possible at all.

- No verb in `identity` or `accounts` returns a database connection, a cursor,
  or anything that can become one.
- No application-facing library names an identity table. (The `surface` tier
  above.)
- In **local-service** and **remote** modes this is also physical: the
  application has no credential for the store and no route to it, and the
  consumer proof of §8 is run that way as well as embedded, which is what turns
  the claim into a measurement.

**The honest limit.** In **embedded** mode the authority runs inside the
application's process, so the database file is reachable by that process —
nothing can prevent an application from opening it directly with `gsql`. The
invariant is that **no path through this API leads there**, and the `surface`
tier plus the local-service run are what hold it. A design that claimed
otherwise would be claiming an isolation the process model does not provide.

---

## 8. The login transaction is bound to its browser

Draft 0.2 §8.3 requires the transaction to be bound to the initiating browser.
The mechanism, since a requirement without one is untestable:

A second cookie, set when `oidc.begin` runs — `txn`, short-lived, `HttpOnly`,
host-only, `SameSite=Lax` — carries a high-entropy binding value. The
`transaction` row stores **only its hash**. On the callback the cookie must be
present and must hash to the stored value, *in addition* to `state` matching and
the transaction being unconsumed and unexpired.

`SameSite=Lax` rather than `Strict` deliberately: the callback is a top-level
navigation from the provider, and `Strict` drops the cookie on it. That is a
decision with a reason, not a default, and the suite asserts the attribute.

**The test is four cases and a control**, and the control is the point:

| case | must |
|---|---|
| correct `state`, correct `txn` cookie | complete |
| correct `state`, **no** cookie | refuse |
| correct `state`, **another browser's** cookie | refuse |
| correct cookie, stale or consumed `state` | refuse |
| **control:** the binding check removed | cases 2 and 3 must start **passing**, or the tier was measuring nothing |

---

## 9. The key management that remains without self-issued JWTs

Dropping token issuance removes **custody and distribution of a signing key
whose public half other parties trust**. It does not remove key management, and
the design should not be read as if it did.

| what | responsibility that stays |
|---|---|
| cookie signing key | storage outside the repository; rotation with an overlap window so sessions signed by the previous key still verify while it rolls; compromise means invalidating every session |
| TOTP secrets | encrypted at rest, which is itself a key, with its own rotation |
| recovery code verifiers | hashed, with versioned parameters recorded per credential so cost can be raised later |
| OAuth client secrets (Google, GitHub) | stored outside the repository, rotated at the provider, never logged, never in a descriptor or an MCP output |
| trusted issuer keys (fetched JWKS) | not ours to hold, but ours to bound: cache lifetime, refresh policy, and **fail closed** when a refresh fails rather than trusting a stale key indefinitely |
| authority transport | in local-service mode, socket ownership and peer credentials; in remote mode, a TLS certificate and its renewal |
| store at rest | if the database is encrypted, that key and its custody |

The first row is the one most easily forgotten: **a signed cookie is a key, and
rotating it is a release procedure**, not a configuration change.

---

## 10. The flow

```basic
load oidc
load identity as id
load accounts

google = oidc.provider({
    issuer:        "https://accounts.google.com",
    client_id:     env("GOOGLE_CLIENT_ID"),
    client_secret: env("GOOGLE_CLIENT_SECRET"),
    redirect_uri:  "https://tedderland.com/auth/google/return",
    scopes:        ["openid", "email"]
})
```

**Begin.** `oidc.begin(provider, auth, options)` writes one transaction through
the authority and answers where to send the browser, plus the cookie §8
requires:

```basic
start = oidc.begin(google, auth, { return_to: "/dashboard" })
out = webserver.redirect(req, start.location)
out.cookies = start.cookies          ' the txn binding
return out
```

The transaction binds, in storage and not in the URL: the PKCE verifier (S256),
`state`, a fresh `nonce`, the browser binding hash, the exact registered
`redirect_uri`, the intended operation, the return destination — which must
already be on the realm's allowlist — and an expiry. It is single use.

**Complete.** `oidc.complete(provider, auth, req)` performs every check Draft
0.2 §8.3 lists and answers a claim, or raises:

```basic
claim = oidc.complete(google, auth, req)
' claim.issuer, claim.subject, claim.email, claim.email_verified,
' claim.attributes, claim.strength
```

What it refuses, each with its own message and its own test: an unknown or
consumed `state`; a missing or mismatched browser binding; an expired
transaction; a `redirect_uri` that is not the registered one; metadata from an
issuer not configured as trusted; a signature that does not verify; an algorithm
outside the permitted set (`alg: "none"`, and a public key used as an HMAC
secret, are the two named cases); a wrong `aud` or `azp`; a missing or
mismatched `nonce`; an expired or not-yet-valid token; and **an access token
presented where an ID token belongs**. If trust cannot be established it fails
closed.

GitHub is OAuth rather than OIDC: the adapter exchanges the code, reads the
authenticated-user endpoint, binds the account id under the `github` namespace,
and requests no repository scope for a login.

**Sign in, and serve.** The session plugs into the web layer's existing seam —
`check` already takes a request and answers a principal record, so no new web
machinery is needed:

```basic
server site( auth: { scheme: "cookie", cookie: "sid", check: signed_in } )
    get "/dashboard"( req ):page
    get "/"( req ) public
end server

function signed_in( req )
    s = id.validate(authority, web.cookie(req, "sid"))
    if s = nothing then return nothing      ' a 401
    return s.principal
end function
```

Secure, HttpOnly, host-only cookie; `SameSite` chosen per flow and stated at
the realm; the identifier rotated after login and after any privilege change;
idle and absolute deadlines both enforced; CSRF required on state change.
**Strength is recorded on the session**, separately from the methods the account
has enrolled — what was done at this login, not what could have been.

---

## 11. Refusals

In the house idiom — `error "oidc: …"` — so a caller sees which library
refused. New warnings take codes from **2135**, the next free number after
`2134`. Every refusal is a test case before it is a line of code.

| | |
|---|---|
| `oidc` | the twelve validation refusals of §10, each phrased to name what was wrong and what was expected |
| `oidc.provider` | an option the record does not take, listing the ones it does — `otp.bas`'s convention |
| `identity` | an authority speaking an unknown interface major; an `authorize` call with no organization; a privileged operation while the authority cannot answer |
| `accounts` | a sign-in method the realm does not allow; a return destination not on the allowlist; registration where the realm forbids it; an organization route reached by an unknown identity |
| `accounts` | uniform public answers for an unknown account and for a recovery request, so neither enumerates |

---

## 12. Increments, and what each proves

Each is a commit that could be pushed alone, with the suite that holds it.

**0. The audit.** Draft 0.2 §14's inventory came from a transcript; recheck it
against the tree and report the gaps — the HS256 helper's unsuitability
(established), `otp`'s replay persistence under concurrent requests and
restarts, whether a `password_hash` written on Linux verifies on Windows (the
builds link libxcrypt and yescrypt respectively), and what
`docs/ldap_design.md` and `docs/gbasic_site_auth_plan.md` still describe
accurately. Deliverable: a gap analysis, not code.

**1. `oidc`, with Google and GitHub.** `tests/run_oidc.sh`. Tiers: *vectors*
(PKCE verifier and challenge against RFC 7636's own test vector); *validation*
(ID tokens assembled by hand from OIDC Core §3.1.3.7 and judged by hand, each
field wrong in turn); *oracle* (a python3 fixture issuer serving discovery and
JWKS and signing real tokens, checked against an independent client);
*refusals* (§10's twelve, each beside the working neighbour it differs from);
*binding* (§8's four cases **and its control**); *replay* (a consumed
transaction, a second callback, a stale `state`); *valgrind*. The fixture issuer
must be able to **produce** the attacks — `alg: "none"`, a token signed with the
public key as an HMAC key, an access token offered as an ID token — or the
refusals are untested.

**2. `identity` and `identity_store_gsql`.** `tests/run_identity.sh`. Tiers:

- *interface* — an authority reporting an unknown major is refused by name; a
  capability an application asks for and does not get is refused, not assumed.
- *surface* — §6's tripwire over the application-facing libraries, with a
  planted table name, a planted SQL string, a planted returned handle and a
  planted `now()`-computed deadline as the four controls.
- *lifecycle* — rotation after login, idle and absolute expiry **timed from
  outside the interpreter**, because its clock has second resolution.
- *modes* — the same fixture run embedded and as a local service over a socket,
  with byte-identical answers, and in the local-service run the application has
  **no access to the database directory at all**.
- *concurrency* — validations across the worker pool: throughput and p99 as a
  **ratio against the single-worker baseline**, with a stated floor, never an
  absolute figure. (`run_profile`'s instance of that lesson cost a gate on
  2026-12-25: an absolute bound has no defence against load.)
- *propagation* — revoke in one process, and measure from **outside** the time
  until a second process denies; the bound is stated in the suite. Control: with
  the revocation check removed, this tier must fail.
- *failover* — `SIGKILL` the owner mid-validation. Asserts, in order of
  importance: **never a wrong answer** (no revoked session ever validates), a
  privileged request denied while the owner is gone, a public request still
  served, and recovery time measured once the owner returns. Builds on G-SQL's
  existing lease and lost-owner machinery rather than inventing a second one.

**3. `accounts`: local credentials and factors.** Registration, password
verification, per-attempt rate limiting, uniform responses, TOTP enrollment with
atomically persisted replay state, single-use recovery codes with protected
verifiers, recent authentication required before a factor changes, and
notify-and-revoke after recovery. The control that matters: two concurrent
presentations of the same TOTP code, one of which must lose.

**4. The native organization proof** (Draft 0.2 §13.1). A tenant, a local user,
an application principal, a native service, scoped access, exercised — **with no
Google, GitHub or GCorp anywhere in the run.** The proof that the
organizational path depends on no external platform.

**5. The single-site consumer proof** (§13.2). Tedderland signs a person in with
a local account, with Google and with GitHub; the account page lists linked
identities; sign-out works per device and realm-wide; closure removes profile
data and revokes grants. **Single site, no broker**, and run in both embedded
and local-service modes.

---

## 13. WebAuthn, and why it is not in 1.1

Draft 0.2 §3 puts WebAuthn in the first-proof column for privileged access. The
cryptography is present — `rsa_verify`, `ecdsa_verify` and `base64url_decode`
all answer true in a full build — but **CBOR does not exist anywhere in the
tree**, and verification needs it for the attestation object, the authenticator
data and COSE keys. That is a decoder with its own specification, oracle and
refusals: a suite of its own, not a tier of someone else's.

Proposed: TOTP and recovery codes carry 1.1, a CBOR decoder is scoped as its own
increment, and WebAuthn follows it. If privileged administration must have a
phishing-resistant factor before public launch, that argues for scoping CBOR
**first**, not for folding WebAuthn into increment 3.

---

## 14. What remains Matthew's to decide

Not blockers for increments 0 to 2, but they shape 3 onwards:

- Realm boundaries and session lifetimes — proposed defaults 30 minutes idle and
  12 hours absolute for a consumer realm, shorter for anything privileged, both
  in the realm record rather than in code.
- Recovery policy, invitation rules, moderation, and the deletion or
  anonymization retention applied to community posts on closure.
- Whether Knowledgefoyer opts into shared sign-in, which decides whether the
  membership bridge is 1.1 or later.
- The connector priority and extension ABI of Draft 0.2 §18, untouched here.
- Whether local-service mode's socket is the deployment default from the start,
  or embedded is and local-service exists to prove the boundary. §4 argues the
  latter; the answer changes what §12's increment 5 ships as.

## References

Draft 0.2's five, which are the right five: OpenID Connect Core 1.0 §§3.1 and
5.7; RFC 9700 (OAuth 2.0 security best current practice); GitHub's OAuth app
documentation; the OWASP authentication cheat sheet; W3C Web Authentication
Level 2. Add RFC 7636 (PKCE) for increment 1's vectors and RFC 6265bis for the
cookie attributes §8 and §10 assert.
