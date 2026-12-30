' Recovery codes: ten of them, hashed, shown once, spent once
' (docs/identity_1_1_design.md §12 increment 3 step 3, Matthew 2026-12-29).
'
' WHAT A RECOVERY CODE IS FOR decides most of what is checked here. It is the
' way back for somebody who has lost their second factor -- and it is the way IN
' for somebody who has taken it, which is why using one revokes every other
' session and records a notice, and why generating a new set needs proof of the
' factor the set would bypass.
'
' THE CODES ARE NEVER IN THE DATABASE. What is stored is ten verifiers, each
' hashed as a password is, so the fixture reads the rows through the driver and
' asserts the code cannot be found in them.
load identity as id
load identity_store_gsql as store
load identity_keys_local as kp
load accounts
load otp

program main( args )
    G = { passed: 0, failed: 0 }
    auth = id.authority({ transport: "embedded",
                          store: store.open(args[0], { create: true }),
                          keys: keys_at(args[0]),
                          accounts: { minimum_length: 8, attempt_ceiling: 1000,
                                      recovery_ceiling: 20, factor_ceiling: 20,
                                      ' A short period needs a wide skew; see
                                      ' tests/identity/keys_test.bas for why.
                                      totp_step: 2, totp_window: 5 } })
    ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })
    one = sign_up(auth, "person@example.com")
    two = sign_up(auth, "second@example.com")
    db = store.open(args[0], { create: false })

    print "-- TEN CODES, SHOWN ONCE --"
    ' EVEN THE FIRST SET takes the password, presented here: gating only a
    ' replacement would leave the first one ungated, and this check passed while
    ' the password was being ignored until that was closed.
    G = refused(G, "a first set is refused without the account's password", auth,
                { session: one.session }, "OPTIONS", "generate")
    made = id.generate_recovery_codes(auth, { session: one.session,
                                              secret: "a good long password" })
    G = same(G, "it answers ok", made.ok, true)
    G = same(G, "  with ten codes, which is the default Matthew set", made.count, 10)
    G = same(G, "  and ten of them really arrived", len(made.codes), 10)
    G = same(G, "  every one distinct, since a set from one seed is one secret",
             len(unique(made.codes)), 10)
    ' 128 BITS, counted as digits rather than trusted: this check was written
    ' because `mid` is 0-based here and the first grouping walk lost a code's
    ' first hex digit, leaving 31 where there must be 32.
    G = same(G, "  each 32 hex digits -- 128 bits, as asked",
             len(accounts.normalize_code(made.codes[0])), 32)
    G = same(G, "  grouped for a person to copy down", contains(made.codes[0], "-"), true)
    G = same(G, "  and nothing was replaced, this being the first set", made.replaced, 0)

    held = store.unspent_recovery_codes(db.handle, "site", one.principal)
    G = same(G, "ten rows are held", len(held), 10)
    G = same(G, "  each one HASHED, not stored",
             starts_with(held[0].verifier, "$"), true)
    G = same(G, "  and no row holds any code's own text", code_in_rows(held, made.codes), false)

    print ""
    print "-- SPENDING ONE --"
    ' A SECOND SESSION FOR THE SAME PERSON, so "every other session is revoked"
    ' is measured against a session that was really there.
    other = sign_up_existing(auth, "person@example.com")
    G = same(G, "a second session of theirs validates first",
             is_nothing(id.validate(auth, other)), false)
    used = id.present_factor(auth, { session: one.session, method: "recovery",
                                     code: made.codes[0] })
    G = same(G, "the code is accepted", used.ok, true)
    G = same(G, "  at strength `recovery`, which is not `totp`", used.strength, "recovery")
    G = same(G, "  with nine left", used.remaining, 9)
    G = differs(G, "  a NEW session identifier (§10's privilege change)",
                used.session, one.session)
    G = same(G, "  which validates", is_nothing(id.validate(auth, used.session)), false)
    ' NOTIFY AND REVOKE, both of them, because recovery is the path an attacker
    ' takes when they have taken the factor: the owner hears, and the attacker's
    ' other sessions do not survive it.
    G = same(G, "AND EVERY OTHER SESSION OF THEIRS IS REVOKED",
             is_nothing(id.validate(auth, other)), true)
    G = same(G, "  the count of them reported", used.sessions_revoked >= 2, true)
    G = same(G, "  and a notice handed back for the application to deliver",
             used.notify.kind, "recovery_code_used")
    print ""
    print "-- AND IT IS RESTRICTED TO FINISHING RECOVERY (Matthew, 2026-12-29) --"
    ' A recovery code is a BYPASS of the second factor, so accepting one cannot
    ' be the same thing as having passed it.
    live = id.validate(auth, used.session)
    G = same(G, "the session says so", live.restricted, true)
    G = same(G, "  and the one it replaced did not", is_nothing(id.validate(auth, used.session)), false)
    decided = id.authorize(auth, { session: used.session, organization: "acme",
                                   operation: "report.read" })
    G = same(G, "AUTHORIZE DENIES IT", decided.allowed, false)
    ' Denied for the RESTRICTION and not for the missing decision policy, which
    ' is what the order of the two checks is for: a deployment's own policy must
    ' not be in a position to allow it.
    G = same(G, "  naming the restriction and not the absent policy",
             contains(decided.reason, "recovery"), true)
    G = same(G, "  while still deriving who it is, so a recovery page can greet them",
             decided.principal, one.principal)
    ' AND THE PATTERN AN APPLICATION COPIES, measured here rather than only
    ' written in §10. gBASIC has no closures and no library-level state, so an
    ' authority cannot be captured inside a `check(req)` function and there is no
    ' middleware object to ship -- what can be held to account is the PREDICATE,
    ' which is "validate, then refuse a restricted session before answering a
    ' principal". §10 carries the same body.
    G = same(G, "the documented web check answers a principal for an ordinary session",
             web_check(auth, two.session), two.principal)
    G = same(G, "  AND NOTHING FOR A RESTRICTED ONE, which is a 401 at the seam",
             is_nothing(web_check(auth, used.session)), true)
    told = id.notices(auth, { realm: "site", principal: one.principal })
    G = same(G, "  which is ALSO recorded, so it survives a caller that drops it",
             len(told), 1)
    G = same(G, "    naming what happened", told[0].kind, "recovery_code_used")

    print ""
    print "-- AND ONCE IS ONCE --"
    ' A SPENT CODE ANSWERS AS A WRONG ONE, deliberately: it is no longer among
    ' the unspent rows, so it is indistinguishable from a code that was never
    ' issued -- which is an answer that costs nothing to keep and tells an
    ' attacker nothing. The REPLAYED refusal is for the case a sequence cannot
    ' reach: two processes presenting one code at once, where the row count
    ' decides between them. That is the suite's `replay` tier.
    twice = id.present_factor(auth, { session: used.session, method: "recovery",
                                      code: made.codes[0] })
    G = same(G, "THE SAME CODE AGAIN IS NOT ACCEPTED", twice.ok, false)
    G = same(G, "  and the row count fell by exactly one, not two",
             len(store.unspent_recovery_codes(db.handle, "site", one.principal)), 9)
    wrong = id.present_factor(auth, { session: used.session, method: "recovery",
                                      code: "0000ffff-0000ffff-0000ffff-0000ffff" })
    G = same(G, "a code that was never issued is an ANSWER, not a refusal", wrong.ok, false)
    G = same(G, "  naming no session", is_nothing(wrong.session), true)

    print ""
    print "-- REGENERATION INVALIDATES THE PREVIOUS SET --"
    ' NOT FROM THE SESSION THAT RECOVERED (Matthew, 2026-12-30): a restricted
    ' session is ineligible whether or not a factor exists, so minting a set
    ' takes a fresh sign-in -- and, there being no factor on this account, the
    ' account's own password presented HERE rather than a session that happens
    ' to be young.
    G = refused(G, "the session that recovered may NOT mint a set, factor or no factor", auth,
                { session: used.session, secret: "a good long password" },
                "NEEDS_FACTOR_PROOF", "generate")
    back_in = sign_up_existing(auth, "person@example.com")
    G = refused(G, "  and a fresh login alone is not enough either, with no factor to prove", auth,
                { session: back_in }, "OPTIONS", "generate")
    G = refused(G, "  nor is the wrong password", auth,
                { session: back_in, secret: "not the password" }, "REAUTH", "generate")
    again = id.generate_recovery_codes(auth, { session: back_in,
                                               secret: "a good long password" })
    G = same(G, "WITH THE PASSWORD PRESENTED NOW, a second set is generated", again.ok, true)
    ' TEN, not nine: the spent row goes with the set it belonged to. What was
    ' done with it is recorded in the audit and the notice, which is where that
    ' question is answered from; a retired verifier is not a record of anything.
    G = same(G, "  and the whole previous set was cleared, spent row included",
             again.replaced, 10)
    G = same(G, "  ten rows again", len(store.unspent_recovery_codes(db.handle, "site", one.principal)), 10)
    stale = id.present_factor(auth, { session: back_in, method: "recovery",
                                      code: made.codes[1] })
    G = same(G, "AN UNSPENT CODE FROM THE OLD SET NO LONGER WORKS", stale.ok, false)
    fresh_used = id.present_factor(auth, { session: back_in, method: "recovery",
                                          code: again.codes[0] })
    G = same(G, "  while the new set does", fresh_used.ok, true)

    print ""
    print "-- WHO MAY GENERATE A SET (§12) --"
    plain = sign_up_existing(auth, "second@example.com")
    first = id.generate_recovery_codes(auth, { session: plain,
                                               secret: "a good long password" })
    G = same(G, "a first set takes the account's own password, presented now",
             first.ok, true)
    G = refused(G, "  and is refused with the wrong one", auth,
                { session: plain, secret: "not the password" }, "REAUTH", "generate")
    plain2 = sign_up_existing(auth, "second@example.com")
    nothing_yet = id.generate_recovery_codes(auth, { session: plain2,
                                                     secret: "a good long password" })
    G = same(G, "  and so does replacing one while no factor exists to bypass",
             nothing_yet.ok, true)
    ' AND A PRINCIPAL WITH NO LOCAL PASSWORD AT ALL -- an external-only sign-in
    ' -- is REFUSED rather than waved through on the session's age (approved
    ' 2026-12-30). The state is made through the DRIVER, because an application
    ' cannot reach the store (§7) and this is a principal the core has no verb
    ' to create: a session taken first, then its credential removed.
    outsider = sign_up(auth, "outside@example.com")
    gone = store.delete_credential(db.handle, outsider.principal, "password")
    G = same(G, "a principal's local credential can be taken away", gone, 1)
    G = refused(G, "  and then it has NOTHING to re-authenticate against", auth,
                { session: outsider.session, secret: "a good long password" },
                "NO_PRIMARY_CREDENTIAL", "generate")

    print ""
    print "-- ONCE A FACTOR EXISTS, THE SET IS THE FACTOR'S BUSINESS --"
    e = id.enroll_factor(auth, { session: plain2, method: "totp" })
    done = id.confirm_factor(auth, { session: plain2, method: "totp",
                                     code: code_at(e, 0) })
    G = same(G, "the second account enrolls a factor", done.ok, true)
    G = same(G, "  the factor is live", done.enrolled, true)
    G = same(G, "  and confirming answers the session to use next", done.session, plain2)
    locked = sign_up_existing(auth, "second@example.com")
    G = refused(G, "NOW a fresh password login cannot replace the set", auth,
                { session: locked }, "NEEDS_FACTOR_PROOF", "generate")
    G = same(G, "  and the set it refused to replace is untouched",
             len(store.unspent_recovery_codes(db.handle, "site", two.principal)), 10)
    G = refused(G, "  nor replace the factor", auth,
                { session: locked, method: "totp" }, "NEEDS_FACTOR_PROOF", "enroll")

    print ""
    print "-- RECOVERY IS A WAY TO REPLACE THE FACTOR (§12's second arm) --"
    recovered = id.present_factor(auth, { session: locked, method: "recovery",
                                          code: nothing_yet.codes[0] })
    G = same(G, "a recovery code is accepted instead", recovered.ok, true)
    e2 = id.enroll_factor(auth, { session: recovered.session, method: "totp" })
    G = same(G, "  AND THEN THE FACTOR CAN BE REPLACED", e2.pending, true)
    ' BUT NOT THE WHOLE RECOVERY SET (Matthew, 2026-12-29): minting ten fresh
    ' bypasses out of the one just spent is not recovering. One stolen code must
    ' not become ten.
    G = refused(G, "  WHILE THE RECOVERY SET STILL MAY NOT BE REPLACED, one code not being ten", auth,
                { session: recovered.session }, "NEEDS_FACTOR_PROOF", "generate")
    swapped = id.confirm_factor(auth, { session: recovered.session, method: "totp",
                                        code: code_at(e2, 0) })
    G = same(G, "    the new factor is confirmed", swapped.ok, true)
    G = same(G, "      and live", swapped.enrolled, true)
    G = differs(G, "    under a different secret", e2.secret, e.secret)
    ' AND CONFIRMING LIFTS THE RESTRICTION, because confirming is what
    ' completing recovery means -- the code just checked is a presentation of
    ' the new factor. §10 rotates the identifier on the privilege change.
    G = differs(G, "    AND THE RESTRICTION IS LIFTED, with a new identifier (§10)",
                swapped.session, recovered.session)
    G = same(G, "      the old identifier gone", is_nothing(id.validate(auth, recovered.session)), true)
    now_live = id.validate(auth, swapped.session)
    G = same(G, "      the new one unrestricted", now_live.restricted, false)
    G = same(G, "      at strength `totp`", now_live.strength, "totp")
    G = same(G, "      AND NOW the whole set may be replaced",
             id.generate_recovery_codes(auth, { session: swapped.session }).ok, true)

    print ""
    print "-- THE LOCKOUT (a recovery code is a password that skips a factor) --"
    limited = id.authority({ transport: "embedded",
                             store: store.open(args[0], { create: false }),
                             keys: keys_at(args[0]),
                             accounts: { minimum_length: 8, recovery_ceiling: 3 } })
    three = sign_up(limited, "third@example.com")
    mine = id.generate_recovery_codes(limited, { session: three.session,
                                                 secret: "a good long password" })
    misses = 0
    for i = 1 to 3
        m = id.present_factor(limited, { session: three.session, method: "recovery",
                                         code: "0000ffff-0000ffff-0000ffff-0000ffff" })
        if m.ok = false and not has(m, "retry_after") then
            misses = misses + 1
        end if
    next
    G = same(G, "three wrong codes are three answers", misses, 3)
    stopped = id.present_factor(limited, { session: three.session, method: "recovery",
                                           code: mine.codes[0] })
    G = same(G, "the fourth is THROTTLED", has(stopped, "retry_after"), true)
    G = same(G, "  AND A REAL CODE IS REFUSED TOO, the limit being read before the code",
             stopped.ok, false)
    G = same(G, "  so it was not spent",
             len(store.unspent_recovery_codes(db.handle, "site", three.principal)), 10)
    ignored = store.close(db.handle)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' §10's own `signed_in`, which is the code an application copies into the web
' layer's `check` seam. The authority is passed in because gBASIC has no
' closures: how it reaches the function is the application's arrangement, and
' the part that must be right either way is these three lines.
function web_check( auth, session )
    s = id.validate(auth, session)
    if is_nothing(s) then
        return nothing
    end if
    ' A RESTRICTED SESSION IS NOT SIGNED IN: it may finish recovering and
    ' nothing else, so the middleware must not hand it to a handler.
    if s.restricted then
        return nothing
    end if
    return s.principal
end function

function keys_at( db )
    return kp.open(db + "-keys", { create: true })
end function

function code_at( e, shift )
    o = { digits: e.digits, period: e.period, algorithm: e.algorithm }
    return otp.totp(e.secret, to_epoch(now()) + (shift * e.period), o)
end function

' Is any issued code readable in any stored row? The question the hashing is
' there to answer no to, asked of the bytes rather than of the intention.
function code_in_rows( rows, codes )
    for each row in rows
        for each c in codes
            if contains(row.verifier, accounts.normalize_code(c)) then
                return true
            end if
            if contains(row.verifier, c) then
                return true
            end if
        next
    next
    return false
end function

function sign_up( auth, account )
    r = id.register_account(auth, { realm: "site", account: account,
                                    secret: "a good long password" })
    a = id.authenticate(auth, { realm: "site", method: "password",
                                account: account, secret: "a good long password" })
    return { principal: r.principal, session: a.session }
end function

function sign_up_existing( auth, account )
    a = id.authenticate(auth, { realm: "site", method: "password",
                                account: account, secret: "a good long password" })
    return a.session
end function

' ---- the helpers --------------------------------------------------------
' A REFUSAL IS READ IN A FRAME OF ITS OWN: `on error goto next` is frame-scoped,
' so a refusal raised while it is armed in this same frame is recorded and
' stepped over rather than raised.
function refusal( auth, q, which )
    on error goto next
    if which = "generate" then
        r = id.generate_recovery_codes(auth, q)
    end if
    if which = "enroll" then
        r = id.enroll_factor(auth, q)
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

function refused( G, what, auth, q, failure, which = "present" )
    g = G
    wanted = failure
    got = refusal(auth, q, which)
    if not got.refused then
        print "  FAIL " + what + ": ANSWERED, and must refuse"
        g.failed = g.failed + 1
        return g
    end if
    if got.failure != wanted then
        print "  FAIL " + what + ": refused [" + got.failure + "], wanted [" + wanted + "]: " + got.message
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
