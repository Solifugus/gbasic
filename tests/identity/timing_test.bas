' Is the uniform answer uniform IN TIME? (docs/identity_1_1_design.md §11.)
'
' Two answers that read alike but take different lengths of time are not the
' same answer: an attacker with a list of addresses learns which ones exist by
' the clock. So the authority verifies the presented password against a decoy
' verifier when it found no credential, spending the same work and throwing the
' result away.
'
' THIS FIXTURE MEASURES, IT DOES NOT JUDGE. It prints the two timings and their
' ratio and leaves the verdict to tests/run_identity.sh, which also runs it
' against a copy of the core with the decoy removed -- without that control a
' band of 0.5 to 2.0 is just a number that happened to be true.
load identity as id
load identity_store_gsql as store

program main( args )
    auth = id.authority({ transport: "embedded",
                          store: store.open(args[0], { create: true }),
                          accounts: { minimum_length: 8, attempt_ceiling: 1000000,
                                      source_ceiling: 1000000 } })
    ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })
    ignored = id.register_account(auth, { realm: "site", account: "known@example.com",
                                          secret: "a good long password" })
    passes = number(args[1])

    ' A warm-up that is thrown away: the first sign-in of a run pays for the
    ' store's first write and for whatever the interpreter compiles on a first
    ' call, and neither belongs in either half of the ratio.
    ignored = spend(auth, "known@example.com", 2)
    ignored = spend(auth, "nobody@example.com", 2)

    known = spend(auth, "known@example.com", passes)
    missing = spend(auth, "nobody@example.com", passes)
    print "passes " + string(passes)
    print "known " + string(known)
    print "missing " + string(missing)
    print "ratio " + string(missing / known)
    ignored = id.release(auth)
end program

' Seconds for `passes` failed sign-ins, from the monotonic clock: the wall
' clock stops at seconds here by design and could not see this at all.
function spend( auth, account, passes )
    t0 = monotonic()
    for i = 1 to passes
        ignored = id.authenticate(auth, { realm: "site", method: "password",
                                          account: account,
                                          secret: "not the password" })
    next
    return monotonic() - t0
end function
