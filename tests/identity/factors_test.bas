' The second factor: TOTP enrollment, presentation, and the replay state
' (docs/identity_1_1_design.md §12 increment 3 step 2).
'
' WHAT A SINGLE PROCESS CAN MEASURE IS HERE; what it cannot is the suite's
' `replay` tier, which runs two processes at one code. The atomic write is the
' same write either way, so this fixture asserts the REFUSAL a spent code earns
' and the tier asserts that of two at once exactly one wins.
'
' THE STEP IS TWO SECONDS, not thirty. A fixture cannot wait out a real period
' to reach the next counter, and the period is policy rather than arithmetic --
' `otp` is held to RFC 6238's own vectors in tests/run_otp.sh, where the period
' is the RFC's.
load identity as id
load identity_store_gsql as store
load accounts
load otp
load identity_keys_local as kp

program main( args )
    G = { passed: 0, failed: 0 }
    auth = id.authority({ transport: "embedded",
                          store: store.open(args[0], { create: true }),
                          keys: keys_at(args[0]),
                          accounts: { minimum_length: 8, attempt_ceiling: 1000,
                                      factor_ceiling: 20,
                                      ' A short period needs a wide skew; see
                                      ' tests/identity/keys_test.bas for why.
                                      totp_step: 2, totp_window: 5 } })
    ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })

    print "-- WHAT THIS AUTHORITY SAYS ABOUT FACTORS --"
    c = id.capabilities(auth)
    G = same(G, "it names `totp` among its factors", contains(c.factors, "totp"), true)
    G = same(G, "  and not webauthn, which §13 defers", contains(c.factors, "webauthn"), false)
    G = same(G, "`totp` is a strength a session can carry", contains(c.strengths, "totp"), true)
    G = same(G, "recovery is a factor too, as §12 asks", contains(c.factors, "recovery"), true)
    G = same(G, "IT SAYS ITS SECRETS ARE ENCRYPTED AT REST (§5)", c.secrets_encrypted, true)
    G = same(G, "  naming the provider, so a deployment can check rather than trust",
             c.key_provider, "local")

    one = sign_up(auth, "person@example.com")
    two = sign_up(auth, "second@example.com")
    three = sign_up(auth, "third@example.com")

    print ""
    print "-- ENROLLMENT IS TWO CALLS --"
    e = id.enroll_factor(auth, { session: one.session, method: "totp" })
    G = same(G, "enrollment answers ok", e.ok, true)
    G = same(G, "  and says it is PENDING", e.pending, true)
    G = same(G, "  with a secret the app can hold", len(e.secret) >= 32, true)
    G = same(G, "  and a URI an app can scan", starts_with(e.uri, "otpauth://totp/"), true)
    G = same(G, "    naming the realm, which is what a person reads in the app",
             contains(e.uri, "issuer=site"), true)
    G = same(G, "    and the account", contains(e.uri, "person%40example.com"), true)
    G = same(G, "  at the policy's period and not otp's default", e.period, 2)
    G = same(G, "  and the policy's digits", e.digits, 6)
    ' SEALED BEFORE IT REACHED STORAGE -- pending as well as live, since a
    ' secret somebody abandoned half way through is as much a secret as one they
    ' finished with, and a database backup carries both.
    peek = store.open(args[0], { create: false })
    waiting = store.read_credential(peek.handle, one.principal, "totp_pending")
    G = same(G, "the PENDING secret is stored sealed", accounts.is_sealed(waiting.verifier), true)
    G = same(G, "  naming the key version it needs", waiting.key_version > 0, true)
    G = same(G, "  and the secret itself is NOT in the row",
             contains(waiting.verifier, e.secret), false)

    G = refused(G, "a factor this authority does not have is refused by name", auth,
                "enroll", { session: one.session, method: "webauthn" }, "METHOD")
    G = refused(G, "an unknown session is refused, not denied", auth,
                "enroll", { session: "nosuchsession", method: "totp" }, "NO_SESSION")
    G = refused(G, "and a missing field is a programming error", auth,
                "enroll", { session: one.session }, "OPTIONS")

    ' THE POINT OF TWO CALLS. Until a code is presented the factor is not live,
    ' so a person who closed the tab still has their account -- and somebody
    ' holding a stolen session cannot take a live factor away by starting an
    ' enrollment, which is checked further down.
    G = refused(G, "A PENDING ENROLLMENT IS NOT A FACTOR: presenting one is refused", auth,
                "present", { session: one.session, method: "totp", code: code_of(e, 0) },
                "NO_FACTOR")
    G = refused(G, "confirming with nothing in flight is refused by name", auth,
                "confirm", { session: two.session, method: "totp", code: "000000" },
                "NO_ENROLLMENT")

    bad = id.confirm_factor(auth, { session: one.session, method: "totp", code: "000000" })
    G = same(G, "a wrong code at confirmation is an ANSWER, not a refusal", bad.ok, false)
    G = same(G, "  with a reason a person can read", len(bad.reason) > 0, true)
    G = refused(G, "  and the factor is STILL not live", auth,
                "present", { session: one.session, method: "totp", code: code_of(e, 0) },
                "NO_FACTOR")

    done = id.confirm_factor(auth, { session: one.session, method: "totp",
                                     code: code_of(e, 0) })
    G = same(G, "the right code confirms the enrollment", done.ok, true)
    G = same(G, "  and the session to use next comes back with it", done.session, one.session)
    G = same(G, "  and the factor is enrolled", done.enrolled, true)
    G = same(G, "  with nothing left pending", done.pending, false)

    ' THE REPLAY STATE WAS WRITTEN WITH THE FACTOR. Were it not, the first
    ' presentation after an enrollment could be the code that made it -- a code
    ' already seen by whatever watched the person set the factor up.
    G = refused(G, "AND THE CODE THAT CONFIRMED IT CANNOT THEN BE PRESENTED", auth,
                "present", { session: one.session, method: "totp", code: code_of(e, 0) },
                "REPLAYED")

    print ""
    print "-- PRESENTING THE FACTOR --"
    db = store.open(args[0], { create: false })
    before = store.read_credential(db.handle, one.principal, "totp")
    G = same(G, "the LIVE secret is stored sealed too", accounts.is_sealed(before.verifier), true)
    G = same(G, "  and not as the pending row's bytes, since the seal binds the row it is in",
             before.verifier = waiting.verifier, false)
    G = same(G, "  with the secret itself nowhere in it",
             contains(before.verifier, e.secret), false)
    G = same(G, "the stored counter is the one that confirmed it",
             before.last_counter > 0, true)

    sleep(3)
    p = id.present_factor(auth, { session: one.session, method: "totp",
                                  code: code_of(e, 0) })
    G = same(G, "the next step's code is accepted", p.ok, true)
    G = same(G, "  at strength `totp`", p.strength, "totp")
    G = same(G, "  for the same principal", p.principal, one.principal)
    G = differs(G, "AND THE SESSION IDENTIFIER CHANGED (§10's privilege change)",
                p.session, one.session)
    G = same(G, "  the old identifier no longer validates",
             is_nothing(id.validate(auth, one.session)), true)
    s = id.validate(auth, p.session)
    G = same(G, "  the new one does", is_nothing(s), false)
    G = same(G, "    at strength `totp`", s.strength, "totp")
    G = same(G, "    carrying the ORIGINAL login's instant, since recent authentication is the login's age",
             to_epoch(s.created), to_epoch(one.created))
    G = same(G, "    and the original absolute deadline, so a factor cannot extend a login",
             to_epoch(s.absolute_deadline), to_epoch(one.absolute_deadline))

    spent = store.read_credential(db.handle, one.principal, "totp")
    G = same(G, "  and the counter moved", spent.last_counter > before.last_counter, true)
    G = refused(G, "the same code again is refused as the replay it is", auth,
                "present", { session: p.session, method: "totp", code: code_of(e, 0) },
                "REPLAYED")
    G = same(G, "  and the counter did not move for the refusal",
             store.read_credential(db.handle, one.principal, "totp").last_counter,
             spent.last_counter)

    print ""
    print "-- REPLACING A FACTOR NEEDS PROOF OF THE FACTOR (§12) --"
    ' Matthew's ruling of 2026-12-29, and the reason it is a ruling: a recently
    ' authenticated session is what having the password buys, and a password is
    ' exactly what a second factor exists to be more than. A thief who could
    ' replace the factor with one of their own would have walked around it.
    bare = sign_up_existing(auth, "person@example.com")
    G = same(G, "a fresh password login validates", is_nothing(id.validate(auth, bare)), false)
    G = same(G, "  and carries no factor proof", is_nothing(id.validate(auth, bare).factor_at), true)
    G = refused(G, "SO IT CANNOT ENROLL OVER THE EXISTING FACTOR", auth,
                "enroll", { session: bare, method: "totp" }, "NEEDS_FACTOR_PROOF")
    G = refused(G, "  nor confirm one", auth,
                "confirm", { session: bare, method: "totp", code: "000000" },
                "NEEDS_FACTOR_PROOF")
    G = same(G, "  while the session that PRESENTED the factor carries the proof",
             is_nothing(id.validate(auth, p.session).factor_at), false)

    print ""
    print "-- RE-ENROLLING DOES NOT DISTURB A LIVE FACTOR --"
    again = id.enroll_factor(auth, { session: p.session, method: "totp" })
    G = differs(G, "a second enrollment hands out a different secret", again.secret, e.secret)
    sleep(3)
    still = id.present_factor(auth, { session: p.session, method: "totp",
                                      code: code_of(e, 0) })
    G = same(G, "AND THE OLD FACTOR STILL WORKS while the new one is pending",
             still.ok, true)
    swapped = id.confirm_factor(auth, { session: still.session, method: "totp",
                                        code: code_of(again, 0) })
    G = same(G, "confirming the new secret replaces the old", swapped.ok, true)
    sleep(3)
    stale = id.present_factor(auth, { session: still.session, method: "totp",
                                      code: code_of(e, 0) })
    G = same(G, "  after which the old secret's code is simply wrong", stale.ok, false)

    print ""
    print "-- THE LOCKOUT, WHICH IS WHAT MAKES SIX DIGITS ENOUGH --"
    ' Without it a code is guessable: three candidates out of a million per
    ' attempt is nothing against unlimited attempts. `otp` names a missing
    ' lockout as one of the three defects it exists to prevent; this is it.
    ' A THIRD AUTHORITY OVER THE SAME STORE, differing only in the ceiling.
    ' The one above is deliberately generous because this fixture spends
    ' refusals of its own -- every REPLAYED presentation is a recorded failure,
    ' as it must be -- and a ceiling tight enough to measure would have locked
    ' the account the checks above still need.
    limited = id.authority({ transport: "embedded",
                             store: store.open(args[0], { create: false }),
                             keys: keys_at(args[0]),
                             accounts: { minimum_length: 8, factor_ceiling: 3,
                                         totp_step: 2, totp_window: 5 } })
    ce = id.enroll_factor(limited, { session: three.session, method: "totp" })
    cdone = id.confirm_factor(limited, { session: three.session, method: "totp",
                                         code: code_of(ce, 0) })
    G = same(G, "a third account enrolls a factor of its own", cdone.ok, true)
    misses = 0
    for i = 1 to 3
        m = id.present_factor(limited, { session: three.session, method: "totp",
                                         code: "000000" })
        if m.ok = false and not has(m, "retry_after") then
            misses = misses + 1
        end if
    next
    G = same(G, "three wrong codes are three answers", misses, 3)
    sleep(3)
    stopped = id.present_factor(limited, { session: three.session, method: "totp",
                                           code: code_of(ce, 0) })
    G = same(G, "the fourth presentation is THROTTLED", has(stopped, "retry_after"), true)
    G = same(G, "  and refused", stopped.ok, false)
    G = same(G, "  with a wait that is a real number of seconds",
             stopped.retry_after > 0, true)
    ' The throttle is read BEFORE the code, which is why the line above presents
    ' a code that would otherwise have been accepted. A limit that let the right
    ' code through would stop nobody, the right code being what is being guessed.
    G = same(G, "  THE CORRECT CODE IS REFUSED TOO, since the limit is read before the code",
             is_nothing(stopped.session), true)
    ' And the two ceilings are counted APART: a factor under attack does not
    ' lock a person out of the password that gets them to it.
    pw = id.authenticate(limited, { realm: "site", method: "password",
                                    account: "third@example.com",
                                    secret: "a good long password" })
    G = same(G, "while the password path, counted apart by method, still signs in",
             pw.ok, true)

    print ""
    print "-- RECENT AUTHENTICATION (§3's table) --"
    ' A SECOND AUTHORITY OVER THE SAME STORE, differing only in this policy:
    ' the question is the login's age, and one second is a figure a fixture can
    ' wait out where five minutes is not.
    strict = id.authority({ transport: "embedded",
                            store: store.open(args[0], { create: false }),
                            keys: keys_at(args[0]),
                            accounts: { minimum_length: 8, recent_authentication: 1 } })
    fresh = sign_up_existing(strict, "second@example.com")
    sleep(2)
    G = refused(G, "a login older than the policy cannot present a factor", strict,
                "present", { session: fresh, method: "totp", code: "000000" },
                "NOT_RECENT")
    G = refused(G, "  nor enroll one, which is the same question (§12)", strict,
                "enroll", { session: fresh, method: "totp" }, "NOT_RECENT")
    G = same(G, "  while the same session still VALIDATES, a factor being a stronger ask",
             is_nothing(id.validate(auth, fresh)), false)
    print ""
    print "-- AND AN AUTHORITY WITH NO KEY PROVIDER WILL NOT HOLD A SECRET --"
    ' §5 made encryption at rest a requirement, so "no provider" is a named
    ' refusal and not a quieter path: a secret in the clear is not something
    ' this authority offers, whatever the caller forgot to configure.
    naked = id.authority({ transport: "embedded",
                           store: store.open(args[0], { create: false }),
                           accounts: { minimum_length: 8 } })
    G = same(G, "it says so in its capabilities",
             id.capabilities(naked).secrets_encrypted, false)
    G = refused(G, "  and refuses to enroll a factor at all", naked,
                "enroll", { session: still.session, method: "totp" }, "NO_KEYS")
    ignored = store.close(db.handle)
    ignored = store.close(peek.handle)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' A code from an enrollment's own answer, as an authenticator app makes one:
' from the secret, at this instant, under the parameters the authority stated.
' `shift` moves by whole steps, for a code from another step.
function code_of( e, shift )
    o = { digits: e.digits, period: e.period, algorithm: e.algorithm }
    return otp.totp(e.secret, to_epoch(now()) + (shift * e.period), o)
end function

' The key provider, BESIDE the database and never inside it -- the deployment's
' own default rule, so a fixture reaching it by hand reaches the same place.
function keys_at( db )
    return kp.open(db + "-keys", { create: true })
end function

function sign_up( auth, account )
    r = id.register_account(auth, { realm: "site", account: account,
                                    secret: "a good long password" })
    a = id.authenticate(auth, { realm: "site", method: "password",
                                account: account, secret: "a good long password" })
    ' `created` is read back through `validate` because the sign-in's own
    ' answer carries the deadlines and not the instant the login happened, and
    ' the instant is what the rotation below has to be held to.
    s = id.validate(auth, a.session)
    return { principal: r.principal, session: a.session, created: s.created,
             idle_deadline: s.idle_deadline,
             absolute_deadline: s.absolute_deadline }
end function

function sign_up_existing( auth, account )
    a = id.authenticate(auth, { realm: "site", method: "password",
                                account: account, secret: "a good long password" })
    return a.session
end function

' ---- the helpers --------------------------------------------------------
' A REFUSAL IS READ IN A FRAME OF ITS OWN. `on error goto next` is frame-scoped:
' a refusal raised while it is armed in this same frame is recorded and stepped
' over, so a check written beside the call would be skipped in silence.
function refusal( auth, which, q )
    on error goto next
    if which = "enroll" then
        r = id.enroll_factor(auth, q)
    end if
    if which = "confirm" then
        r = id.confirm_factor(auth, q)
    end if
    if which = "present" then
        r = id.present_factor(auth, q)
    end if
    if error then
        m = error.message
        d = error.details
        error.clear()
        f = ""
        if is_record(d) then
            if has(d, "failure") then
                f = d.failure
            end if
        end if
        return { refused: true, failure: f, message: m }
    end if
    return { refused: false, failure: "", message: "" }
end function

function refused( G, what, auth, which, q, failure )
    g = G
    got = refusal(auth, which, q)
    if not got.refused then
        print "  FAIL " + what + ": ANSWERED, and must refuse"
        g.failed = g.failed + 1
        return g
    end if
    if got.failure != failure then
        print "  FAIL " + what + ": refused [" + got.failure + "], wanted [" + failure + "]: " + got.message
        g.failed = g.failed + 1
        return g
    end if
    print "  ok   " + what + ": " + got.message
    g.passed = g.passed + 1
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

function differs( G, what, got, want )
    g = G
    if got != want then
        print "  ok   " + what
        g.passed = g.passed + 1
    else
        print "  FAIL " + what + ": both are " + string(got)
        g.failed = g.failed + 1
    end if
    return g
end function
