# G-Integrator 1.1: identity, sessions and sign-in — a design to build from

**Status: Partial — the architecture is FROZEN, implementation is under way.**
Frozen by Matthew on 2026-12-27, after Increment 0's audit (§15). Sections 1 to
14 are the contract; a change to any of them is a decision to reopen, not an
implementation detail. It turns Matthew's
`gBASIC-1.1-Identity-Services-Draft-0.2.docx` into something a session can pick
up and start on, and §16 records what has been built.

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

**2.5 Four libraries, and only two of them face an application.** `oidc` is
pure protocol, holds no storage, and — since the reconciliation of §10 — is
**internal to the authority**, not something an application loads.
`identity` is the authority: realms, principals, sessions, authorization, and
the external exchange. `identity_store_gsql` is storage behind the driver
contract. `accounts` is the consumer entry point. An organization deployment
loads `identity` and a store without `accounts`.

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
r = id.authenticate(auth, { realm: realm, method: "external",
                            claim: reference, request: req })   ' a REFERENCE
r = id.present_factor(auth, { session: r.session, method: "totp", code: code })

' the external exchange, performed INSIDE the authority (§10)
b = id.begin_external(auth, { realm: realm, provider: "google",
                              return_to: "/dashboard" })
c = id.complete_external(auth, { realm: realm, request: req })
' c.reference -- single use, what authenticate accepts
' c.issuer, c.subject, c.email, ... -- informational copies for display

' validate -- the hot path
s = id.validate(auth, session_id)     ' a record, or nothing
' s.principal, s.realm, s.strength, s.idle_deadline, s.absolute_deadline

' authorize -- from session EVIDENCE, not from a principal the caller supplies
d = id.authorize(auth, { session: session_id, organization: org,
                         operation: "report.read", resource: report_id })
' d.allowed, d.reason, d.principal, d.strength   -- all DERIVED by the authority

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
**Matthew's ruling, 2026-12-27: embedded is the library default**, preserving
gBASIC's simplicity and standalone deployment; **local-service is the
recommended production configuration** for multi-worker web servers and shared
identity deployments. The default is what a program gets when it asks for
nothing; the recommendation is what the documentation tells a deployment to
configure.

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
| TOTP secrets | encrypted at rest, which is itself a key, with its own rotation — **built 2026-12-29** (§22): AES-256-GCM, the key from a provider the authority holds, `identity_keys_local` the first of them |
| recovery code verifiers | hashed, with versioned parameters recorded per credential so cost can be raised later |
| OAuth client secrets (Google, GitHub) | stored outside the repository, rotated at the provider, never logged, never in a descriptor or an MCP output |
| trusted issuer keys (fetched JWKS) | not ours to hold, but ours to bound: cache lifetime, refresh policy, and **fail closed** when a refresh fails rather than trusting a stale key indefinitely |
| authority transport | in local-service mode, socket ownership and peer credentials; in remote mode, a TLS certificate and its renewal |
| store at rest | if the database is encrypted, that key and its custody |

The first row is the one most easily forgotten: **a signed cookie is a key, and
rotating it is a release procedure**, not a configuration change.

---

## 9a. Configuration-driven initialization

**The same compiled application changes deployment mode without a source change
or a rebuild.** This matters most for an executable made by `gbasic --build`,
which carries its program's text: a mode compiled in would be a mode frozen in.

Both forms exist, and the programmatic one is not deprecated by the other:

```basic
auth = id.authority()                        ' configured: read at start
auth = id.authority({ config: "etc/identity.gbn" })   ' a named configuration
auth = id.authority({ transport: "embedded", store: store.open("var/identity") })
```

**Where a configuration comes from**, in this order, and the first that exists
wins:

1. the `config:` option, when given;
2. `GINTEGRATOR_CONFIG` in the environment;
3. `identity.gbn` beside the program — **`program_file()`, not `here()`**, and
   that correction was found by building it: `here()` is the directory of the
   file a call is *written* in, which for a library in `stdlib` is the stdlib
   directory. `program_file()` answers the program that was run even when a
   library asks, and for an executable `gbasic --build` made it *is* the
   executable, which is what this step meant;
4. the platform's configuration directory — `user_data_dir("g-integrator")`
   first, then `/etc/g-integrator/identity.gbn`, because a service is a system
   thing. Packaging that second path is increment 5's; `GINTEGRATOR_CONFIG`
   covers it until then;
5. nothing — and then **embedded**, with a store under the application's data
   directory, which is Matthew's default of §4.

`identity_deployment.search(options)` answers that list **as data**, each entry
with the `source` it would be attributed to, so the suite asserts the order
rather than inferring it from behaviour and a deployment in the wrong mode can
be asked where it looked. An authority carries the answer: `auth.source` says
which of the five it came from.

**The format is `notation`**, gBASIC's own readable typed text
(`stdlib/notation.bas`: `from_text`, `to_text`, `try_from_text`), rather than
JSON — because a session policy is written in durations and `notation` keeps a
duration a duration rather than turning it into a number of seconds somebody
has to remember the unit of:

```
{
  transport: "local",
  socket {file}: "/run/g-integrator/authority.sock",
  application: "tedderland-web",
  credential {file}: "/etc/g-integrator/tedderland-web.cred",
  session: { idle {duration}: "30 minutes", absolute {duration}: "12 hours" },
  providers: {
    google: { issuer: "https://accounts.google.com",
              client_id: "…", client_secret {file}: "/etc/g-integrator/google.secret",
              redirect_uri: "https://tedderland.com/auth/google/return",
              scopes: ["openid", "email"] }
  }
}
```

**The `providers:` section is the authority's, not the application's** — see
§10. An application that reaches a service authority never holds a client
secret, and in embedded mode the same configuration is read by the same
process, so one file describes both deployments.

**That spelling is `notation`'s, not a program's** — the type tag follows the
key, where in source it precedes the value. Measured during increment 0's audit:
the record above round-trips through `to_text` and `from_text` byte for byte,
with `socket` coming back a `file` and `idle` a `duration` of 30 minutes.

**Refusals.** A configuration is read with `try_from_text`, so a malformed one
is reported with its line and column rather than raising from inside a library.
A `transport:` the build cannot provide is refused **by name** rather than
degraded. An option the record does not take is refused with the list of the
ones it does.

**What is not configurable:** anything in §6's rules. Configuration chooses a
deployment, never a trust property — there is no setting that disables the
browser binding, the revocation check, or an operation's trust requirement.

## 9b. The trust boundary of every operation

**A correction to this design, and the reason the review was worth asking for.**
§3's first draft of `authorize` took a `principal` from its caller. In embedded
mode that is merely redundant; the moment the authority is a service it is an
authorization bypass — any application that can reach the socket could name any
principal it liked. The verb now takes **session evidence** and the authority
**derives** the principal and the strength itself. Nothing an application asserts
about who it is acting for is trusted; only what the authority validated.

Three distinct parties, which this section keeps apart:

| | |
|---|---|
| **the subject** | the person or workload the operation is for |
| **the calling application** | the program holding the authority handle |
| **the authority** | the only party that decides anything |

**The calling application is itself authenticated**, separately from the
subject, whenever the authority is a service. It presents an application
credential at connect — enrolled once, short-lived, rotated, per Draft 0.2
§8.1's "no permanent global shared secret" — and that identity is what
administrative grants are attached to. In embedded mode the calling application
*is* the process and no credential is presented; the capability record says so,
so a deployment cannot mistake one for the other.

| operation | what the caller must present | what the authority DERIVES rather than accepts | refused when |
|---|---|---|---|
| `validate` | a session id | principal, realm, strength, deadlines, revocation state | the session is unknown, expired or revoked — answered as `nothing`, never as a guess |
| `authorize` | **session evidence**, the organization, the operation, the resource | **principal and strength**, from that evidence | a request missing a field is refused; evidence that does not validate, a missing organization and an authority with no decision policy are **denied with a reason** (see below) |
| `authenticate`, password | realm, account, secret, request | the principal, the strength earned, the rate-limit verdict | rate limit exceeded; realm forbids the method; uniform answer for unknown accounts |
| `authenticate`, external | **a claim reference**, not a claim | the claim itself, read from its own storage | a reference that is unknown, consumed or expired |
| `present_factor` | session, method, code | the replay state, atomically | a code already consumed; a session not recently authenticated |
| administrative — `revoke_sessions`, link/unlink, realm policy | an **administrative grant** on the calling application | everything else | the application has no such grant, whatever it can reach |
| `capabilities` | nothing | — | never; it is how a caller discovers the rest |

**`authorize` denies; it does not raise.** Corrected 2026-12-27 while
building increment 2, and stated rather than quietly taken: the table above
first said "refused when … evidence that does not validate". It answers
`{ allowed: false, reason, principal: nothing, strength: nothing }` instead. An
authorization question gets an authorization answer, and the invariant that
matters — **never `allowed` on evidence that did not validate** — holds either
way; what a raise would add is a caller who forgot to catch it. A *malformed
request* (a missing `session`, `organization` or `operation` field) is still
refused, because that is a programming error rather than an answer. The suite
asserts both halves in both deployment modes.

**External claims are references, not records.** This is the second hole the
review found. If `authenticate` took a claim record, an application could
assemble one and sign anyone in — the validation would be
decoration. So `complete_external` writes the verified claim **into the
authority** and returns a single-use, short-lived **claim reference**; `authenticate`
accepts only the reference and reads the claim from storage. An application
never handles a credential-equivalent it could have forged.

**Administrative operations are not merely privileged, they are separately
granted.** Reachability is not authority: an application that can open the
socket can still only revoke another principal's sessions if its own
application identity carries that grant. The suite plants an application with no
grant and asserts the refusal.

## 9c. The local-service transport, on both platforms

Platform detail stays behind the transport, but the **strength of the access
control differs by platform and the capability record says which checks are in
force**, because a design that hid that difference would be hiding a security
property.

| | POSIX | Windows |
|---|---|---|
| transport | `AF_UNIX` stream socket (`net`, `path:`) | the same — `net`'s `AF_UNIX` is stream-only on Windows and needs Windows 10 1803 or later (`afunix.h`) |
| peer identity | `c.peer_credentials` → `{ pid, uid, gid }` via `SO_PEERCRED` | **the peer's process id and nothing else** (`SIO_AF_UNIX_GETPEERPID`); there is no uid |
| primary access control | directory and socket permissions, owned by the service account | **NTFS ACLs on the socket path**, granting the service account and the permitted application accounts |
| additional check | uid matched against the permitted set | — a pid is reusable, so it is **logged and never trusted as authorization** |
| what closes the gap | — | the application credential of §9b, which is transport-independent and is why it is required rather than optional |

**Why one transport rather than a named pipe on Windows.** A named pipe would
give a proper client token (`GetNamedPipeClientProcessId` and impersonation),
which is stronger than a pid. But `net` has no named-pipe support, so that is
new native work in a platform-specific layer — and the application credential
already supplies caller identity on both platforms. If the pid's weakness ever
matters more than that, a named pipe becomes a second transport **behind the
same interface**, which is what §6 exists to allow.

Either way the socket path is created with owner-only permissions and its
directory is the service's, never a world-writable one; the suite asserts the
mode it was created with rather than the mode a document claims.

## 9d. No silent fallback, ever

**A configured service authority that cannot be reached is a failure, not a
reason to open a local store.** A fallback would be the worst available
outcome: an application that appears to work while every session it issues is
invisible to every other worker, and every revocation is a lie.

- `id.authority()` resolving to `transport: "local"` connects at start. If it
  cannot, it **refuses by name** — `"identity: the configured local authority at
  /run/g-integrator/authority.sock cannot be reached; this is not a reason to
  start an embedded one"` — and the application does not start.
- There is no `fallback:` option. Changing mode is editing the configuration,
  which is a deployment act with a record, not something a library decides at
  three in the morning.
- Losing a reachable authority mid-run is §3's table, not this: privileged
  operations are denied, public ones are served, and recovery is measured.

**The measurable part**, which is what makes it a test rather than a promise:
with `transport: "local"` configured and no service running, the application
must refuse to start **and no database file may exist afterwards.** A fallback
leaves one behind; its absence is the evidence.

## 10. The flow

**Reconciled 2026-12-27 on Matthew's instruction**, which asked that §10 agree
with §9b's single-use claim reference and that *verification occur within the
authority's trust boundary*. Following that through changes where the exchange
happens, and the change is worth stating plainly because it is a security
improvement rather than a tidy-up:

> **The application no longer performs the OIDC exchange, and never holds a
> client secret.** The `oidc.provider` call an application used to make is gone. Providers
> are configured at the **authority** (§9a), and the authority does the
> discovery, the token exchange, the signature check and every claim
> validation. An application asks it to begin, and asks it to complete.

In embedded mode this is the same process and changes nothing. In
local-service mode it is the whole point: otherwise the client secret and the
twelve validations would live in every application that signs anyone in, and
"verification inside the trust boundary" would be a sentence rather than a fact.

**Begin.**

```basic
load identity as id
load accounts

b = id.begin_external(auth, { realm: realm, provider: "google",
                              return_to: "/dashboard" })
out = webserver.redirect(req, b.location)
out.cookies = b.cookies          ' the txn binding of §8
return out
```

The authority writes one transaction and binds, in its own storage and not in
the URL: the PKCE verifier (S256), `state`, a fresh `nonce`, the browser
binding hash, the exact registered `redirect_uri`, the intended operation, the
return destination — which must already be on the realm's allowlist — and an
expiry. It is single use.

**Complete.**

```basic
c = id.complete_external(auth, { realm: realm, request: req })
' c.reference   -- single-use, short-lived; the ONLY thing authenticate accepts
' c.issuer, c.subject, c.email, c.email_verified, c.attributes, c.strength
'               -- informational copies, for the application's own display
```

The authority exchanges the code, validates, writes the verified claim into its
own storage and answers a **reference**. The other fields are a copy for
display: nothing an application does with them can affect who it signs in,
because `authenticate` reads the authoritative claim from storage by reference
and ignores anything else it is handed.

What `complete_external` refuses, each with its own message and its own test: an
unknown or consumed `state`; a missing or mismatched browser binding; an
expired transaction; a `redirect_uri` that is not the registered one; metadata
from an issuer not configured as trusted; a signature that does not verify; an
algorithm outside the permitted set (`alg: "none"`, and a public key used as an
HMAC secret, are the two named cases); a wrong `aud` or `azp`; a missing or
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
    s = id.validate(authority, req.cookies["sid"])
    if is_nothing(s) then
        return nothing                      ' a 401
    end if
    ' A RESTRICTED SESSION IS NOT SIGNED IN (§22). One that presented a recovery
    ' code may finish recovering and nothing else, so the seam must not hand it
    ' to a handler -- `authorize` denies it too, but a handler that never asks
    ' would otherwise never hear.
    if s.restricted then
        return nothing
    end if
    return s.principal
end function
```

**These three lines are measured, not merely written here.** gBASIC has no
closures and no library-level state, so an authority cannot be captured inside a
`check(req)` function and there is no middleware object to ship — which means
the part that has to be right is this predicate, and
`tests/identity/recovery_test.bas` holds the same body to it: a principal for an
ordinary session, `nothing` for a restricted one.

Secure, HttpOnly, host-only cookie; `SameSite` chosen per flow and stated at
the realm; the identifier rotated after login and after any privilege change;
idle and absolute deadlines both enforced; CSRF required on state change.
**Strength is recorded on the session**, separately from the methods the account
has enrolled — what was done at this login, not what could have been.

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
transaction, a second callback, a stale `state`, and a **claim reference
presented twice**, since §9b makes the reference the credential); *boundary*
(the application-facing path never carries a client secret and never performs a
validation: a planted secret in the application's reach is the control);
*valgrind*. The fixture issuer
must be able to **produce** the attacks — `alg: "none"`, a token signed with the
public key as an HMAC key, an access token offered as an ID token — or the
refusals are untested.

**Built 2026-12-27; see §16.** One deviation, stated rather than quietly taken:
the oracle's issuer **writes its documents and tokens to disk instead of serving
them over a socket**. Fetching the discovery document, the JWKS and the token
endpoint is the authority's (§10) and arrives with increment 2; a loopback
server here would have measured `webclient` rather than this library, which
judges what it is handed and nothing else. What the tier was for is unchanged —
the documents and all twenty signatures come from an implementation this project
did not write, and an independent client reaches its own verdict on every one.
Likewise the *boundary* tier's application-facing half, which needs an
application process to keep a secret from: what is measurable now is that no
answer `oidc` gives a caller carries one, with a planted leak as the control, and
the process-level half lands with increment 2's *modes* tier.

**2. `identity` and `identity_store_gsql`.** `tests/run_identity.sh`.
**Built 2026-12-27 in three steps; see §18.** Step 1 is the authority, its store
driver and the three jobs §5 and §6 keep apart; step 2 is the local-service
transport, its configuration and §9d; step 3 is pressure — *concurrency*,
*propagation* and *failover*. What remains uncovered is the *trust* tier's
**application-credential rows**, which need an application credential to exist
(§9b); the suite names that absence rather than letting its silence read as
coverage. Tiers:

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
- *configured* — the **same built executable** run three times against three
  configurations, embedded and local and a malformed one, with no rebuild
  between them: the first two answer identically, the third is refused with its
  line and column. The control is that the binary's checksum is the same for
  all three runs, or the tier proved nothing about recompilation.
- *trust* — §9b's table, one case per row: an `authorize` given evidence that
  does not validate; an `authenticate` given a **forged claim record** where a
  reference belongs; a claim reference used twice; an administrative verb from
  an application with no grant, which can reach the socket and must still be
  refused. Each beside the working neighbour it differs from.
- *nofallback* — `transport: "local"` configured, no service running: the
  application refuses to start, the refusal names the socket, **and no database
  file exists afterwards**. The file's absence is the evidence; a fallback
  leaves one.
- *socketmode* — the socket is created owner-only, asserted by reading the mode
  from the filesystem rather than from the library, and its directory is not
  world-writable. On Windows the tier records that peer identity is a pid only
  and that authorization rests on the ACL and the application credential —
  stated as a measurement of what the platform gives, not skipped.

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

---

## 15. Increment 0: the audit, performed 2026-12-27

Draft 0.2 §14 asked for this before implementation decisions that depend on it,
and said its own inventory came from a transcript and must be rechecked. Each
item below was **measured against the tree and both platforms**, not read.

### Closed favourably

**Password hashes are portable between Linux and Windows.** This was the item
with a migration story attached, and it does not need one. Measured both
directions: a hash made on Linux verifies on Windows, a hash made on Windows
verifies on Linux, and each refuses the wrong password. Both write
`$y$j9T$` — and this is not luck. `docs/reference.md` records that
`password_hash` writes **yescrypt with N=4096, r=32, p=1 over 16 bytes of
salt**, unconditionally with the vendored backend, and that this was measured to
be libxcrypt's own default from 4.4.27 to 4.5.2. The two builds agree because
the format and the parameters are fixed, not because they happen to match.

**The local-service transport needs no new native work, on either platform.**
`net`'s `AF_UNIX` was exercised on Linux and on Windows in the same program:
the listener binds, bytes cross, the path is removed on close, and
`net.listen({ path: …, mode: "0600" })` already takes the mode §9c asks for —
so an owner-only socket is a parameter, not something to build.

**And §9c's platform asymmetry is confirmed rather than assumed.** The peer's
process id is available on both; the **uid is available only on Linux**
(`peer uid known: true` against `false`). `tests/run_net.sh` already carries a
tier for exactly this, with "Windows: AF_UNIX names the peer's process and has
no user id to give" written into the fixture. The conclusion stands: the pid is
logged, never trusted as authorization, and the application credential of §9b
carries caller identity on both platforms.

**`notation` can carry the configuration of §9a**, with one correction already
applied above: the type tag follows the key (`socket {file}: "…"`), where in
program source it precedes the value. The example round-trips through
`to_text`/`from_text` byte for byte, with `socket` returning as a `file` and
`idle` as a `duration` of 30 minutes.

**`docs/gbasic_site_auth_plan.md` is accurate**, and describes
`examples/gbasic_site/site_postgres.bas`, which really does implement
username/password login, server-side sessions and CSRF — 79 references to them,
against 1 in the non-database `site.bas`, which is why a careless check of the
wrong file would call the document stale. It is a **hand-rolled, site-specific**
implementation, which makes it the reference to read before increment 5 rather
than a competitor to it. One thing it does that the new design must not inherit:
it keeps a **shared CSRF token in a file inside the repository tree**
(`csrf_token.txt`), where the plan's own target model asks for a token tied to
the server-side session.

**`docs/ldap_design.md` is accurate**: bind and search, and nothing else, which
is what §1 assumes of it.

### Confirmed, with the framing corrected

**The HS256 helper is unsuitable for OIDC, as Draft 0.2 §14 says — but not for
the reason a reader might assume, and it is better code than the summary
suggests.** `jwt_verify` never reads the header at all: it computes the expected
HS256 signature and compares, so it **cannot be confused into another
algorithm**, which is the shape the attacks of §10 exploit elsewhere. It already
compares with `byte_equal`, which `docs/reference.md` documents as constant
time. Its real limits are narrower than "unsafe": only `exp` is enforced, only
when present and numeric, and there is no `iss`, `aud`, `nbf` or `sub` check. It
is a "did I sign this, and has it expired" helper. §2.1 keeps it off the login
path, and nothing needs to change about it.

**`otp` cannot guarantee replay protection by itself, and correctly does not
try.** `check(secret, typed, last_counter, at, options)` is a pure function
answering `{ ok, counter, code }`: **persistence is the caller's**, so
durability across restarts and atomicity under concurrent requests are the
authority's responsibility, discharged by writing `counter` in the same
transaction as the accept. Two careful properties found while reading it, worth
not undoing: the comparison is `byte_equal`, and the candidate loop deliberately
does **not** stop at a match, so the reply time does not leak which step
matched.

### One new decision for Matthew

**The password hash costs 12.0 ms here, and no API can raise it.**
`password_hash_cost()` reports `{ ms: 12.030934, prefix: "$y$j9T$" }`.
`password_hash(password)` takes **one argument** and uses the backend's default;
there is no cost parameter, so a library cannot choose a stronger setting —
raising it would be a *platform* change (an optional argument), not a 1.1
library change.

What makes this a decision rather than a defect: `password_verify` reads the
parameters from the stored hash, so raising the cost later is **additive and
safe** — old hashes keep verifying, and §5's `credential.version` and
`cost parameters` columns exist so a credential records what it was made with
and can be rehashed on next successful sign-in.

**Ruled by Matthew, 2026-12-27.** The present yescrypt parameters are retained
for development and testing. **A configurable password-hashing cost is recorded
as a gBASIC *runtime* enhancement to be addressed before production
deployment** — it is a platform change, not a library one, since
`password_hash` takes no cost argument. Before it ships, stronger settings are
to be **benchmarked on representative hardware under concurrent login load**,
initially exploring a **100–250 ms verification target**; backward-compatible
verification is preserved, and a credential is **rehashed automatically after a
successful authentication** when its recorded parameters are below the current
setting. §5's `credential.version` and `cost parameters` columns are what make
that rehash possible, and increment 3 writes them from the first commit so no
migration is needed later.

### What this unblocks

Nothing blocks increments 1 or 2. Increment 3 no longer needs a hash-migration
story. Local-service mode on Windows needs no native work before it can be
built. The one open thread is the hash cost above, which §14 inherits.

---

## 16. Increment 1: `oidc`, built 2026-12-27

`stdlib/oidc.bas`, `tests/run_oidc.sh`, `tests/oidc/`. Every function is pure:
the caller passes the metadata, the keys and the instant. That is not a style
preference — it is what lets the specification's own vectors be the oracle, and
it is what keeps the network and the storage on the authority's side of §10.

**What it does.** PKCE (S256), the authorization request, the discovery document
and the JWKS read into verifying keys, ID-token validation, the code exchange's
request and response, the login transaction with §8's browser binding, §9b's
single-use claim reference, and the Google and GitHub adapters.

**What the suite found, which is the part worth keeping.**

**1. The library advertised two algorithms this runtime cannot verify.** The
first draft's `algorithms()` offered RS384 and ES384, and the oracle tier — a
correctly signed RS384 token from an implementation that was not ours — refused
it with `rsa_verify: expects the hash as "sha256", "sha512" or "sha1"`. That is
a refusal, so nothing was *unsafe*; what was wrong is that the verifier was
answering for its own argument instead of for the token, and a published
algorithm list was not true of the build it shipped in. **A verifier accepts
exactly what it can verify**, so RS384 came out of the list, and the oracle now
holds that case to `is not permitted here` — the same refusal `alg: "none"` gets.
PyJWT, which has SHA-384, accepts the token; the difference is recorded in the
case rather than smoothed over.

> **Runtime enhancement, filed beside the password cost of §15:** `rsa_verify`
> takes `sha256`, `sha512` and `sha1`, while `sha384` exists as a digest builtin.
> The day it takes `sha384`, `oidc.algorithms()` gains RS384 and the oracle's
> RS384 case changes side. Neither is urgent: no major provider signs ID tokens
> with RS384.

**2. The ECDSA branch had never been run, and did not match the builtin.** It
called `ecdsa_verify(key, input, sig, digest)` — four arguments, a raw signature
— where the builtin takes `ecdsa_verify(key, message, { r, s })` and **fixes the
hash from the curve**: SHA-256 for p256, SHA-384 for p384, SHA-512 for p521.
JWA §3.4 makes exactly the same pairing, so the two agree by construction once
the signature is split: a JWS ECDSA signature is `r` and `s` concatenated at the
curve's fixed width (RFC 7515 §3.3), not OpenSSL's DER sequence. ES256, ES384
and ES512 are verified now, against tokens the fixture signs on all three
curves. The branch existed and was wrong in a way only an EC token could show,
which is the argument for the oracle in one sentence.

**3. We are stricter than PyJWT in four places, each measured and printed.** A
`nonce` that is not the request's (OIDC Core §3.1.3.7's binding, which a JWT
library has no notion of); several audiences with no `azp` (OIDC Core §2); the
RS384 case above; and — the one that was a surprise — **PyJWT accepts `ES256`
verified with a P-384 key**, taking the digest from the `alg` and the curve from
the key, where JWA §3.4 defines ES256 over P-256 and nothing else. The suite
prints all four with their reasons: a disagreement nobody can see is one nobody
will remember.

**4. The transaction keeps the binding's hash, never its value.** §8 asks only
that the cookie hash to the stored value; making that the *only* stored form is
the same discipline a password verifier has, and it means a reader of the
authority's storage cannot complete a login. The claim reference of §9b is held
the same way: the store's key is `sha256` of the reference, so what the authority
holds is never the credential itself.

**5. The controls are the tiers.** §8 says so outright, and the suite does it by
perturbing a *copy* of the library rather than by any switch in it — §9a forbids
a setting that disables a trust property. With the two binding checks cut out,
cases 2 and 3 must start **completing**, and the state and single-use refusals
must stay exactly where they were, or the binding and the state checks are
entangled. With the client secret planted into the authorization URL, the
boundary assertion must **find** it. Both perturbations assert that the copy
actually differs from the original first, because a `sed` that matched nothing
is a green control that measured nothing.

**Numbers.** 17 + 31 + 49 checks across the three fixtures, each with a floor so
a fixture that stops early fails rather than passes; 232 percent-encoding samples
against `urllib.parse.quote`, NUL bytes and multi-byte UTF-8 among them, because
gBASIC has no percent encoder and this library carries its own; 20 real
signatures over a four-key JWKS. Valgrind clean on all three fixtures.

---

## 17. `oidc`: the function reference

**This is the authority's surface, not an application's.** §10 is the reason: an
application that called any of this would hold the client secret and would be
where validation happened. It is documented per function all the same, because a
function that ships, is tested, is correct and is written down nowhere is
undiscoverable — `tests/run_stdlib_docs.sh` exists to say so.

Every function is pure. Nothing here opens a socket, reads a file, or asks the
clock: the caller passes the metadata, the keys and the instant.

**The algorithm set and PKCE (RFC 7636)**

| | |
|---|---|
| `oidc.algorithms()` | the signature algorithms this build can verify — RS256, RS512, ES256, ES384, ES512. RS384 is absent because `rsa_verify` takes no `sha384` (§16). |
| `oidc.pkce()` | `{ verifier, challenge, method }` — 32 random bytes as base64url, which is RFC 7636 §4.1's 43 characters. |
| `oidc.challenge_for(verifier)` | the S256 challenge for a verifier, separated so RFC 7636 Appendix B's own vector can be put through it. |

**The authorization request**

| | |
|---|---|
| `oidc.authorization_url(provider, q)` | the URL, percent-encoded per RFC 3986 §2.3. `q` is `{ state, challenge, nonce }`; a `nonce` of `""` is left out, which is how an OAuth provider gets none. |

**The issuer's metadata**

| | |
|---|---|
| `oidc.metadata(text, issuer)` | a discovery document judged: every endpoint present, every endpoint `https`, and the `issuer` INSIDE the document equal to the one it was fetched for (OIDC Discovery §4.3). |
| `oidc.keys_from_jwks(text)` | a JWKS as verifying keys, with `n`/`e` or the uncompressed EC point decoded here. `use: "enc"` keys and `kty`s this build cannot verify are passed over; a set with no usable key is refused. |

**The code exchange** — *the only function that takes a client secret*

| | |
|---|---|
| `oidc.token_request(provider, q)` | `{ url, method, headers, body }` for the exchange. `q` is `{ code, verifier }`. |
| `oidc.token_response(text)` | the answer, judged: a provider's own `error` is reported as its refusal, a missing `access_token` and a type that is not Bearer are refused. |

**The login transaction, and §8's browser binding**

| | |
|---|---|
| `oidc.begin(provider, q)` | `{ transaction, location, cookies }`. `q` is `{ at, lifetime, return_to, operation }`. The transaction stores **only the hash** of the binding value; the cookie carries the value. |
| `oidc.check_callback(txn, c)` | the callback judged against the stored transaction — state, single use, expiry, and the binding **in addition** — answering `{ code, verifier, nonce, redirect_uri, return_to }`. `c` is `{ at, state, code, error, binding }`. |
| `oidc.consume(txn)` | the transaction marked used, for the authority to write back. Single use is a property of storage, and this library holds none. |

**§9b's claim reference**

| | |
|---|---|
| `oidc.claim_reference(q)` | `{ reference, stored }` from `{ claim, at, lifetime }`. The store holds the reference's **hash**, so what the authority keeps is never the credential. |
| `oidc.reference_hash(reference)` | the store's lookup key for a presented reference. |
| `oidc.check_claim_reference(stored, presented, at)` | the claim, or a refusal: unknown, not this claim's, already used, expired. |

**The ID token**

| | |
|---|---|
| `oidc.validate_id_token(token, expect)` | the claims, or a refusal naming its own reason. `expect` is `{ issuer, audience, nonce, keys, at }` and optionally `{ algorithms, skew }`. The twelve refusals of §10 are each a branch of this function. |

**The two providers 1.1 ships** — metadata only; `client_id`, `client_secret`
and the registered `redirect_uri` come from §9a's configuration.

| | |
|---|---|
| `oidc.google()` | the OIDC provider: issuer, discovery URL, and a login's scopes. |
| `oidc.github()` | the OAuth provider: no ID token, so the identity comes from an authenticated call to the user endpoint. Scopes are `read:user user:email` and **no repository scope**. |
| `oidc.identity_from_claims(claims)` | an ID token's claims as the claim record the authority stores. |
| `oidc.github_identity(user_text, emails_text)` | GitHub's user and emails endpoints as the same record. **The subject is the account id, never the login** — a login can be released and taken by somebody else. |

---

## 18. Increment 2: the authority and its transport, built 2026-12-27

Two steps, two commits. Step 1 is the authority, its store driver and the three
jobs §5 and §6 keep apart. Step 2 is the local-service transport, §9a's
configuration and §9d. `tests/run_identity.sh` holds both.

**Three libraries became six, and the shape is the argument.** §5 and §6
together make a single file unable to satisfy §6's *substance*: the surface
tier forbids the application-facing library from computing a deadline from
`now()`, while the authority core must. So the driver writes every statement and
makes no policy; the core holds the policy and the clock; `identity` holds
neither. Step 2 added three more for the same reason — `identity_local` (the
socket and the frame), `identity_service` (the same authority in a process of
its own) and `identity_deployment` (the only file that knows both that a store
implementation exists and that a transport does). **`identity` loads exactly
one library and has a single door out of it**, `_call`, so embedded and
local-service mode differ in nothing it does. Were there a branch per verb,
"the same answers in both modes" would be a claim about two code paths staying
in step; there is one path.

**The strongest tier was the cheapest.** §6 rule 2 says a verb must answer a
plain value because "a value can cross a socket; the others cannot" — and
`serialize` refuses a database connection **by name**. So that sentence is
literally what a builtin decides: every verb's answer goes through it, the
planted control is a verb perturbed to return the store's handle, and the
service enforces the same rule per request at run time.

### What building it found

1. **A store could be made but never reopened.** `_has_schema` asked
   `select name from gsql_tables` — a catalog table G-SQL does not have —
   inside `on error goto next`, and read the refusal as "no schema". Every open
   therefore tried to create the schema again, and the second open refused with
   *"there is already a table realm"*: a service restarting against its own
   database would not start. The probe asks `gsql.tables(db)` now and **does not
   soften the answer**, because a catch that turns a wrong question into a
   plausible one is worse than no catch. Found by the *configured* tier, which
   was the first thing in the suite to open one store twice — every other
   fixture had made a fresh database.

2. **The authority reached `webclient` without loading it.** The token exchange
   and the JWKS fetch are made from the core, and it worked only because the
   application, in embedded mode, had loaded `webclient` itself — the exact
   arrangement §10 exists to end. Over a socket the service refused with
   *"library not loaded: webclient"*, faithfully relayed to the client. A
   library's dependencies are its own; the core loads it now. Found by the
   *modes* tier on its first run, which is what that tier is for.

3. **`here()` is not "beside the program".** §9a's search order said `here()`
   for step 3; it is the directory of the file a call is *written* in, which for
   a library in `stdlib` is the stdlib directory. `program_file()` is the one
   that answers the program that was run even when a library asks, and for a
   built executable *is* the executable. §9a is corrected in place.

4. **`authorize` denies rather than raising**, and §9b's table is corrected to
   say so. The invariant that matters — never `allowed` on evidence that did
   not validate — holds either way; a raise would add a caller who forgot to
   catch it.

5. **The capability record was lying about the transport.** `capabilities`
   reported `transport: "embedded"` unconditionally, so a caller across a socket
   was told it was in-process — about the one thing §9b's table turns on,
   whether the calling application is itself a separately authenticated party.
   The service tells the core how it is published at `start`, because the core
   cannot see its own socket.

6. **`on error goto next` is frame-scoped, and that is a trap in a transport.**
   A refusal raised by a helper *called from* a frame that armed it is recorded
   and stepped over rather than raised. Every risky read here — a socket read, a
   dispatch, a reply write — therefore sits in a frame of its own that answers
   `{ ok, … }`, and the refusal is worded outside it. The same shape
   `notation.try_from_text` uses.

7. **A Unix socket path cannot exceed 107 bytes**, which a temporary directory
   under a session's scratch tree already does. The suite keeps a short runtime
   directory under `/tmp`, as `run_gsql_owner` does.

8. **A record literal cannot be a default parameter value.** `function
   authority( options = {} )` is a syntax error — only literals are admitted and
   `{}` is not one — so `id.authority()` with no argument arrives as the empty
   text and is turned into the empty record. Logged in `DOGFOOD.md`.

### What the suite measures, and what it does not

*modes* diffs the same sign-in embedded and over a socket **byte for byte**,
with the application's access to the database directory taken away at mode 000
for the socket run — and the same mode 000 against an *embedded* store as that
check's control, since otherwise nothing shows that mode 000 is what kept the
application out. The control the whole tier turns on is smaller and more
important: **each run states its transport on standard error and both are read
back**, because two embedded runs would also diff clean.

*nofallback* stops the service, then starts an application against a
configuration naming a socket nobody listens on. The refusal names the socket,
and **no database exists afterwards** — the one thing a silent fallback could
not have avoided leaving behind. Its control is the same configuration with the
service running.

*configured* runs one checksummed binary and program against three
configurations with no rebuild between them, which is §9a's whole claim; the
checksums are the control.

### Step 3: pressure

*concurrency* holds four client processes against one service and states the
result as a **ratio against the single-client baseline**, never an absolute
figure — `run_profile`'s absolute bound cost a gate on 2026-12-25 and the lesson
is cheap to apply. The floor is 0.5: four clients must together get at least
half the throughput one gets, below which the service is serializing badly,
which is exactly what a `data` handler answering one request per event would do.
Measured 1.12x. The first run used 250 passes, where process startup dominated a
0.079-second baseline and nothing about the service was being measured; it is
2000 now.

*propagation* runs **two authorities over one store**, each on its own socket:
a session minted at B validates at A (so it is one store and not two), A revokes
it, and the time until B denies is taken from outside — 0.07 s against a stated
bound of 10. Its control is a library with the revocation check cut out, through
which the same revoked session is valid again.

*failover* kills the **G-SQL owner** with `SIGKILL`, found by asking the kernel
who is listening on the database's own socket rather than by guessing at a
process name, and asserts §12's four things in §12's order: never a wrong
answer; a privileged verb denied; a public one still served; recovery measured
(0.06 s). It then runs 2000 further passes, each asking about a revoked session
as well as a live one, because a revoked session that validated once in two
thousand passes is a worse outcome than every pass failing.

**A correction to §12's failover assumptions.** "A privileged request denied
while the owner is gone" assumed the owner stays gone. It does not: *"the
request in flight fails with `LOST` and nothing is retried; the next call starts
a new owner"*, so without arranging otherwise the window is one request and the
middle two assertions have nothing to be asserted about. The tier therefore
kills the owner **and makes the directory unreadable**, which is the state a
real storage outage leaves, asserts the three answers, and restores it to
measure recovery. Said plainly because it changes what the tier means: this is
a measurement of a storage outage, not of a crash, since a crash here heals in
one request.

**And the defect that found:** a lost owner reached the application as G-SQL's
own error. §6 rule 2 says a verb answers "never … a store's own error", and
rule 7 promises a named code. Worse, there was a real hazard in the obvious
alternative: `validate` answering `nothing` on a storage failure is
indistinguishable from "no such session", so **a disk would sign everybody
out**. `identity_authority.perform` now maps any failure whose source is not
this library to `failure: "STORAGE"`, keeping the storage's own words in the
message — branchable by a program, useful to an operator, and never a verdict.

> **Runtime enhancement, filed beside the password cost of §15 and the
> `sha384` gap of §16:** a **single-socket worker pool** for a gBASIC service is
> not possible today. `webserver` has one — `process.start({ listen_fds: [...] })`
> hands a child the listener under the `LISTEN_FDS` protocol and
> `webserver.inherited()` adopts it — but `net` has no `inherited()` and
> `listen_fds:` takes server records, so a `net` listener cannot reach a child.
> What works instead, and what the suite uses, is **several services over one
> store, each with its own socket**, which is a real deployment and is what
> makes the *propagation* tier a cross-process measurement rather than a
> same-process one. The day `net` gains `inherited()`, `identity_service` gains
> `workers:` and the concurrency tier's ratio gets something to climb.

### What the gate found that the suite alone did not

Increment 2's suite passed on its own for three days and **failed in the gate**,
on 2026-12-28, in both lanes. Two failures with one cause between them, and both
are about the measurement rather than the authority.

`tests/run_identity.sh` carried `# GATE-LANE: serial` with **no reason after the
`--`**, and `run_all.sh` says what it does with that: *"Anything but `serial` or
`exclusive` — including a marker with no reason — is reported and treated as
parallel, because a malformed marker must not quietly put a suite in a lane
nobody intended."* So the suite ran in the parallel lane, where its idle-expiry
tier took 8 seconds instead of 3 and the *modes* tier lost a race it wins alone.
The marker now carries its reason, which is a real one: *concurrency* states
four clients as a ratio against **its own** single-client baseline, and
*propagation* and *failover* time a revocation and a recovery from outside
against stated bounds. Under parallel load each of those measures the machine.

The race it lost is the second failure and the substantial one. §12 asks that in
the local-service run the application have **no access to the database directory
at all**, and the tier took that access away with `chmod 000`. But the
application and the service **run as the same uid**, so a mode bit cannot tell
them apart: mode 000 took the directory from the *service* too. Its already-open
files kept working — which is why it passed when run alone — but a commit that
needs a **new** file in that directory fails, and under load one did:

```
sql _put_realm: the commit failed: the engine answered IO, and nothing was
written [STORAGE]
```

A denial that must apply to one process is a **mount, not a mode**. The
application now runs under `bwrap --dev-bind / / --perms 0000 --tmpfs <store>`,
so the directory is unreachable inside its namespace and untouched outside it;
the service never sees the denial, and nothing depends on which files G-SQL
happened to have created by then. The premise is probed rather than assumed —
whether a sandbox can really deny a read here, with the file checked to have
survived outside, since a denial that emptied the directory would measure
something else — and where it cannot, the row says what was not measured.

Measured side by side while fixing it: G-SQL answers an unreachable directory
`NO_OWNER` ("the engine answered IO") under the mount and under `chmod 000`
alike, and `NOT_FOUND` when a database is merely absent. Which exposed a third
thing, smaller and worth writing down: this tier's control grepped its output
for `Permission denied`, **a phrase G-SQL never prints**, and printed its
fallback word `refused` while reading like evidence. It names the refusal's own
code now. A green line proves the check ran, not that it measured anything.

**Not measured, and named rather than implied:** the *trust* tier's
**application-credential rows** — an administrative verb from an application
with no grant, which can reach the socket and must still be refused. That needs
an application credential to exist (§9b), and 1.1 has none: `capabilities`
reports `application_credential: false` in **both** modes rather than implying
that local-service mode already authenticates its callers. What guards the
socket today is its mode and its directory (§9c). The other three rows of that
tier — evidence that does not validate, a forged claim record where a reference
belongs, and a claim reference used twice — are covered in *flow* and *modes*.

## 19. The eight identity libraries: the function reference

Eight libraries because §5, §6 and §9a together need the jobs kept apart, and a
single file could satisfy §6's prose while satisfying none of its substance.
Only the first is loaded by an application. (Seven until increment 3 added
`identity_keys_local`, which is the first key provider and deliberately not the
interface — see §22. `oidc` is a ninth library inside the authority and has its
own reference in §17.)

### `identity` — the application-facing API

Every verb takes the authority first and answers a plain value (§6 rules 1 and
2). The file names no table, writes no SQL, reaches no module of its own, and
never reads the clock; `tests/run_identity.sh`'s `surface` tier reads the source
and plants a violation of each as the control.

| | |
|---|---|
| `identity.authority([options])` | an authority. With no argument, or with `{ config: … }`, the configuration of §9a decides; naming `transport:` or handing in a `store:` is the programmatic form, which is retained rather than deprecated. Embedded is the default (Matthew, 2026-12-27); `"local"` is configured and **never fallen back to** (§9d), and `"remote"` is refused by name until built. The authority carries `auth.transport`, `auth.interface` and `auth.source`, the last saying which of §9a's five places the configuration came from. |
| `identity.release(auth)` | let the authority go. Embedded, this closes the store; over a socket it closes the connection and the service carries on serving everybody else. |
| `identity.interface_version()` | the interface major this library speaks. An authority reporting another is refused rather than guessed at (§3). |
| `identity.capabilities(auth)` | what this authority can do, so a caller asks rather than assumes. New abilities arrive here (§6 rule 6). |
| `identity.health(auth)` | whether the authority can answer, for §12's failover tier to have something honest to ask. |
| `identity.begin_external(auth, q)` | `{ location, cookies, state }` — where to send the browser and the cookie that binds the transaction to it (§8). |
| `identity.complete_external(auth, q)` | the single-use **claim reference**, plus informational copies for display. The exchange and every validation happen inside the authority (§10). |
| `identity.authenticate(auth, q)` | a session. `{ realm, method: "external", claim: reference }` — a claim *record* here is refused, because accepting one would let a caller name its own identity (§9b). |
| `identity.validate(auth, session)` | a record, or `nothing`. Unknown, expired and revoked are one answer: telling them apart tells an attacker which identifiers exist. The record carries `factor_at` — when a factor was last **proved** on this login, or absent — and `restricted`, which is `true` for a session that presented a recovery code and has not yet proved a factor. **A restricted session is not signed in**: it may finish recovering and nothing else (§22), and the web seam must not hand it to a handler. |
| `identity.authorize(auth, q)` | `{ allowed, reason, principal, strength, role }` from **session evidence**. The principal and strength are derived, never accepted. Since increment 4 the decision comes from the authority's own tables, in this order: the session validates, the session is not **restricted** (§22), the organization exists and is `active`, the principal is a **member** of it, and some unrevoked **grant** covers the operation and resource. Default deny throughout — an authority holding no grants allows nothing. A configured `decide` policy runs **last and may only narrow**: it sees a request the grants already allowed, and its refusal is final, so adding a policy can only ever take access away. A policy that could widen would make the grant table advisory, and that table is what an operator reads to answer "who can do this". |
| `identity.rotate_session(auth, session)` | a new identifier over the same login, the old one revoked, the absolute deadline unmoved. |
| `identity.revoke_session(auth, session)` | how many sessions that revoked — 1, or 0 if it was already revoked. |
| `identity.revoke_sessions(auth, q)` | how many of a principal's sessions were revoked. |
| `identity.register_account(auth, q)` | `{ ok, principal, realm, account }` for `{ realm, account, secret }`. Registration happens **inside** the authority: the application never sees a verifier, never chooses a cost and never decides whether a name is taken, because an application that hashed its own password would be the place the rate limit lived (§7). A taken account is refused with words that do not say so. |
| `identity.enroll_factor(auth, q)` | `{ ok, method, pending, secret, uri, digits, period, algorithm }` for `{ session, method: "totp" }`. **Enrollment is two calls**, and that is a security property rather than a preference about flows: a factor that went live the moment its secret was handed out would lock a person out of their own account every time they failed to finish — a mistyped secret, a closed tab, a phone that could not scan — and the only way back would be the recovery path the factor exists to protect. The secret crosses this boundary exactly **once**, here, because the person has to put it into their app; no verb reads an enrolled factor's secret back. |
| `identity.confirm_factor(auth, q)` | `{ ok, method, enrolled, pending, session, restricted }` for `{ session, method, code }`. A wrong code is an **answer**, as a wrong password is. The matched counter is stored *with* the factor, so the code that confirmed an enrollment cannot afterwards be presented — the replay rule applying to its own first use rather than starting a step late. **`session` is always in the answer**: the same identifier when nothing was restricted, and a new one when confirming lifted a restriction, since §10 rotates after any privilege change and lifting one is a privilege change. |
| `identity.present_factor(auth, q)` | a session, in `authenticate`'s own shape, at strength `"totp"` — and the identifier is a **new** one, because §10 rotates it after any privilege change and gaining a second factor is one. A spent code is refused `REPLAYED`; a wrong code is an answer; a session not recently authenticated is refused `NOT_RECENT` (§3's table). |
| `identity.generate_recovery_codes(auth, q)` | `{ ok, codes, count, replaced }` — ten independently generated 128-bit codes, in this answer and nowhere else. Each is hashed on its own, as a password is, because a stolen recovery list bypasses the whole factor. Generating a set when one exists **invalidates the previous one**. Where a factor is enrolled it needs a **factor confirmation or presentation** — never a recovery code (Matthew, 2026-12-29), so one stolen code cannot be turned into ten. Where **no factor** is enrolled it needs the account's own password **presented now** (`secret`), verified against the stored credential and counted under the password's own ceiling — a recent session is explicitly not enough (Matthew, 2026-12-30), since holding one is what an attacker who stole one already has. A **restricted** recovery session is ineligible either way. |

**What recovery codes are for, and what they are not.** They protect the
**locally enrolled factor**: they are the way back when the phone holding a TOTP
secret is lost. They do **not** restore access to a lost external provider
account — if the Google or GitHub account itself is gone, that is the provider's
recovery path and not this authority's, which holds no credential for it and can
verify none.

That is why an account with **no local password and no factor** cannot hold
recovery codes in 1.1 (approved 2026-12-30): there is no primary credential this
authority can re-authenticate against, and falling back to the session's age is
the thing being ruled out. Such an account enrolls a factor first, and the codes
then protect it.

**Future enhancement: provider-mediated re-authentication.** OpenID Connect
already has the mechanism — an authorization request carrying `max_age`, and an
ID token whose `auth_time` says when the person actually authenticated — so the
authority can require a *fresh* provider authentication and verify that it was
fresh, rather than trusting a session's age. With that, an external-only account
with no local factor could be re-authenticated explicitly, and the restriction
above could be lifted. `oidc` validates `auth_time` nowhere today; it is a
request parameter, a claim check and a policy field, not an architectural
change.
| `identity.notices(auth, q)` | what the authority recorded about a principal — a recovery code used, and whatever else it comes to record. **The division of responsibility is explicit** (Matthew, 2026-12-29): the authority records *that* it happened, durably, and hands the same thing back from the call that caused it; **actual delivery, retry and delivery status are the consuming application's**, outside G-Integrator. No mail service is built into it, and none is planned: the authority knows a recovery code was used and only the application knows the address, the channel, and whether the person has to be told twice. |
| `identity.rotate_keys(auth)` | `{ ok, version, resealed, versions }` — a new current key version, and everything the old one protects re-sealed under it. The only verb about keys an application can reach: a key itself never crosses this boundary in either direction, so backup and restore are the provider's and an operator's. |
| `identity.account(auth, q)` | the account page's own content, for the caller's **own** session: the identities this person can sign in with, whether a factor is enrolled, and how many recovery codes are left. **The local account is in the same list** as the Google and GitHub ones, because a local credential *is* a linked identity (§20) — two lists could disagree about how somebody signs in, which is what an account page exists to prevent. |
| `identity.sessions(auth, q)` | the devices this person is signed in on, each marked `this` for the one asking, so a page can say "this device" without guessing. The identifiers are in the answer because signing one out takes one, and they grant nothing new: a caller holding any session of this principal can already revoke them all. Signing one out is `revoke_session`; signing out everywhere is `revoke_sessions`. |
| `identity.link_identity(auth, q)` | "connect your Google account": the person is already signed in, completes an external flow, and the claim it produced is attached to the principal they already **are** rather than authenticating as a new one. The claim is the single-use **reference**, looked up by its hash as `authenticate` looks it up — a record is refused. An identity already linked to **another** principal is refused `LINK_TAKEN` rather than moved, because §5's uniqueness on (realm, issuer, subject) is what stops one external account being two principals, and silently re-pointing it is the account takeover that constraint exists to prevent. **It takes the proof replacing a factor takes**, and that is why it is not `authenticate`: a stolen session that could add an attacker's account would have bypassed the second factor permanently, and no later factor check would notice. |
| `identity.unlink_identity(auth, q)` | removing a way in — **except the last**, which is refused `LAST_IDENTITY`: an account with no linked identity cannot be signed in to by any route, which is closure by accident rather than by decision. |
| `identity.close_account(auth, q)` | §13.2's last clause, and the one verb here that destroys something. **Self-service** — the caller's own session, the principal derived from it — because that is what a consumer site offers; an operator erasing somebody else's data is a different operation with different auditing needs and is not in 1.1. It takes the same proof, and a restricted recovery session may not close an account, since closing is not finishing recovering. In the order that leaves nothing usable part way through: the sessions, then the ways in, then the credentials and recovery codes, then the grants, then the principal. **The principal row stays, marked `closed`** — deleting it would make the audit rows point at nothing, and "this account was closed" is itself an answer somebody may need. |
| `identity.register_application(auth, q)` | an **application principal** and the secret it will present, which crosses this boundary **once** and never again — what is stored is a verifier, hashed as a password is, because nothing needs the secret back. An application is the **authority's**, not a realm's: it administers realms rather than belonging to one, and tying it to a realm made the first one impossible to enroll, since the application that creates a realm cannot be required to already live in it. The credential carries a deadline (`application_credential_seconds`, a week by default), because Draft 0.2 §8.1 asks for short-lived and rotated rather than permanent. |
| `identity.rotate_application_secret(auth, q)` | a new secret over the **same identity**, so the grants it holds survive: rotating a credential must not mean re-granting everything it could do. An expired credential is refused by name, so a deployment that stopped rotating hears about it. |
| `identity.grant_admin(auth, q)` / `revoke_admin(auth, q)` / `admin_grants(auth, q)` | the administrative grants an application holds, per `(realm, operation)`. **A grant names the realm the operation acts on**, so an application granted to create realm `site` cannot create realm `payroll`. An operation that is not administrative is refused with the list, so a grant cannot be made for a verb that needs none. |
| `identity.register_organization(auth, o)` | a tenant, in an **organization** realm. A consumer realm is refused by name: a consumer principal is not a tenantless organizational principal (§1), it is a principal in a different realm kind with its own identifier space, and the one change this design refuses outright is letting those two collapse. |
| `identity.organization(auth, q)` | a tenant's record, or `nothing`. A tenant that is not `active` denies everything inside it, which is the one lever an operator has that does not involve finding every grant. |
| `identity.add_member(auth, q)` | membership, which is a **separate lookup from identity** (§1): signing in establishes who somebody is, and belonging to a tenant is a second question with its own row. A principal this authority does not already know is **refused**, as is one from another realm — so an unrecognized identity arriving on an organization route cannot create a membership and cannot quietly register an account on the way. A member removed and added again is the same membership. |
| `identity.remove_member(auth, q)` / `identity.members(auth, q)` | how many memberships that ended, and who belongs now. Removing a member denies everything inside the tenant at once, because `authorize` asks for membership before it asks about grants. |
| `identity.grant_access(auth, q)` | a grant of one **operation** to one member, with an optional `resource`: no resource means every resource of that operation, and a named one means only that. Granting to somebody who does not belong is refused here rather than denied later, where it would read as a missing grant. |
| `identity.revoke_access(auth, q)` / `identity.grants(auth, q)` | how many grants that revoked, and what a principal holds in a tenant now. Revoked rather than deleted, so a grant that was once held is still answerable for. |
| `identity.register_realm(auth, r)` | the realm's id. Administrative; separately granted once there is an application credential to attach a grant to (§9b). |
| `identity.realm(auth, id)` | a realm's record, or `nothing`. |

### `identity_authority` — the core

Policy and the clock. Not an application's library: `identity` reaches it in
embedded mode and the local service runs it. Its verbs mirror the above, taking
a core rather than an authority — `identity_authority.start(options)`,
`capabilities`, `health`, `register_realm`, `read_realm`, `validate`,
`authenticate`, `authorize`, `begin_external`, `complete_external`,
`rotate_session`, `revoke_session`, `revoke_sessions`, `register_account`,
`enroll_factor`, `confirm_factor`, `present_factor`,
`generate_recovery_codes`, `notices`, `rotate_keys`, `register_organization`,
`read_organization`, `add_member`, `remove_member`, `members`, `grant_access`,
`revoke_access`, `grants`, `register_application`,
`rotate_application_secret`, `grant_admin`, `revoke_admin`, `admin_grants`,
`administrative`, `account`, `sessions`, `link_identity`, `unlink_identity`,
`close_account`, `interface_version` — plus
`identity_authority.new_id()`, which mints §6 rule 3's opaque identifier: 32
random bytes as base64url, 43 characters, carrying nothing a caller could parse,
and `identity_authority.local_issuer()`, the issuer a **local account** is
linked under. That value is in the database rather than only in the code: a
local account is a `linked_identity` row whose issuer is this authority, which
is how one account name stays one principal without a second table — the
uniqueness §5 already asks for is the one needed here.

| | |
|---|---|
| `identity_authority.perform(core, verb, arg)` | **one dispatch table, for both transports.** `identity` reaches a verb by name embedded and over a socket alike, and the local service calls this with the verb a request named. There is one table, not an embedded path and a service path that have to be kept in step — which is what makes §12's *modes* tier a measurement rather than a hope. An unknown verb is refused by name (`NO_SUCH_VERB`), because a client built against a later interface has to hear that. |
| `identity_authority.verbs()` | the verbs `perform` dispatches, so a service can say what it serves and a test can hold the list and the table to each other. |
| — and `perform` maps **any failure whose source is not this library** to `failure: "STORAGE"`, keeping the storage's own words in the message. §6 rule 2 says a verb answers "never … a store's own error"; the hazard in the obvious alternative is worse, since `validate` answering `nothing` on a storage failure is indistinguishable from "no such session" and a disk would sign everybody out. |

### `identity_store_gsql` — the first store driver

The only file in G-Integrator that names a table or writes SQL, and the only one
whose statements are `sql` blocks against a `database idstore()` role so the
path can be the deployment's. It makes no policy: when a session next falls
idle arrives as an argument.

| | |
|---|---|
| `identity_store_gsql.open(path, options)` | the store value, carrying its own `driver()` table — which is how "G-SQL is the first implementation, not the interface" is true of the code and not only of the prose. |
| `identity_store_gsql.driver()` | the function table the core calls through, so the core never names G-SQL. A second driver is a second library with a `driver()` of its own. |
| `identity_store_gsql.connect(path, options)` | the connection alone, creating the schema when the database is new. |
| `identity_store_gsql.close(handle)` / `health(handle)` | closing, and what can honestly be said about the storage. Like every other driver verb these take the **handle** — the connection — not the store record that carries it. |
| `put_realm` / `read_realm`, `put_principal` / `read_principal` | realms and principals. |
| `create_session` / `read_session` / `touch_session` / `revoke_session` / `revoke_principal_sessions` | sessions. `touch_session` is **given** the new idle deadline. |
| `put_transaction` / `take_transaction` | login transactions. **Taking consumes**: the claim is made by an `UPDATE` whose `WHERE` includes `consumed_at is null`, so of two callers presenting one state exactly one wins, whichever processes they are in. |
| `put_claim` / `take_claim` | verified external claims, consumed the same way and keyed by the reference's **hash**, so what the authority holds is never the credential. |
| `linked_of_principal(store, realm, principal)` | every identity a principal signs in with — what an account page lists. The local account is in it too, under this authority's own issuer. |
| `sessions_of_principal(store, realm, principal)` | the unrevoked sessions, with their devices, for the account page's device list. |
| `unlink_all` / `delete_all_credentials` / `revoke_all_grants` / `close_principal` | what closure does, each answering its row count so the verb can report what it removed. `revoke_all_grants` reads **by principal across organizations**, which is the one question the per-tenant read cannot answer. |
| `find_linked_identity` / `link_identity` / `unlink_identity` | the one-to-one binding of an external account to a principal per realm. |
| `put_admin_grant` / `admin_grants_for` / `revoke_admin_grant` | administrative grants, in a table of their **own** rather than an `access_grant` row with an empty organization. The two scopes are different things — a tenant grant answers "may this person do this inside Acme", an administrative grant answers "may this **application** do this to the realm" — and overloading one table on an empty string is how a tenant question comes to be answered by a realm-wide row one day. |
| `put_organization` / `read_organization` | tenants, keyed `(realm, id)`. |
| `add_member` / `read_membership` / `remove_member` / `members_of` | membership, ended by a `removed_at` stamp rather than a delete. `add_member` **restores** a membership that was ended rather than inserting a second one, since somebody removed and added again is the same membership and a second insert would be refused by the primary key for the wrong reason. |
| `put_grant` / `grants_for` / `revoke_grant` | grants, read unrevoked. The **resource rule** is deliberately not in the `WHERE`: an empty resource meaning "every resource of that operation" is policy, and policy in a statement is policy nobody reads, so the core matches it. |
| `put_credential` / `read_credential` | credentials. `read_credential` answers the row, `version`, `cost` and `last_counter` included. |
| `rehash_credential(store, c)` | §15's automatic upgrade, after a **successful** verification: the verifier and the parameters it was made with, together, answering its row count. `last_counter` is deliberately untouched — a password rehash must not reset a second factor's replay state. |
| `touch_credential(store, principal, kind, last_used)` | the `last_used` stamp alone, for a verification that needed no rehash. |
| `advance_counter(store, principal, kind, counter, last_used)` | **the atomic replay write**, answering 1 when this presentation was the one that moved the counter and 0 when another already had. `last_counter < :counter` is in the `WHERE`, so of two processes presenting the same code at the same instant — both of which read the same counter and both of which are arithmetically right — exactly one changes a row. The caller must read the count: the row count *is* the atomicity. |
| `replace_credential(store, c)` | a credential of that kind replaced **in one statement**, answering 1 when there was one to replace and 0 when there was none, so a caller can insert instead without having asked first. Deleting and then inserting would be two writes with a window between them, and a storage failure in that window would take somebody's second factor away while telling them it had been replaced. |
| `delete_credential(store, principal, kind)` | a credential removed, answering its row count. A pending enrollment is a credential of its own kind, so this is how one is cleared and how re-enrolling replaces a live factor. |
| `linked_account(store, realm, issuer, principal)` | `find_linked_identity` the other way round: the account **name** a principal is known by under one issuer, for a factor's label and for the rate-limit key the password path already uses. |
| `record_attempt(store, a)` | one sign-in attempt: realm, account, **method**, source, instant, outcome. A **throttled** attempt is deliberately not recorded by the core, or a refusal would extend the window that caused it and an account, once locked, would stay locked for as long as anybody kept knocking. |
| `attempts_by_account(store, realm, account, method, since)` / `attempts_by_source(store, realm, source, since)` | the attempts inside a window, as `{ at, ok }` with `at` in epoch seconds, for `accounts.rate_verdict` to count. Two reads rather than one with an `or`, because the two ceilings are different numbers and a single statement would make them one. The account read is **by method** and the source read deliberately is not: three wrong codes are not three wrong passwords and counting them together would let either lock the other out, while an address spending half its budget on passwords and half on codes is misbehaving by the same amount. |
| `reseal_credential(store, principal, kind, verifier, key_version)` | the second half of a key rotation: the sealed bytes and the version they are now under. The provider mints; the authority re-seals, because only the authority can reach both a key and a credential. |
| `sealed_credentials(store, below)` | every sealed credential still under a key version below this one — what a rotation walks. `key_version` is a **column** as well as being inside the sealed bytes, so "which rows still need the old key" is a question SQL can answer, which is what makes a rotation finishable rather than hopeful. |
| `count_sealed(store)` | how many credentials are sealed. Asked before an authority with freshly minted keys is allowed to start: a new key file beside credentials that are already encrypted means the keys were **lost**, not that this is a new deployment. |
| `put_recovery_code` / `unspent_recovery_codes` / `clear_recovery_codes` | ten rows per principal, each hashed on its own. The read answers only the unspent ones — a spent row is kept, because it is the record that it was spent, but it is never offered for verification again. `clear` is what regeneration does, and it takes the spent rows too: what was done with them is in the audit and the notice, and a retired verifier is not a record of anything. |
| `consume_recovery_code(store, id, at)` | 1 when this caller spent the code and 0 when another already had. **Consumed by the idiom `take_transaction` and `take_claim` already use**: `consumed_at is null` in the `WHERE`, so of two processes presenting one code exactly one spends it. The row count is the decision and the caller must read it. |
| `append_notice(store, n)` / `notices_for(store, realm, principal)` | what the authority recorded for somebody to deliver. Durable, because a caller that drops the value it was handed must not be the reason nobody was told. |
| `append_audit(store, a)` | the audit row's id. Actor, action, subject, outcome — and never a secret. |
| `identity_store_gsql.interface_version()` | the driver interface major; a core built against another refuses it by name. |

### `identity_local` — the local-service transport

**Both ends in one file**, so the framing cannot drift between them: a length
prefix written by one function and read by another, in two files, is the
classic place for a protocol to grow a half-byte disagreement that appears only
under load. A frame is a 4-byte big-endian length and that many bytes of
`serialize` output. There is no version byte — `serialize` carries its own (v3),
and the authority's interface major is answered by `capabilities`, which is the
first call every client makes.

| | |
|---|---|
| `identity_local.connect(options)` | the client's handle, from `{ path, timeout }`, or a raise. It does **not** soften a failure to reach the service into a value: §9d turns on the caller being unable to carry on, and `identity_deployment` words that refusal. |
| `identity_local.driver()` | the function table `identity` dispatches through — `{ transport, interface, call, close }` — so the application-facing library names neither this transport nor the core. |
| `identity_local.call(h, verb, arg)` | one request, one reply. A refusal is **re-raised with its own named code** rather than wrapped in a transport error, because §6 rule 7 promises a caller can branch on `error.details.failure` without knowing which transport it is behind. |
| `identity_local.close(h)` | closes the connection. The service carries on serving everybody else. |
| `identity_local.listen(options)` | the service's listener, with the socket created **owner-only**; the suite reads the mode back from the filesystem rather than from this line. |
| `identity_local.peer(c)` | what the service learns about the process at the other end and **how much of it is worth**: `{ pid, uid, gid, identifies, trusted }`. `identifies` is `"uid"` on POSIX and `"pid"` on Windows, where a pid is reusable and so is logged and never trusted as authorization (§9c). |
| `identity_local.take_request(c)` | one whole request from a watched connection, or `unknown` when the frame has not all arrived. |
| `identity_local.reply_ok(c, value)` / `reply_error(c, message, source, failure)` | the reply. A refusal crosses as its **words and its code**, since the raise happened in another process. |
| `identity_local.ceiling()` | the largest frame either end will read. A bad length is refused before anything is read, rather than waited on. |
| `identity_local.interface_version()` | the transport's interface major. |

### `identity_deployment` — configuration-driven initialization

**The only file that knows both halves**: that a store implementation called
`identity_store_gsql` exists, and that a transport called `identity_local`
exists. `identity` is handed a transport record carrying its own `call`,
exactly as the core is handed a store carrying its own driver — which is why
this file exists rather than its contents living in `identity`. The
application-facing boundary must not be the place where deployment modes are
enumerated, or adding a remote authority would change the boundary.

| | |
|---|---|
| `identity_deployment.open(options)` | `{ transport, interface, handle, driver, source }`. Naming `transport:` or handing in a `store:` is the programmatic form and then **no file is read**; asking for both that and `config:` is refused rather than silently resolved in one direction. |
| `identity_deployment.resolve(options)` | the configuration, as a record, from §9a's search order — the first place that **exists** wins. |
| `identity_deployment.search(options)` | that order as **data**: each `{ path, source }` in turn, so the suite asserts the order instead of inferring it, and a deployment can be told where it looked. |
| `identity_deployment.reached(link)` | §9d's refusal, worded outside the frame that armed `on error goto next`: `"identity: the configured local authority at … cannot be reached; this is not a reason to start an embedded one"`. `_local` names no store, so there is no branch there that *could* open one — the refusal is the only thing that path can do. |
| `identity_deployment.config_keys()` | the settings a configuration may carry. An unknown one is refused **with this list**: a misspelling that silently did nothing is how a deployment ends up in a mode nobody chose. |

A `client_secret` written as a `{file}` reference — §9a's own spelling — is read
from that file, so the secret lives behind its own permissions and never in the
configuration text. A `session:` written in durations becomes the core's
seconds here, once, which is the reason the format is `notation` rather than
JSON.

### `identity_service` — the authority as a process

The **same** authority, not a second implementation of it: it owns a store,
starts `identity_authority`, and answers requests by calling `core.perform` —
the one dispatch table `identity`'s embedded transport calls too. What the
service adds over the embedded path is exactly three things, and each is a place
a defect could live: the frame; `serialize`, which decides what may cross; and a
refusal's words and named code travelling as data rather than as a raise.

| | |
|---|---|
| `identity_service.serve(options)` | runs until an orderly stop. `{ config, ready, create, stop_after, quiet }` — `ready` is a file the socket path is written into once listening, so a caller **waits for the fact** rather than sleeping and hoping; `stop_after` is a ceiling so a service a test started can never outlive the test. The ordinary stop is SIGTERM, turned into one event by `watch(process.stopping)`, after which the listener takes its socket path with it. |

**A verb that refuses must not end the service.** One application presenting a
consumed claim reference is an ordinary refusal; a service that died of it would
turn every such refusal into an outage for every other application on the
socket. Each request is answered in a frame of its own. The same holds for a
reply that **cannot be written**: `serialize` refuses a connection by name, so an
authority verb that answered with its store's handle costs that one call —
refused as `NOT_A_VALUE` — rather than the service. §6 rule 2 is enforced here
by a builtin and paid for by one request.

Run it as a program (`tests/identity/service_main.bas` is the whole of it):

```basic
load identity_service as svc

program main( args )
    exit(svc.serve({ config: args[0], ready: args[1] }))
end program
```

and `gbasic --build service_main.bas -o g-integratord` makes that an executable
carrying its own libraries — the deployment §9a describes: the same binary, a
different configuration, no recompile.

### `accounts` — local credentials and factors

**Where `oidc` sits, and for the same reason.** An application that verified its
own password would hold the verifier and would be the place the rate limit
lived, which is the arrangement §7 exists to prevent — so `identity` does not
load this file and cannot; the core does. Every function here is pure, with the
one exception the work cannot avoid and which is named rather than hidden:
`new_verifier` and `baseline` draw randomness, because a verifier anybody could
predict is not one. Nothing reads a clock or a store, so a verdict is testable
against a stated instant rather than against whatever the machine thought the
time was — and the replay state is **decided** here and **persisted** by the
core, because only the core can make that write conditional.

| | |
|---|---|
| `accounts.defaults()` | the policy, in one place so the document and the code cannot disagree: `minimum_length`, `maximum_length`, `attempt_window`, `attempt_ceiling`, `source_ceiling`, `factor_ceiling`, `recent_authentication`, `recovery_codes`, `recovery_length`, `totp_digits`, `totp_step`, `totp_window`. |
| `accounts.policy([options])` | those defaults with a deployment's overrides merged in, refusing a field it does not define by name and listing the ones it does. `unknown` and `nothing` both mean "said nothing", because a caller reaching an absent field gets the first and one passing no options at all gets the second. |
| `accounts.normalize_account(account)` | one spelling of an address, folded and trimmed. Two spellings must be **one** account or an attacker registers the other one; the interior is left alone, because a local part is the provider's business and this is not an address parser. |
| `accounts.password_problem(secret, policy)` | a sentence, or the empty text. An answer rather than a raise: whether a password is acceptable is something the core tells a person, and a raise would make every caller catch to say it. |
| `accounts.new_verifier(secret)` | `{ verifier, version, cost }`. `version` and `cost` are written **from the first commit**, which §15 asks for by name: the day the runtime takes a cost argument, a credential already records what it was made with and can be rehashed with no migration. |
| `accounts.cost_of(hash)` | the parameter field the backend embedded, read from the hash **itself** rather than from a table, so it is this build's answer about this credential — which is the comparison the rehash turns on. |
| `accounts.baseline()` | `{ decoy, cost }` from **one** hash, made once when an authority starts. The decoy is the point: without it an unknown account is answered without hashing anything while a known one costs 12 ms, so §11's uniform answer is uniform in words and enumerates accounts by the clock. Measured at 108× on 2026-12-29 with the decoy cut out. |
| `accounts.verify_password(secret, credential, now_cost)` | `{ ok, rehash }`. A stored hash this build cannot read answers `ok: false` rather than raising, because a raise would be an answer that differs from a wrong password. The rehash flag is set only on **success**, when the password is in hand; rehashing on failure would let an attacker time the difference. |
| `accounts.denied()` | the **one** value every way a sign-in can fail to identify somebody answers with. Two branches that each built their own refusal are two branches that drift, so the suite compares the unknown-account answer and the wrong-password answer byte for byte. |
| `accounts.throttled(retry_after)` | the rate-limit answer, deliberately **different** from `denied()`: it says nothing about whether the account exists — an attacker learns only that this name has been tried often, which they knew, having tried it — and a person who has forgotten their password needs to be told to wait rather than told again that it is wrong. |
| `accounts.rate_verdict(attempts, at, ceiling, window)` | `{ allowed, counted, retry_after }` over rows the core read. Only **failures** count: somebody signing in correctly forty times in a minute is a busy person, and counting successes would let one make the next one wait. `retry_after` runs until the **oldest** counted failure leaves the window, not a fixed sleep — a fixed one lets an attacker spend the ceiling, wait it out and spend it again, forever. |
| `accounts.totp_options(policy)` | the policy as `otp`'s own options — `{ digits, period, skew, algorithm }`. `otp` owns the arithmetic and the replay verdict; what lives here is the policy it is asked under, so a code typed at one authority is read the same way by every process serving the same store. A factor whose period differed between two processes would accept a code at one and refuse it at the other, which reads as a clock fault and is not one. |
| `accounts.new_totp(issuer, account, policy)` | `{ secret, uri, digits, period, algorithm }` — a new shared secret and the `otpauth://` URI an authenticator app scans. The second of this library's two named exceptions to purity: a secret a caller could predict is not one. |
| `accounts.check_code(secret, typed, last_counter, at, policy)` | `otp.check`'s own `{ ok, counter, code }` under that policy. `last_counter` is passed through rather than defaulted, for `otp`'s stated reason — the argument easiest to forget is the one replay turns on — and the counter it answers is what the core must then persist **conditionally**. |
| `accounts.bad_code()` | the answer for a code that is simply wrong. An **answer**, because the person holding the session has already identified themselves, so there is nothing here to enumerate and somebody who mistyped six digits needs to be told so rather than to catch a refusal. A code already spent is refused by name instead (§3's table), a correct code presented twice being a replay and not a typing mistake. |
| `accounts.recently_authenticated(login_at, at, policy)` | whether a login is recent enough to enroll or present a factor (§3's table, §12). Measured from the **login**, not from the last request, which is why rotation carries `created` forward: a session that stays busy is not thereby recently authenticated. |
| `accounts.seal_secret(secret, key, version, context)` / `open_secret(sealed, key, context)` | a TOTP secret sealed and opened with **AES-256-GCM**, through the runtime's own libcrypto builtins — nothing here implements a cipher. A password is stored as something that cannot be turned back into the password; a shared secret has to be readable by the authority or it cannot make the code it is checking, so encryption at rest is the only protection available and §5 requires it. `open_secret` answers `{ ok, secret }` and never raises, because "this will not open" is a fact the core reports differently from "that code is wrong". **The key version and the context are both authenticated**: the additional data binds a sealed secret to its key version *and* to the row it belongs in, so one cannot be lifted from one principal's row and dropped into another's. |
| `accounts.sealed_version(sealed)` / `is_sealed(text)` / `seal_context(principal, kind)` | the key version a sealed secret names — read from the secret itself as well as recorded in its row, so neither can be believed over the other — and the row it belongs in, as authenticated data. |
| `accounts.new_recovery_codes(policy)` | ten independently generated 128-bit codes, grouped for a person to copy down. **Independent** because a set derived from one seed is one secret wearing ten hats: an attacker who learns the seed learns every code, and the whole point of ten is that spending one leaves nine. |
| `accounts.normalize_code(typed)` | what a presented code is compared as: separators and case are presentation and the code is the hex underneath. Refusing somebody's correct code over a trailing space is a support call, not a security property. |
| `accounts.random_hex(n)` | n random bytes as hex, for the decoy's own unguessable password and for recovery codes. |
| `accounts.interface_version()` | the interface major, as §3 versions everything else. |

**Two ceilings, because one is a denial of service.** Keyed on the account
alone, anybody who knows an address can lock its owner out by failing against
it; keyed on the source alone, one shared office address locks out colleagues.
The core asks twice — once for this account, once for this source — and
`rate_verdict` is told which ceiling to apply, which is why the two are separate
reads and separate numbers rather than one clever statement.

### `identity_keys_local` — protected local key storage

**The first key provider, not the interface.** §5 says a TOTP secret is owed
encryption at rest, "which is itself a key, with its own rotation", and this is
where that key lives: in a file the authority owns, outside the identity
database, never in the repository and never in a log. An OS credential store,
Azure Key Vault or an enterprise KMS is a **second library** with a `driver()`
of its own and nothing else to change — the same arrangement
`identity_store_gsql` has, and for the same reason. `identity` names no
provider, so introducing one later changes no application's code.

**What "protected" means here, stated rather than implied**, because a word like
that can cover anything: the key file is `0600` in a `0700` directory, both set
when it is created; a key file anyone else can read is **refused rather than
used**, with the mode read from the filesystem and not remembered from when it
was written; the directory is the authority's, beside the database and never
inside it, so a backup of the database is not a backup of the keys; and a key
is never printed, returned to an application, or written anywhere but this file.
That is file-system protection and nothing more — which is exactly where the
next provider earns its place, and this one does not pretend otherwise.

| | |
|---|---|
| `identity_keys_local.open(path, options)` | the provider value, carrying its own `driver()` table. `create: false` refuses a key directory that is not there rather than making one. Answers **`created: true`** only when this call minted the first key, which is what lets the core refuse to start when a key file has gone missing while encrypted credentials remain. |
| `identity_keys_local.driver()` | the function table the core calls through, so the core never names this library. |
| `current(handle)` | `{ version, key }` — the key to seal **with**, 32 raw bytes for AES-256. |
| `key_of(handle, version)` | the key a sealed secret needs, by version, **refused by name** when this file does not hold it — never minted, never substituted. A caller handed a fresh key here would be handed something that decrypts nothing, and the failure would surface as "that secret is corrupt" rather than as "the key for version 3 is not here", which is the difference between an operator restoring a backup and an operator re-enrolling every factor. |
| `versions(handle)` | every version this file holds, in order. What "and the old ones are still here" is checked against. |
| `rotate(handle)` | a new current version, **the old ones kept**, answering the new number. Rotation is two halves and this is only the first; the second is re-sealing what the old key protects, which the authority does. An old key must stay until nothing needs it, or rotation would be deletion. |
| `export_keys(handle)` | the backup. What comes back **is** the key material, every version of it, so it is handled as the secret it is. The authority exposes this through no verb; an operator calls it, or copies the file, which is the same bytes. |
| `import_keys(handle, bundle, options)` | the restore, refusing to write over a key file that is already there unless told `{ replace: true }`, because restoring onto live keys is how a restore destroys what it was meant to protect. The bundle is validated before anything is written. |
| `protection(handle)` | `{ mechanism, checked, note }` — **which mechanism protects the key file on this platform, and whether this library can check it**, which are not the same question. `mode` and `checked: true` on POSIX, where the mode is read from the filesystem on every read. `dacl` and **`checked: false`** on Windows, where the protection is a protected owner-only DACL applied at creation and nothing in gBASIC's API reads an ACL back. The authority reports the mechanism through `capabilities.key_protection`, so a deployment can see which of the two it is relying on. **Measured on Windows 2026-12-30** (the win11 VM, gBASIC 0.12.0, which postdates the DACL work): the provider wrote its key file, `Get-Acl` reported `OWNERONLY 1 rule(s)` — inheritance blocked, one access rule, the owner's — and `permissions` reported `0666` for that same file, which is the defect the platform branch exists to avoid. Had the mode check stayed in force there it would have refused a key file that was correctly protected. |
| `close(handle)` | nothing is held open; the verb exists because the driver contract has one and a provider that *did* hold something must be reachable the same way. |

**The handle is the path, and every read goes to the file.** Two authorities over
one store share one key file, so a rotation performed in one process has to be
visible in the other; caching the key material in a record would make that a
question of which process rotated. A file read is microseconds against a 12 ms
hash, so the arrangement costs nothing worth keeping.

---

## 20. Increment 3, step 1: local credentials, built 2026-12-29

Registration, password sign-in, the uniform answer and per-attempt rate
limiting. TOTP enrollment with atomically persisted replay state, recovery
codes and recent-authentication are steps 2 and 3; the `credential` table
carries `last_counter` from this commit so neither needs a migration.

**A local account is a linked identity whose issuer is this authority.** Not a
new table: `linked_identity` is already unique on (realm, issuer, subject) (§5),
and that is exactly the constraint a local account needs — two principals for
one account name is the same defect as two for one Google account, and §5 says
so about the external case already. The issuer is `identity_authority.local_issuer()`
rather than a literal in four places, because the value is in the database and
an operator reading those rows has to be able to recognise it.

**The asymmetry with `external` is deliberate, and it is the whole of §11's
uniformity requirement.** An external authentication that fails is a replay or a
forgery — the caller's error — and is refused by name. A password that fails is
an **answer**, given to somebody who may simply have mistyped, and every way it
can fail returns `accounts.denied()`: built in one place so two branches cannot
drift into telling an attacker which accounts exist. A missing *field* is still
refused, because that is a programming error rather than an answer.

**What the suite measures, and the control that makes it evidence.** The
`accounts` tier compares the unknown-account answer and the wrong-password
answer **as bytes** — `serialize`'s bytes, which is what the local transport
actually sends, so it compares what a caller can see rather than one field
somebody remembered to check. That is necessary and not sufficient: two answers
that read alike but take different lengths of time are not the same answer. So
the `uniform` tier states the two **timings** as a ratio with a band of 0.5 to
2.0 — never an absolute figure, since the cost is the machine's and a bound on
it has no defence under load — and runs the same measurement against a copy of
the core with the decoy verification cut out, which must fall **outside** the
band. It does: **1.01 real, 0.0106 perturbed** on 2026-12-29. Without the decoy
an unknown account is answered 108 times faster than a known one, which is an
account-enumeration oracle readable with a stopwatch.

**A throttled attempt is not recorded**, and the `ratelimit` tier's recovery is
what proves it. Were it recorded, every refusal would extend the window that
caused it, and an account, once locked, would stay locked for as long as anybody
kept knocking — a denial of service anyone could mount against any address they
knew. The tier therefore runs a two-second window, throttles the account, fails
twice more while throttled, asserts those added **no rows**, waits the window
out and signs in again. It also asserts the thing a check of the refusal alone
would miss: while throttled, **the correct password is refused too**. A limit
that let the right password through would stop nobody, the right password being
what an attacker is looking for.

**And one thing the clock could not witness.** A check that the non-rehash path
still wrote `last_used` was written against two sign-ins and failed: this
runtime's clock stops at seconds by design, so both recorded the same instant
and the check was asserting the resolution of the clock rather than the write.
The witness is the attempt log instead, which counts rather than times.

---

## 21. Increment 3, step 2: the second factor, built 2026-12-29

TOTP enrollment, presentation, and the replay state persisted atomically.
Recovery codes, notify-and-revoke and the rest of §12's step 3 are next; nothing
here needs a migration for them, the `credential` table having carried
`last_counter` since step 1.

**Enrollment is two calls, and that is a security property rather than a
preference about flows.** `enroll_factor` hands out a secret and a URI;
`confirm_factor` takes a code made with it, and only then is the factor live. A
factor that went live the moment its secret was handed out would lock a person
out of their own account every time they failed to finish — a mistyped secret, a
closed tab, a phone that could not scan — and the only way back would be the
recovery path the factor exists to protect. The pending secret is a credential
of its own **kind**, so an enrollment in flight never touches a live factor:
somebody holding a stolen session cannot take the factor away by starting an
enrollment, and a person who has one and wants another keeps the old one until
the new one is proved. The suite asserts both halves — a pending enrollment
cannot be presented, and while one is pending the old factor still works.

**The counter is written with the factor, from the code that proved it.** So the
code that confirmed an enrollment cannot afterwards be presented, which is the
replay rule applying to its own first use rather than starting a step late.
Whatever watched a person set the factor up saw that code.

**A presentation rotates the session.** §10 rotates the identifier after any
privilege change, and gaining a second factor is one — so `present_factor`
answers a session in `authenticate`'s own shape, at strength `"totp"`, and the
previous identifier stops validating. `created` and the absolute deadline are
the original login's in the new row: a factor cannot extend a login past the
limit its realm set, and "recently authenticated" is a question about the login
rather than about the identifier, which is why rotation carries `created`
forward.

### The control §12 asks for, and why a one-process check is not it

§12's own words: *two concurrent presentations of the same TOTP code, one of
which must lose.* Presenting a code twice **in sequence** is refused by the
counter the first presentation stored — and a fixture that only did that stays
green against the defect this exists to catch, which is the idiom *read the
counter, compare, write it back*. That idiom is correct in one process and wrong
in two: between the read and the write, a whole presentation of the same code
fits.

So the write is conditional, and the condition is in the `WHERE`:

```sql
update credential set last_counter = :counter, last_used = :last_used
where principal = :principal and kind = :kind and last_counter < :counter
```

`rows_affected` is then the decision. Of two processes that read the same
counter and are both arithmetically right, exactly one changes a row; the other
is refused as the replay it is. **The row count is the atomicity**, which is why
the core reads it and would otherwise have had to write the slower, wrong idiom.

The `replay` tier is two processes against one store, released together by a
gate file, both presenting **one code their parent computed** — the same six
digits, not two codes that happen to agree — with everything expensive done
before the gate so that what follows it is the presentation alone. Measured
2026-12-29: `REPLAYED ok`, and the stored counter is the presented code's own,
so the win was the write. **The control:** with `last_counter < :counter` cut
out of that `UPDATE`, the same race answers `ok ok` — a code usable twice, by two
people, which is the whole failure a second factor exists to prevent.

### The lockout, which is what makes six digits enough

Three candidate codes out of a million per attempt is nothing against unlimited
attempts, and `otp.bas` names a missing lockout as one of the three defects it
exists to prevent. The factor's per-account ceiling is its **own**
(`factor_ceiling`, 5 by default) because five wrong codes mean something ten
wrong passwords do not, and the attempt rows carry the **method** they were
attempts at so neither can lock the other out. The source ceiling deliberately
does not filter by method: an address spending half its budget on passwords and
half on codes is misbehaving by the same amount. The throttle is read **before**
the code, so a correct code presented while throttled is refused too — a limit
that let the right code through would stop nobody, the right code being what is
being guessed.

### What is deliberately still not here

**A TOTP secret is stored in the clear.** §5's table says what it owes:
*encrypted at rest, which is itself a key, with its own rotation.* That is a
key-management decision and not a line of code — where the key lives, how it
rolls, what happens to enrolled factors when it is lost — and writing it into
this increment would have been choosing it quietly. The column, the verifier
shape and the per-credential `version` are ready for it; the decision is
Matthew's and is named here rather than left to be discovered by somebody
reading the table.

**Re-enrolling replaces the live row in one statement.** `replace_credential`
answers whether there was a row to replace, so the core updates where a factor
exists and inserts where none does. The obvious shape — delete, then insert — is
two writes with a window between them, and a storage failure inside that window
would take somebody's second factor away while telling them it had been
replaced. The pending row is cleared afterwards, where a leftover is harmless
and the next enrollment removes it anyway.

**WebAuthn is §13's**, still, and says so by `capabilities` not listing it:
verification needs a CBOR decoder that does not exist anywhere in this tree, and
that is a suite of its own rather than a tier of this one.

### What building it found

A driver signature changing broke two fixtures of step 1 — `attempts_by_account`
gained its `method`, and the `accounts` and `ratelimit` tiers both went red at
once. That is the arrangement working: the attempt rows are read by the fixtures
*through the driver*, because an application cannot reach the store (§7), so a
change to what the core asks of storage is visible to the suite rather than only
to the core.

---

## 22. Increment 3, step 3: recovery, and secrets at rest, built 2026-12-29

Single-use recovery codes, encryption at rest for TOTP secrets, and the rule
that replacing a factor needs proof of the factor. Matthew settled the
encryption decision on 2026-12-29 and made it **required before increment 3 is
complete**, which is why it is here rather than filed: an increment that shipped
factors with their secrets in the clear would have left §5's row open while
every other part of it was closed.

### Secrets at rest

**AES-256-GCM, through the runtime's own libcrypto builtins.** Nothing in
G-Integrator implements a cipher; a cipher written in a standard library is a
defect waiting for its first ciphertext. Both the **pending** and the **active**
secret are sealed — a secret somebody abandoned half way through an enrollment
is as much a secret as one they finished with, and a database backup carries
both.

**The key version and the row are both authenticated.** The additional data
binds a sealed secret to its key version *and* to the `(principal, kind)` it is
stored under, so a sealed secret cannot be lifted from one principal's row and
dropped into another's: the open fails rather than handing the second principal
the first one's factor. It costs nothing, and it is why confirming an enrollment
**re-seals** rather than copying the pending row's bytes into the live row — the
binding doing its job rather than getting in the way.

**The key lives outside the identity database, under the authority's control.**
`identity_keys_local` is the first provider (§19); the default path is derived
from the store path with `-keys` appended, which is beside the database and
never inside it, so a backup of one is not a backup of the other. The provider
arrives at the core as a value carrying its own `driver()` table, the same
arrangement the store has, and **`identity` names no provider at all** — which
is what makes "an OS credential store, Azure Key Vault or an enterprise KMS,
later, without changing the identity API" true of the code rather than of the
prose. None of those is built, as Matthew asked; a configuration naming one is
refused by name with the list, so a deployment hears that it is not here instead
of quietly getting a file.

**A factor cannot exist unsealed.** An authority with no key provider refuses
`NO_KEYS` by name the first time a factor is reached, rather than taking a
quieter path; `capabilities` reports `secrets_encrypted` and `key_provider`, so
a deployment can *check* rather than trust. Verbs that touch no factor —
password, external, validate, authorize — are unchanged and need no provider.

### Versioned keys, rotation, backup, and the refusals

| | |
|---|---|
| **versioned** | every key has a number; a sealed secret names the one it needs, both inside its bytes and in a `key_version` **column**, so "which rows still need the old key" is a question SQL can answer |
| **rotation** | `rotate_keys` mints a new current version *and* re-seals what the old one protects. An old key is **kept** — a deployment decides when nothing needs it, and deleting it as part of rotation would make rotation deletion |
| **backup / restore** | the provider's `export_keys` / `import_keys`, or a copy of the file, which is the same bytes. A restore refuses to write over a live key file unless told `{ replace: true }` |
| **a key file others can read** | **refused, not used** — and not repaired, because a key that has been world-readable has to be assumed read |
| **a version that is gone** | refused by name, pointing at the backup. Never minted: a replacement key decrypts nothing, and the failure would read as "that factor is broken" rather than "the key is not here" |
| **a fresh key beside sealed credentials** | **the authority will not start.** This is the one way a key provider can quietly destroy data, and the provider cannot see it coming — it cannot see the database — so the provider says whether it *minted* its first key and the core asks the store how many secrets are sealed |

That last row is Matthew's "never silently generate replacement keys for
existing encrypted credentials", and the `keys` tier checks it by doing it:
delete the key directory, start an authority that may create one, and the start
is refused `KEY_LOST`. **The control** is the same provider against a store with
nothing sealed, which starts — so the refusal is about the credentials and not
merely about the keys being new.

The tier also measures **when a backup was taken**, which turns out to be the
whole of whether it restores anything: the bundle from before a rotation holds
version 1 only, so putting it back leaves a row that names version 2 unreadable,
and says so by the same name. Then the bundle from after the rotation is
restored and the factor reads again.

### Replacing a factor needs the factor

Matthew asked this to be confirmed. It was **not** true as step 2 shipped, and
it is now: step 2 gated `enroll_factor` and `confirm_factor` on *recent
authentication*, and a recently authenticated session is exactly what having the
password buys. A thief with the password could have replaced the factor with one
of their own and walked around it rather than through it.

So the session carries `factor_at` — when a factor was last **proved** on this
login — stamped by `present_factor`, carried through rotation, and answered by
`validate` so an application can ask the same question. Replacing a factor, or
regenerating a recovery set, needs that stamp to be present and recent; the
refusal is `NEEDS_FACTOR_PROOF` and it names the two ways through, which are
§12's two: present the factor that is enrolled, or complete recovery. A first
enrollment, with nothing to bypass yet, still needs only a recent login.

**Recovery is the second way deliberately.** A person who has lost their phone
has no way to present the factor, and a factor that could never be replaced
without itself would make every loss permanent — which is what recovery codes
are for, and why using one revokes and notifies.

### Recovery codes

Ten independently generated 128-bit codes, hashed individually, shown once,
rate-limited, and consumed atomically — Matthew's specification, and each clause
has a reason the suite checks:

- **independently generated**, because a set derived from one seed is one secret
  wearing ten hats: an attacker who learns the seed learns all ten, and the
  whole point of ten is that spending one leaves nine.
- **128 bits**, because a recovery code is a password that bypasses a factor and
  it is never typed from memory, so there is no reason to make it guessable for
  the sake of being short.
- **hashed individually** with the same treatment a password gets, `version` and
  `cost` recorded per row as §5 asks, because a stolen recovery list is a bypass
  of the whole factor. The fixture reads the rows through the driver and asserts
  no code's own text is in any of them.
- **shown once**, in the answer to `generate_recovery_codes` and nowhere else.
- **rate-limited** under a ceiling of its own, counted by method like the
  factor's, and the throttle is read **before** the code — so a real code
  presented while throttled is refused too.
- **consumed atomically**, by the idiom `take_transaction` and `take_claim`
  already use: `consumed_at is null` in the `WHERE`, and the row count is the
  decision.
- **regeneration invalidates the previous set**, spent rows included: what was
  done with a spent code is in the audit and the notice, and a retired verifier
  is not a record of anything.
- **notify and revoke.** Recovery is the path somebody takes when they have lost
  the factor, and the path an attacker takes when they have taken it, so every
  *other* session of that principal goes and a notice is recorded. The session
  that recovered is **rotated, not revoked**: a person who has just proved
  possession of a recovery code is the one who needs to go and replace their
  factor, and revoking them too would block the only way forward with the step
  that was meant to open it.

**The notice is recorded and handed back.** This authority has no mailer and §5
gives it none; it knows a code was used, and only the application knows the
address to tell about it. A row, because a caller that drops the value it was
handed must not be the reason nobody was told.

**A spent code answers as a wrong one**, deliberately: it is no longer among the
unspent rows, so it is indistinguishable from a code that was never issued,
which costs nothing to keep and tells an attacker nothing. `REPLAYED` is for the
case a sequence cannot reach — two processes presenting one code at once.

### The same concurrency discipline, applied twice

Matthew asked for it by name, and it is the same shape in both places: the
winner is decided in the `WHERE` of an `UPDATE` and the row count is the
decision. The `replay` tier now runs **two races**, each with two processes
released together by a gate file at one code their parent computed:

| | measured | with the condition cut out |
|---|---|---|
| TOTP counter (`last_counter < :counter`) | `ok REPLAYED`, the stored counter the presented code's own | `ok ok` |
| recovery code (`consumed_at is null`) | `ok REPLAYED`, nine of ten left | `ok ok` |

The loser of the recovery race may answer `REPLAYED` **or** `NO_SESSION`, and
both are losing: spending a code revokes the principal's other sessions, one of
which is the loser's, so whether it reaches the consume or finds its session
already gone depends on where in its own call the revocation lands. What must
never happen is two winners.

### A recovering session is restricted to recovering

**Settled by Matthew on 2026-12-29, and it was not true when step 3 was first
written.** A recovery presentation rotated the session to strength `recovery`
and that session then validated and authorized like any other — so accepting a
recovery code granted unrestricted access, which is precisely what a recovery
code must not be. It is a **bypass** of the second factor, and accepting one
cannot be the same thing as having passed it.

| | |
|---|---|
| `authorize` | **denies**, before the organization is read and before any deployment policy is consulted, so a policy cannot accidentally allow what a recovery code was never proof of. The principal is still derived, so a recovery page can greet the person it belongs to. |
| `validate` | answers the record with **`restricted: true`**. It cannot answer `nothing` — the recovery flow itself validates — so the fact is reported rather than hidden. |
| still permitted | finishing recovery: `enroll_factor`, `confirm_factor`, signing out. Blocking those would block the only way forward with the step meant to open it. |
| what lifts it | **a factor proved** — presented, or confirmed. Confirming is what completing recovery *means*: the code it checks is a presentation of the new factor, so the requirement is restored rather than waived. |

**Derived, not stored.** A session carries strength `recovery` only from a
recovery presentation, and only a factor proof moves it off — so the fact lives
where §10 puts it and the policy reading of that fact lives in one function,
rather than in a second column that could disagree with the first.

**Regenerating the recovery set needs the factor itself**, never a recovery
code. The asymmetry with replacing a factor is the point of both rules: recovery
exists so a lost factor can be replaced, so a recovery proof is good for exactly
that — but minting ten fresh bypasses from the one just spent is an attacker
with a single stolen code turning it into a permanent way in. Where **no factor**
is enrolled the account's own password is presented in the call (Matthew,
2026-12-30): a recent session is what somebody who stole one has, and an account
with no local password and no factor has nothing this authority can
re-authenticate against, so it is refused rather than waved through on the
session's age.

**What is automatic, and what is the application's.** `authorize` is automatic.
The `validate` door cannot be made so: gBASIC has no closures and no
library-level state, so an authority cannot be captured inside a `check(req)`
function and there is no middleware object to ship. What is held to account is
the predicate an application copies, which §10 carries — validate, then refuse a
restricted session before answering a principal — and
`tests/identity/recovery_test.bas` holds the same three lines to it.

### Windows: the same protection, a different mechanism, and one gap

Asked to confirm that the Windows provider enforces equivalent protection,
**investigating it found a defect rather than a confirmation.** There
`permissions` synthesises `mode` from the read-only attribute alone — `0666`, or
`0444` when set — so the provider's own mode check would have answered
`KEYS_EXPOSED` on *every* read, refusing every key file it had correctly
protected; and `chmod` expresses only the owner write bit and warns (2114),
which would have been a warning per key write about something the platform
cannot do.

The mechanism was already there and already reached: `temp_file` creates with a
**protected owner-only DACL** (`src/platform_win32.c`, `owner_only_attributes`),
blocking inheritance, and `atomic_replace` re-links that same file — so the key
file is never visible under the parent folder's inherited ACL, which is the
window a later `chmod` would leave. That code exists because of this exact
hazard, measured on Windows 2026-10-17: with `%TEMP%` on a shared folder, a temp
file holding a secret was readable by INTERACTIVE, SERVICE and BATCH while
`permissions` reported `0666`.

So the mode is set and re-checked where a mode is the control and left alone
where it is not; `protection(handle)` reports the mechanism **and whether this
library checked it**; `capabilities.key_protection` carries it.

**Verified by something other than the code that applied it.** The `keys` tier
inspects the written file with PowerShell `Get-Acl`
(`tests/identity/key_acl.ps1`), asserting two separate things because either
alone is worthless: that inheritance is blocked, and that every access rule
names this account. PowerShell is the suite's dependency and never the
library's. **Measured on Windows 2026-12-30** (the win11 VM, gBASIC 0.12.0,
which postdates the DACL work): `OWNERONLY 1 rule(s)`, beside `permissions`
answering `0666` for that same file.

**And one gap, named rather than left to be discovered.** On POSIX the mode is
re-read on every read, so a key file exposed *after* it was written is caught.
On Windows it cannot be: re-checking is the question gBASIC's API does not
offer. Filed as a prospective 1.1 filesystem/runtime enhancement — native ACL
inspection, enough to answer "is this ACL protected, and does it grant anyone
but me" — and recorded in `DOGFOOD.md` with a probe in
`tests/run_limitations.sh`, so the ledger goes red the day it lands.

### Who delivers a notification

The authority records **that** it happened, durably, and hands the same value
back from the call that caused it. **Delivery, retry and delivery status are the
consuming application's**, outside G-Integrator (Matthew, 2026-12-29). No mail
service is built in and none is planned: the authority knows a recovery code was
used, and only the application knows the address, the channel, and whether the
person must be told twice.

### What is deliberately still not here

**"Protected" means the file system, and nothing more.** A 0600 file in a 0700
directory, outside the database, refused when the mode is wrong — that is real,
checkable protection against a copied backup and a careless `chmod`, and it is
not protection against anybody who can read the authority's own disk as the
authority's own user. That is where a credential store or a KMS earns its place,
and the provider interface is what makes adding one a second library rather than
a change to anything an application calls.

**Passphrase-wrapping the local key file** was considered and left out: it would
move the secret to wherever the passphrase lives, which is the same question one
step along, and Matthew asked for the additional providers *not* to be built now.

**WebAuthn remains §13's.** Verification needs a CBOR decoder that does not
exist anywhere in this tree, and that is a suite of its own.

### What building it found

**`mid` is 0-based in this runtime**, and the grouping walk for a recovery code
was written with the 1 every other BASIC wants. The result was a code of 31 hex
digits instead of 32 — four bits short and missing its first digit — and
everything about it looked right: ten distinct codes, grouped, verified,
consumed. The check that catches it counts the digits, and it is in the fixture
now; the lesson is the general one, that a value which *looks* like a secret is
not evidence about how much of a secret it is.

**A driver signature change is visible to the suite**, again: `attempts_by_account`
gaining its `method` in step 2 broke two of step 1's fixtures at once, because
the fixtures read attempt rows *through the driver* — an application cannot reach
the store (§7), so a change to what the core asks of storage shows up where it
can be seen.

---

## 23. Increment 4: organizations, and the application principal, built 2026-12-30

§12's increment 4 is Draft 0.2 §13.1's **native organization proof**: a tenant,
local people, a native service and scoped access, **with no Google, GitHub or
GCorp anywhere in the run**. It shipped in two commits, and the second closed a
row that had been open and named since increment 2.

### Step 1: the tenant, its members, and what they may do

`register_organization`, `add_member`, `remove_member`, `members`,
`grant_access`, `revoke_access`, `grants`. A tenant belongs to an
`organization` realm and is refused in a consumer one, by name, because a
consumer principal is not a tenantless organizational one and silently
accepting it would make the two realm kinds mean the same thing.

**Membership is a separate lookup from identity, which is §1's rule and is what
the tier measures.** A principal this authority does not know cannot be made a
member: the refusal names the principal and says that membership is a lookup
from an identity that already exists, never a way to create one. Neither
refusal leaves a half-made row behind.

Access is granted as `(operation, resource)`, and a grant whose resource is
empty means every resource of that operation — one row rather than a row per
object, which is what makes "can this person do this at all" answerable without
enumerating the objects.

**The control is the part worth recording, because the first attempt at it
passed for the wrong reason.** To show that the membership check *decides* the
answer rather than merely existing, the first perturbation cut the denial out
of a copy of the core — and the perturbed run died of a runtime error. That
proves the check is *reachable*, not that it is *load-bearing*: a crash is not
a wrong answer. The control now **plants a membership where the lookup found
none**, so the grants are left to decide alone, and the proof then fails on
exactly the removed-from-the-tenant check and on nothing else.

The fixture also asserts that **no provider is even configured** during the
run. An authority that merely declined to use Google would prove nothing; one
that has no Google to use proves the organizational path depends on no external
platform, which is the whole claim.

### Step 2: the application principal (§9b)

`register_application`, `rotate_application_secret`, `grant_admin`,
`revoke_admin`, `admin_grants`, with a credential whose lifetime is a policy
field (`application_credential_seconds`, a week by default).

§9b's rows had been **uncovered since increment 2 and named as uncovered the
whole time** rather than quietly assumed: an application that can reach the
socket is not thereby an authority. The *trust* tier now holds all of it — an
administrative verb refused with no credential, with a wrong one, with an
expired one (refused **by name**, saying when it expired and to rotate it), and
with a right one but no grant; allowed once granted; refused again once
revoked.

**Its control is that ordinary work needs none of this.** Signing in,
validating a session and asking for capabilities must work with no application
credential at all — a gate that made everything administrative would pass every
row above and break every application that uses the authority. That is the
check that makes the other six mean something.

Two things the implementation got wrong first, both found by building it:

- **`register_application` required the realm to exist**, which made the first
  application impossible to enroll: there is no realm yet when an authority is
  new. An application is the *authority's*, not a realm's, so it is registered
  against the authority's own empty realm.
- **The first application must be enrolled embedded**, by whoever owns the
  store. Over the socket it would need a credential that does not exist yet.
  The suite does it that way rather than granting a bootstrap exception,
  because an exception in the credential check is the thing the check is for.

Administrative verbs are gated **once, at the top of `_dispatch`**, against a
single `administrative()` list, rather than at each verb. A per-verb check is a
list that a new verb silently stays off — the same argument the gate's own lane
markers make — and here staying off the list means being administrative without
being administered.

## 24. Increment 5: the single-site consumer proof, built 2026-12-30

§13.2, **run in both embedded and local-service mode**, which also answers the
last question §14 left open: whether the socket is the deployment default from
the start or embedded is and local-service exists to prove the boundary. It
ships as both, with embedded the default, and increment 5 is the evidence that
the choice changes nothing an application does.

One person with a local account *and* an external identity; the account page
lists both; sign-out per device and realm-wide; closure. Thirty checks, twice.

**The local credential is in the list of linked identities**, which is not a
presentation detail. A person who can sign in two ways has two ways in, and an
account page that showed only the external one would invite them to remove the
wrong thing.

Three refusals carry the section:

- **Linking an identity that is already another principal's** is refused. §5's
  uniqueness is what stops one external account from being two principals, and
  re-pointing it quietly is precisely the takeover that uniqueness exists to
  prevent.
- **The last way in cannot be removed.** Removing it would close the account by
  accident, which `close_account` does on purpose; the refusal says so and
  names the other verb.
- **Closure's claim is not its counts.** A test that counted deleted rows would
  pass against an implementation that deleted rows and left the credential
  working. What is asserted is that **the password no longer signs anybody
  in** afterwards.

`link_identity` also had a real defect, found here: it looked the claim up by
the raw external reference, where the store keys claims by
`oidc.reference_hash`. It found nothing and reported the identity as unknown —
a refusal for the wrong reason, which reads exactly like the right one.

Single site, no broker. Nothing in this increment consults a second authority,
because Draft 0.2 §13.2's claim is about one site serving its own people, and a
broker would have answered a different question.

---
