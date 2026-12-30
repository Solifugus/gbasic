' THE OPERATOR'S HALF: registering the first application, embedded
' (docs/identity_1_1_design.md §9b, §12 increment 4 step 2).
'
' WHY THIS EXISTS. Since administrative verbs over the socket need an
' administrative grant on the calling application, SOMEBODY has to enroll the
' first application -- and it cannot be an application over the socket, which
' would need a credential that does not exist yet. The bootstrap is embedded, by
' whoever owns the store, which is exactly who a deployment's operator is.
'
' It is not scaffolding invented for the suite: it is the operator step a real
' deployment performs once, and the suite doing it the same way is the point.
load identity as id
load identity_store_gsql as store

program main( args )
    auth = id.authority({ transport: "embedded",
                          store: store.open(args[0], { create: true }) })
    app = id.register_application(auth, { name: "the suite's console" })
    ' ONLY WHAT THE SUITE'S LOCAL FIXTURES ACTUALLY DO, and only in the realms
    ' they do it in. A bootstrap that granted everything would make every later
    ' refusal unprovable: the `trust` tier's whole claim is that an ungranted
    ' operation is refused, and it enrolls an application of its own precisely so
    ' this one cannot blur that.
    '
    ' A GRANT NAMES THE REALM THE OPERATION ACTS ON -- so an application granted
    ' to create realm `site` cannot create realm `payroll`, which is the point of
    ' naming it rather than granting the verb everywhere.
    i = 1
    while i < len(args)
        ignored = id.grant_admin(auth, { realm: args[i], application: app.application,
                                         operation: "register_realm" })
        ignored = id.grant_admin(auth, { realm: args[i], application: app.application,
                                         operation: "revoke_sessions" })
        i = i + 1
    end while
    print "APPLICATION " + app.application
    print "SECRET " + app.secret
    ignored = id.release(auth)
end program
