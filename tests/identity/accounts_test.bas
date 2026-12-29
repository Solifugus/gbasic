' Local credentials: registration, password sign-in, the uniform answer, and
' §15's automatic rehash (docs/identity_1_1_design.md §12 increment 3).
'
' THE UNIFORM ANSWER IS COMPARED AS BYTES. §11 asks that an unknown account and
' a wrong password be indistinguishable, and a check that reads one field of
' each would pass while a second field differed. `serialize` is what the local
' transport sends, so comparing those bytes compares what a caller can actually
' see -- and it is the same comparison the `surface` tier makes for a different
' reason, which is why both answers come from `accounts.denied()` and not from
' two branches that each build one.
load identity as id
load identity_store_gsql as store
load accounts

program main( args )
    G = { passed: 0, failed: 0 }
    auth = id.authority({ transport: "embedded",
                          store: store.open(args[0], { create: true }),
                          accounts: { minimum_length: 8, attempt_ceiling: 1000 } })

    print "-- WHAT THE AUTHORITY SAYS IT CAN DO --"
    c = id.capabilities(auth)
    G = same(G, "it names `password` among its strengths", contains(c.strengths, "password"), true)
    G = same(G, "and `external` is still there", contains(c.strengths, "external"), true)

    ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })
    ignored = id.register_realm(auth, { id: "external-only", kind: "consumer",
                                        methods: ["external"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })

    print ""
    print "-- REGISTRATION --"
    r = id.register_account(auth, { realm: "site", account: "  Person@Example.COM ",
                                    secret: "a good long password" })
    G = same(G, "it answers ok", r.ok, true)
    G = same(G, "  with a principal", len(r.principal) > 0, true)
    G = same(G, "  and the account NORMALIZED, so one address is one account",
             r.account, "person@example.com")

    ' Each refusal beside the registration it differs from by one field.
    G = reg_refused(G, "a password below the realm's minimum is refused", auth,
                    { realm: "site", account: "short@example.com", secret: "tiny" },
                    "PASSWORD")
    G = reg_refused(G, "a password holding a zero byte is refused", auth,
                    { realm: "site", account: "nul@example.com",
                      secret: "a good long" + chr(0) + "password" }, "PASSWORD")
    G = reg_refused(G, "a realm that allows only `external` refuses a local account", auth,
                    { realm: "external-only", account: "nope@example.com",
                      secret: "a good long password" }, "METHOD")
    G = reg_refused(G, "a realm that does not exist is refused", auth,
                    { realm: "nowhere", account: "nope@example.com",
                      secret: "a good long password" }, "NO_REALM")
    G = reg_refused(G, "registration with no secret is refused as a programming error", auth,
                    { realm: "site", account: "nope@example.com" }, "OPTIONS")

    ' A TAKEN ACCOUNT IS REFUSED WITHOUT SAYING IT IS TAKEN. The refusal must
    ' not be an existence oracle for anyone who can call registration, so the
    ' words are checked here rather than only the code.
    taken = reg_refusal(auth, { realm: "site", account: "PERSON@example.com",
                                secret: "another good password" })
    G = same(G, "the same account in another case is refused, so case is not a second account",
             taken.failure, "ACCOUNT_TAKEN")
    G = same(G, "  and the refusal does not say the account exists",
             contains(taken.message, "exists") or contains(taken.message, "already"), false)

    print ""
    print "-- SIGNING IN --"
    good = id.authenticate(auth, { realm: "site", method: "password",
                                   account: "person@example.com",
                                   secret: "a good long password" })
    G = same(G, "the password is accepted", good.ok, true)
    G = same(G, "  at strength `password`", good.strength, "password")
    G = same(G, "  with the principal registration gave", good.principal, r.principal)
    s = id.validate(auth, good.session)
    G = same(G, "  and the session it answers validates", is_nothing(s), false)
    G = same(G, "    for that principal", s.principal, r.principal)
    G = same(G, "    at that strength", s.strength, "password")
    mixed = id.authenticate(auth, { realm: "site", method: "password",
                                    account: "  PERSON@EXAMPLE.com  ",
                                    secret: "a good long password" })
    G = same(G, "the account is normalized on the way in too", mixed.ok, true)

    print ""
    print "-- THE UNIFORM ANSWER (§11) --"
    wrong = id.authenticate(auth, { realm: "site", method: "password",
                                    account: "person@example.com", secret: "not it" })
    absent = id.authenticate(auth, { realm: "site", method: "password",
                                     account: "nobody@example.com", secret: "not it" })
    G = same(G, "a wrong password is denied, not refused", wrong.ok, false)
    G = same(G, "an unknown account is denied, not refused", absent.ok, false)
    G = same(G, "AND THE TWO ANSWERS ARE THE SAME BYTES",
             serialize(wrong) = serialize(absent), true)
    G = same(G, "  naming no principal", is_nothing(wrong.principal), true)
    G = same(G, "  and no session", is_nothing(wrong.session), true)
    G = same(G, "  and no strength", is_nothing(wrong.strength), true)
    ' A wrong password must not be a way to find out which realms exist either.
    G = auth_refused(G, "but a realm that does not exist is still refused", auth,
                     { realm: "nowhere", method: "password",
                       account: "person@example.com", secret: "not it" }, "NO_REALM")
    G = auth_refused(G, "and a missing field is a programming error", auth,
                     { realm: "site", method: "password",
                       account: "person@example.com" }, "OPTIONS")

    print ""
    print "-- §15's AUTOMATIC REHASH --"
    ' Written through the driver on purpose: an application cannot reach the
    ' store (§7), and what is being set up here is a credential made by an
    ' OLDER build, which is the only state the rehash exists for.
    db = store.open(args[0], { create: false })
    before = store.read_credential(db.handle, r.principal, "password")
    stale = store.rehash_credential(db.handle,
        { principal: r.principal, kind: "password", verifier: before.verifier,
          version: 1, cost: "$y$OLD$", last_used: now() })
    G = same(G, "a credential can be left recording older parameters", stale, 1)
    aged = store.read_credential(db.handle, r.principal, "password")
    G = same(G, "  and it reads back as such", aged.cost, "$y$OLD$")
    G = same(G, "  with its verifier unchanged", aged.verifier, before.verifier)

    up = id.authenticate(auth, { realm: "site", method: "password",
                                 account: "person@example.com",
                                 secret: "a good long password" })
    G = same(G, "it still verifies, which is what backward compatibility means", up.ok, true)
    after = store.read_credential(db.handle, r.principal, "password")
    G = same(G, "  and the credential was REHASHED to this build's parameters",
             after.cost, accounts.cost_of(after.verifier))
    G = differs(G, "  so the stored verifier is a new one", after.verifier, before.verifier)
    G = same(G, "  the password still verifies against it",
             password_verify("a good long password", after.verifier), true)
    G = same(G, "  and the replay state was NOT reset by a password rehash",
             after.last_counter, aged.last_counter)

    ' THE CONTROL FOR THAT: a credential already at this build's parameters is
    ' not rewritten, or "rehash" would mean "rehash every time" and every
    ' sign-in would pay for a write it does not need.
    ' WHAT WITNESSES THE SIGN-IN is the attempt log and not `last_used`: this
    ' runtime's clock stops at seconds by design, so two sign-ins a
    ' millisecond apart record the same instant and a `last_used` comparison
    ' would be asserting the resolution of the clock rather than the write.
    spent = len(store.attempts_by_account(db.handle, "site", "person@example.com",
                                          "password", from_epoch(to_epoch(now()) - 900)))
    again = id.authenticate(auth, { realm: "site", method: "password",
                                    account: "person@example.com",
                                    secret: "a good long password" })
    settled = store.read_credential(db.handle, r.principal, "password")
    G = same(G, "a credential at this build's cost is NOT rewritten",
             settled.verifier, after.verifier)
    G = same(G, "  though the sign-in itself happened, as the attempt log shows",
             len(store.attempts_by_account(db.handle, "site", "person@example.com",
                                           "password", from_epoch(to_epoch(now()) - 900))), spent + 1)
    G = same(G, "  and a successful verification records last_used",
             is_unknown(settled.last_used), false)
    ignored = store.close(db.handle)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' ---- the helpers, each raising nothing of its own ------------------------
' A refusal is read in a FRAME OF ITS OWN: `on error goto next` is frame-scoped,
' so a refusal raised while it is armed in the same frame is recorded and
' stepped over rather than raised, and a check written in that frame would be
' skipped silently.
function reg_refusal( auth, q )
    on error goto next
    r = id.register_account(auth, q)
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

function reg_refused( G, what, auth, q, failure )
    g = G
    got = reg_refusal(auth, q)
    if not got.refused then
        print "  FAIL " + what + ": ACCEPTED, and must not be"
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

function auth_refusal( auth, q )
    on error goto next
    r = id.authenticate(auth, q)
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

function auth_refused( G, what, auth, q, failure )
    g = G
    got = auth_refusal(auth, q)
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
    print "  ok   " + what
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
