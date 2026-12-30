' §9b's table, the rows that needed an application credential to exist
' (docs/identity_1_1_design.md §9b, §12 increment 4 step 2). The suite has named
' these as UNCOVERED since increment 2, because there was no application
' identity to attach a grant to; there is one now.
'
' REACHABILITY IS NOT AUTHORITY, which is the whole claim: an application that
' can open the socket -- and this one can, it is talking over it -- may still
' only do an administrative thing if its own identity carries that grant.
'
' BOTH HALVES IN ONE FIXTURE, deliberately. The bootstrap is EMBEDDED, because
' over the socket registering the first application would need a credential that
' does not exist yet; the measurements are over the SOCKET, because embedded is
' the mode where no credential is required and a test there would prove nothing.
' The two authorities talk to one store, which is what makes that possible.
load identity as id
load identity_store_gsql as store
load identity_keys_local as kp

program main( args )
    G = { passed: 0, failed: 0 }
    cfg = args[0]
    db_path = args[1]

    ' ---- the bootstrap, embedded ----------------------------------------
    boot = id.authority({ transport: "embedded",
                          store: store.open(db_path, { create: false }),
                          keys: kp.open(db_path + "-keys", { create: true }),
                          accounts: { minimum_length: 8 } })
    ignored = id.register_realm(boot, { id: "trustcorp", kind: "organization",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })
    ignored = id.register_organization(boot, { realm: "trustcorp", id: "acme",
                                               name: "Acme" })
    person = id.register_account(boot, { realm: "trustcorp",
                                         account: "person@acme.example",
                                         secret: "a good long password" })
    other = id.register_account(boot, { realm: "trustcorp",
                                        account: "other@acme.example",
                                        secret: "a good long password" })
    app = id.register_application(boot, { name: "the console" })
    ignored = id.grant_admin(boot, { realm: "trustcorp", application: app.application,
                                     operation: "add_member" })
    ' A SECOND APPLICATION WHOSE CREDENTIAL IS ALREADY DEAD, from an authority
    ' whose policy makes one that lives a second. The deadline is stored ON the
    ' credential, so the service enforces it whatever its own policy says.
    brief = id.authority({ transport: "embedded",
                           store: store.open(db_path, { create: false }),
                           keys: kp.open(db_path + "-keys", { create: false }),
                           accounts: { minimum_length: 8,
                                       application_credential_seconds: 1 } })
    stale = id.register_application(brief, { name: "the old one" })
    ignored = id.grant_admin(boot, { realm: "trustcorp", application: stale.application,
                                     operation: "add_member" })

    print "-- WHAT EACH MODE SAYS ABOUT ITSELF (§9b) --"
    G = same(G, "embedded needs no application credential: the application IS the process",
             id.capabilities(boot).application_credential, false)
    auth = id.authority({ config: cfg })
    G = same(G, "  while over the socket it is REQUIRED, and the record says so",
             id.capabilities(auth).application_credential, true)
    G = same(G, "  and this fixture really is on the socket", auth.transport, "local")

    print ""
    print "-- AN ADMINISTRATIVE VERB, FROM AN APPLICATION THAT CAN REACH THE SOCKET --"
    ' A MISSING FIELD AND A WRONG CREDENTIAL ARE DIFFERENT ANSWERS, on purpose
    ' and by the house convention: a caller that sent no `application` made a
    ' programming error and naming the field helps it, while a caller that sent
    ' the wrong secret is being told about AUTHORITY. Neither leaks anything --
    ' `capabilities` already says a credential is required here -- and a caller
    ' knows perfectly well which fields it sent.
    G = refused(G, "with no credential at all it is refused as the mistake it is", auth,
                { realm: "trustcorp", organization: "acme",
                  principal: person.principal }, "OPTIONS")
    G = refused(G, "  with a credential that is not right, the same", auth,
                { realm: "trustcorp", organization: "acme",
                  principal: person.principal,
                  application: app.application,
                  secret: "0000000000000000" }, "NO_APPLICATION")
    G = refused(G, "  and with an application nobody enrolled", auth,
                { realm: "trustcorp", organization: "acme",
                  principal: person.principal,
                  application: "no-such-application", secret: app.secret },
                "NO_APPLICATION")
    ' THE ROW THE SUITE HAS BEEN NAMING: the credential is right, the socket is
    ' open, and the operation is not granted. Refused.
    G = refused(G, "AN UNGRANTED OPERATION IS REFUSED, credential and all", auth,
                { realm: "trustcorp", organization: "acme",
                  principal: person.principal, operation: "ledger.read",
                  application: app.application, secret: app.secret },
                "NO_GRANT", "grant_access")
    ' AND THE EXPIRY IS ENFORCED, by the service, from the credential's own row.
    ' WAITED FOR RATHER THAN HOPED FOR: the credential lives one second, and the
    ' first draft of this check reached the call inside that second and was
    ' ANSWERED -- a check that passed only because the machine was slow would be
    ' the same check with the opposite verdict.
    sleep(2)
    G = refused(G, "an expired application credential is refused BY NAME", auth,
                { realm: "trustcorp", organization: "acme",
                  principal: person.principal,
                  application: stale.application, secret: stale.secret },
                "CREDENTIAL_EXPIRED")

    print ""
    print "-- AND WITH THE GRANT IT CARRIES, IT WORKS --"
    joined = id.add_member(auth, { realm: "trustcorp", organization: "acme",
                                   principal: person.principal, role: "staff",
                                   application: app.application, secret: app.secret })
    G = same(G, "the granted operation is performed", joined.ok, true)
    G = same(G, "  and the member is really there",
             len(id.members(boot, { realm: "trustcorp", organization: "acme" })), 1)
    ' REVOKING THE GRANT TAKES IT AWAY AGAIN, which is what makes the grant the
    ' thing that decided it rather than the credential.
    ignored = id.revoke_admin(boot, { realm: "trustcorp", application: app.application,
                                      operation: "add_member" })
    G = refused(G, "  revoked, the same call is refused again", auth,
                { realm: "trustcorp", organization: "acme",
                  principal: other.principal,
                  application: app.application, secret: app.secret }, "NO_GRANT")
    G = same(G, "  and that refusal added nobody",
             len(id.members(boot, { realm: "trustcorp", organization: "acme" })), 1)

    print ""
    print "-- THE CONTROL: ORDINARY WORK NEEDS NO CREDENTIAL --"
    ' A gate that made EVERYTHING administrative would pass every check above
    ' and break every application. `validate` acts on the session it was handed,
    ' which is the caller's own evidence, so it takes no credential -- and a
    ' person signing in through this socket needs none either.
    a = id.authenticate(auth, { realm: "trustcorp", method: "password",
                                account: "person@acme.example",
                                secret: "a good long password" })
    G = same(G, "somebody can still sign in over this socket with no credential", a.ok, true)
    G = same(G, "  and their session still validates", is_nothing(id.validate(auth, a.session)), false)
    G = same(G, "  and `capabilities` is answered to anyone, as §3 says it must be",
             id.capabilities(auth).interface, 1)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' ---- the helpers --------------------------------------------------------
' A REFUSAL IS READ IN A FRAME OF ITS OWN: `on error goto next` is frame-scoped,
' so a refusal raised while it is armed in this same frame is recorded and
' stepped over rather than raised.
function refusal( auth, q, which )
    on error goto next
    if which = "add_member" then
        r = id.add_member(auth, q)
    end if
    if which = "grant_access" then
        r = id.grant_access(auth, q)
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

function refused( G, what, auth, q, failure, which = "add_member" )
    g = G
    got = refusal(auth, q, which)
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
