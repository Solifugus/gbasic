' Per-attempt rate limiting (docs/identity_1_1_design.md §12 increment 3, §9b's
' "rate limit exceeded").
'
' THE WINDOW IS TWO SECONDS HERE, not fifteen minutes, because the recovery has
' to be waited out inside a test. Everything else is the shipped policy: the
' arithmetic is `accounts.rate_verdict`'s, the rows are the store's, and the
' only thing this fixture chooses is how long the window is.
'
' WHAT MUST NOT HAPPEN, and what the whole tier is for: a throttled attempt
' must NOT be recorded. If it were, every refusal would extend the window that
' caused it and an account, once locked, would stay locked for as long as
' anybody kept knocking -- a denial of service anyone could mount against any
' address they knew. The recovery below is what proves it does not.
load identity as id
load identity_store_gsql as store

program main( args )
    G = { passed: 0, failed: 0 }
    auth = id.authority({ transport: "embedded",
                          store: store.open(args[0], { create: true }),
                          accounts: { minimum_length: 8, attempt_ceiling: 3,
                                      source_ceiling: 5, attempt_window: 2 } })
    ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })
    ignored = id.register_account(auth, { realm: "site", account: "one@example.com",
                                          secret: "a good long password" })
    ignored = id.register_account(auth, { realm: "site", account: "two@example.com",
                                          secret: "another good password" })

    print "-- THE CEILING --"
    for i = 1 to 3
        ignored = wrong(auth, "one@example.com", "10.0.0.1")
    next
    fourth = wrong(auth, "one@example.com", "10.0.0.1")
    G = same(G, "the fourth attempt past a ceiling of 3 is throttled",
             has(fourth, "retry_after"), true)
    G = same(G, "  and says how long to wait", fourth.retry_after > 0, true)
    G = same(G, "  without claiming the password was wrong",
             contains(fourth.reason, "too many attempts"), true)

    ' THE POINT OF A RATE LIMIT, and the thing a check of the refusal alone
    ' would miss: the CORRECT password is refused too. A limit that let the
    ' right password through would stop nobody, since the right password is
    ' what an attacker is looking for.
    right = id.authenticate(auth, { realm: "site", method: "password",
                                    account: "one@example.com",
                                    secret: "a good long password", source: "10.0.0.1" })
    G = same(G, "the CORRECT password is refused while throttled", right.ok, false)
    G = same(G, "  and throttled, not denied", has(right, "retry_after"), true)

    ' PER ACCOUNT, not globally: one address being hammered must not lock
    ' everybody else out, which is the other half of the denial of service.
    other = id.authenticate(auth, { realm: "site", method: "password",
                                    account: "two@example.com",
                                    secret: "another good password", source: "10.0.0.2" })
    G = same(G, "another account signs in normally while the first is throttled",
             other.ok, true)

    print ""
    print "-- THE WINDOW CLEARS, WHICH IS WHAT PROVES A THROTTLED ATTEMPT IS NOT RECORDED --"
    db = store.open(args[0], { create: false })
    before = counted(db, "one@example.com")
    ignored = wrong(auth, "one@example.com", "10.0.0.1")
    ignored = wrong(auth, "one@example.com", "10.0.0.1")
    G = same(G, "two more throttled attempts add NO rows to the attempt log",
             counted(db, "one@example.com"), before)
    sleep(3)
    back = id.authenticate(auth, { realm: "site", method: "password",
                                   account: "one@example.com",
                                   secret: "a good long password", source: "10.0.0.1" })
    G = same(G, "and once the window has passed the account signs in again", back.ok, true)
    G = same(G, "  at strength `password`", back.strength, "password")

    print ""
    print "-- THE SECOND CEILING, WHICH IS A DIFFERENT NUMBER --"
    ' Keyed on the source, so one machine cannot work through a list of
    ' accounts below each account's own ceiling. Five failures from one source
    ' across five DIFFERENT accounts, none of which is near the per-account
    ' ceiling of three.
    for i = 1 to 5
        ignored = wrong(auth, "nobody" + string(i) + "@example.com", "10.9.9.9")
    next
    blocked = wrong(auth, "nobody6@example.com", "10.9.9.9")
    G = same(G, "a sixth account tried from one source past a source ceiling of 5 is throttled",
             has(blocked, "retry_after"), true)
    elsewhere = wrong(auth, "nobody7@example.com", "10.9.9.8")
    G = same(G, "  while the same attempt from another source is only denied",
             has(elsewhere, "retry_after"), false)
    ignored = store.close(db.handle)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

function wrong( auth, account, source )
    return id.authenticate(auth, { realm: "site", method: "password",
                                   account: account, secret: "not the password",
                                   source: source })
end function

function counted( db, account )
    ' BY METHOD, as the core asks it: a factor's attempts and a password's are
    ' counted against different ceilings and so are different rows.
    return len(store.attempts_by_account(db.handle, "site", account, "password",
                                         from_epoch(to_epoch(now()) - 900)))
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
