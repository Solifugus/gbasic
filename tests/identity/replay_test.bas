' Two presentations of ONE code, at once (docs/identity_1_1_design.md §12
' increment 3 step 2: "two concurrent presentations of the same TOTP code, one
' of which must lose").
'
' WHY THIS CANNOT BE A CHECK INSIDE ONE PROCESS. Presenting a code twice in a
' row is refused by the counter the first presentation stored, and a fixture
' that only did that would stay green against the defect this exists to catch:
' read the counter, compare, write it back. That idiom is correct in one
' process and wrong in two, because between the read and the write another
' process fits a whole presentation of the same code. So there are two
' processes here, released together by a gate file, both presenting a code
' their PARENT computed -- the same six digits, not two codes that happen to
' agree -- and the store's conditional UPDATE is the only thing that can decide
' between them.
'
' THE STEP IS THE REAL THIRTY SECONDS, and the enrollment is confirmed with the
' PREVIOUS step's code, so the current one is still unspent when the children
' present it and neither has to wait for a boundary.
load identity as id
load identity_store_gsql as store
load accounts
load otp
load identity_keys_local as kp

program main( args )
    if len(args) < 3 then
        print to error "replay_test: <setup|present|counter> <db> <state> [which gate out]"
        exit(2)
    end if
    role = args[0]
    db = args[1]
    state_file = args[2]

    ' WHICH RACE: the TOTP counter's, or a recovery code's. Two mechanisms, one
    ' discipline -- both decide a winner in the WHERE of an UPDATE, and both are
    ' measured by two processes at one code rather than by one process twice.
    kind = "totp"
    if len(args) > 3 then
        kind = args[3]
    end if

    if role = "setup" then
        auth = id.authority({ transport: "embedded",
                              store: store.open(db, { create: true }),
                              keys: kp.open(db + "-keys", { create: true }),
                              accounts: { minimum_length: 8, factor_ceiling: 50,
                                          recovery_ceiling: 50 } })
        ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                            methods: ["password"], idle_seconds: 1800,
                                            absolute_seconds: 43200, returns: ["/"] })
        r = id.register_account(auth, { realm: "site", account: "race@example.com",
                                        secret: "a good long password" })
        ' TWO SESSIONS FOR ONE PERSON, as two devices are: a presentation
        ' rotates the session it was made with, so two children sharing one
        ' session would be racing over the session rather than over the code.
        a = id.authenticate(auth, { realm: "site", method: "password",
                                    account: "race@example.com",
                                    secret: "a good long password" })
        b = id.authenticate(auth, { realm: "site", method: "password",
                                    account: "race@example.com",
                                    secret: "a good long password" })
        if kind = "recovery" then
            ' TEN CODES, AND THE CHILDREN GET ONE OF THEM. The codes exist in
            ' the clear exactly once, in this answer, so the parent is the only
            ' place that can hand one to both children.
            made = id.generate_recovery_codes(auth, { session: a.session,
                                                      secret: "a good long password" })
            state = { method: "recovery", code: made.codes[0],
                      counter: 0, principal: r.principal,
                      a: a.session, b: b.session }
            write({file}state_file, json_encode(state))
            print "ready: one recovery code, two sessions, " + string(made.count) + " issued"
            exit(0)
        end if
        e = id.enroll_factor(auth, { session: a.session, method: "totp" })
        done = id.confirm_factor(auth, { session: a.session, method: "totp",
                                         code: code_at(e, -1) })
        if not done.ok then
            print to error "replay_test: the enrollment was not confirmed"
            exit(1)
        end if
        o = { digits: e.digits, period: e.period, algorithm: e.algorithm }
        now_at = to_epoch(now())
        state = { method: "totp", secret: e.secret, digits: e.digits,
                  period: e.period, algorithm: e.algorithm,
                  code: otp.totp(e.secret, now_at, o),
                  counter: otp.counter_at(now_at, o),
                  principal: r.principal, a: a.session, b: b.session }
        write({file}state_file, json_encode(state))
        print "ready: one code, two sessions, counter " + string(state.counter)
        exit(0)
    end if

    if role = "counter" then
        db2 = store.open(db, { create: false })
        st = json_decode(read({file}state_file))
        if st.method = "recovery" then
            ' THE INVARIANT FOR A RECOVERY CODE is the row count: ten issued,
            ' one spent, nine left however many processes presented it.
            print "counter: " + string(len(store.unspent_recovery_codes(db2.handle, "site", st.principal)))
            print "wanted: 9"
        else
            c = store.read_credential(db2.handle, st.principal, "totp")
            print "counter: " + string(c.last_counter)
            print "wanted: " + string(st.counter)
        end if
        ignored = store.close(db2.handle)
        exit(0)
    end if

    if role != "present" then
        print to error "replay_test: unknown role " + string(role)
        exit(2)
    end if

    which = args[3]
    gate = args[4]
    out = args[5]
    st = json_decode(read({file}state_file))
    session = st.a
    if which = "b" then
        session = st.b
    end if
    auth = id.authority({ transport: "embedded",
                          store: store.open(db, { create: false }),
                          keys: kp.open(db + "-keys", { create: false }),
                          accounts: { minimum_length: 8, factor_ceiling: 50,
                                      recovery_ceiling: 50 } })
    ' EVERYTHING EXPENSIVE IS DONE BEFORE THE GATE -- the store opened, the
    ' authority started, the hash of the baseline paid for -- so what follows
    ' the gate is the presentation and nothing else. A child that opened its
    ' store after the gate would reach the write seconds after its sibling and
    ' the race would never happen.
    '
    ' AND IT SAYS SO, which is the half that was missing. The runner used to
    ' sleep two seconds and then release the gate, which cannot FAIL -- a child
    ' that arrives late simply presents late, the two presentations serialise,
    ' and the loser is refused for the ordinary sequential reason while the tier
    ' passes. A fixed wait that stops measuring what it claims without failing
    ' is worse than one that breaks, and this is the tier whose entire purpose
    ' is to catch what a sequential test cannot. So readiness is a FACT the
    ' runner waits for, written here, immediately before the wait begins.
    ignored = write({file}(out + ".ready"), "ready" + chr(10))
    waited = 0
    while not exists({file}gate)
        waited = waited + 1
    end while
    write({file}out, answer_of(auth, session, st.code, st.method))
    exit(0)
end program

' The presentation, read as a word: `ok` when this process was the one that
' moved the counter, `REPLAYED` when it was not, and anything else named so a
' failure for another reason cannot be mistaken for either.
function answer_of( auth, session, code, method )
    on error goto next
    r = id.present_factor(auth, { session: session, method: method, code: code })
    if error then
        d = error.details
        error.clear()
        f = "refused"
        if is_record(d) then
            if has(d, "failure") then
                f = d.failure
            end if
        end if
        return f
    end if
    if r.ok then
        return "ok"
    end if
    return "denied"
end function

function code_at( e, shift )
    o = { digits: e.digits, period: e.period, algorithm: e.algorithm }
    return otp.totp(e.secret, to_epoch(now()) + (shift * e.period), o)
end function
