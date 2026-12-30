' THE NATIVE ORGANIZATION PROOF (docs/identity_1_1_design.md §12 increment 4,
' Draft 0.2 §13.1): a tenant, a local user, a native service, and scoped access
' -- with NO Google, NO GitHub and NO GCorp anywhere in the run.
'
' WHAT THE PROOF IS FOR. Every other identity story in this design passes
' through somebody else's platform at some point, and the question this answers
' is whether the organizational path depends on one. It does not: the realm is
' local, the people sign in with passwords this authority verified, the service
' is a principal of this authority's own, and every decision comes from this
' authority's own tables. The `external` method is never called, and the suite
' asserts that no provider is even configured -- an assertion that would be
' vacuous if the fixture had merely declined to use one.
'
' THE INVARIANT §1 CALLS THE ONE THAT KEEPS THE HALVES APART is checked here
' rather than described: an identity this authority does not know cannot be made
' a member, and belonging to a tenant is a second question from signing in. A
' person who signs in perfectly and belongs to nothing is DENIED.
load identity as id
load identity_store_gsql as store
load identity_keys_local as kp

program main( args )
    G = { passed: 0, failed: 0 }
    auth = id.authority({ transport: "embedded",
                          store: store.open(args[0], { create: true }),
                          keys: kp.open(args[0] + "-keys", { create: true }),
                          accounts: { minimum_length: 8 } })

    print "-- NOTHING EXTERNAL IS EVEN CONFIGURED --"
    c = id.capabilities(auth)
    G = same(G, "this authority has no providers at all", len(c.providers), 0)
    G = same(G, "  and says it decides scoped access from its own tables", c.scoped_access, true)
    G = same(G, "  while still being the same interface", c.interface, 1)

    print ""
    print "-- A REALM, A TENANT, AND TWO LOCAL PEOPLE --"
    ignored = id.register_realm(auth, { id: "corp", kind: "organization",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })
    ignored = id.register_realm(auth, { id: "shop", kind: "consumer",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })
    made = id.register_organization(auth, { realm: "corp", id: "acme", name: "Acme Ltd" })
    G = same(G, "a tenant is registered", made.ok, true)
    G = same(G, "  and reads back as active", id.organization(auth, { realm: "corp", organization: "acme" }).state, "active")
    G = refused(G, "  a second tenant of that name is refused", auth, "register_organization",
                { realm: "corp", id: "acme" }, "ORGANIZATION_TAKEN")
    ' A CONSUMER REALM IS NOT A TENANTLESS ORGANIZATIONAL ONE (§1). The one
    ' change this design refuses outright is letting those two collapse.
    G = refused(G, "  AND A TENANT CANNOT LIVE IN A CONSUMER REALM", auth, "register_organization",
                { realm: "shop", id: "acme" }, "REALM_KIND")

    boss = sign_up(auth, "corp", "boss@acme.example")
    clerk = sign_up(auth, "corp", "clerk@acme.example")
    outsider = sign_up(auth, "shop", "someone@example.com")
    G = same(G, "two people sign in with local passwords, no provider involved",
             boss.ok and clerk.ok, true)

    print ""
    print "-- IDENTITY IS NOT MEMBERSHIP (§1's invariant) --"
    G = refused(G, "a principal this authority does not know cannot be made a member", auth,
                "add_member", { realm: "corp", organization: "acme",
                                principal: "not-a-principal-at-all" }, "NO_PRINCIPAL")
    G = refused(G, "  nor one from another realm, whose identifier space is its own", auth,
                "add_member", { realm: "corp", organization: "acme",
                                principal: outsider.principal }, "WRONG_REALM")
    ' AND THE REFUSALS LEFT NOTHING BEHIND, which is the half a refusal's words
    ' cannot prove: a route that "cannot create a membership" has to be shown
    ' not to have created one.
    G = same(G, "  and neither refusal added a member",
             len(id.members(auth, { realm: "corp", organization: "acme" })), 0)

    joined = id.add_member(auth, { realm: "corp", organization: "acme",
                                   principal: boss.principal, role: "owner" })
    G = same(G, "a known principal joins the tenant", joined.ok, true)
    ignored = id.add_member(auth, { realm: "corp", organization: "acme",
                                    principal: clerk.principal, role: "staff" })
    G = same(G, "  and the tenant now has two members",
             len(id.members(auth, { realm: "corp", organization: "acme" })), 2)

    print ""
    print "-- SCOPED ACCESS, AND DEFAULT DENY --"
    ' A MEMBER WITH NO GRANT IS STILL DENIED. Belonging is not permission, and
    ' an authority holding no grants allows nothing rather than everything.
    d = id.authorize(auth, { session: boss.session, organization: "acme",
                             operation: "ledger.read" })
    G = same(G, "a member with no grant is denied", d.allowed, false)
    G = same(G, "  and told which question failed", d.reason, "no grant for that operation")
    G = same(G, "  with the principal DERIVED, never accepted", d.principal, boss.principal)
    G = same(G, "  and the role it holds there reported", d.role, "owner")

    ignored = id.grant_access(auth, { realm: "corp", organization: "acme",
                                      principal: boss.principal, operation: "ledger.read" })
    ignored = id.grant_access(auth, { realm: "corp", organization: "acme",
                                      principal: clerk.principal,
                                      operation: "ledger.read", resource: "invoices" })
    allowed = id.authorize(auth, { session: boss.session, organization: "acme",
                                   operation: "ledger.read" })
    G = same(G, "ONCE GRANTED, the same question is allowed", allowed.allowed, true)
    G = same(G, "  and nothing else is", id.authorize(auth, { session: boss.session,
                                                              organization: "acme",
                                                              operation: "ledger.write" }).allowed, false)

    ' A GRANT WITH A RESOURCE IS ONLY THAT RESOURCE; one without is all of them.
    narrow = id.authorize(auth, { session: clerk.session, organization: "acme",
                                  operation: "ledger.read", resource: "invoices" })
    G = same(G, "a grant naming a resource allows that resource", narrow.allowed, true)
    wide = id.authorize(auth, { session: clerk.session, organization: "acme",
                                operation: "ledger.read", resource: "payroll" })
    G = same(G, "  AND NOT ANOTHER ONE", wide.allowed, false)
    G = same(G, "  while the open grant covers any resource",
             id.authorize(auth, { session: boss.session, organization: "acme",
                                  operation: "ledger.read", resource: "payroll" }).allowed, true)

    print ""
    print "-- A NATIVE SERVICE IS A PRINCIPAL OF THIS AUTHORITY'S OWN --"
    ' NOT A PERSON AND NOT A PROVIDER'S: a service signs in with a credential
    ' this authority issued and is granted inside the tenant like anybody else,
    ' which is the whole of what "no external platform" has to mean.
    svc = sign_up(auth, "corp", "nightly-ledger@acme.example")
    ignored = id.add_member(auth, { realm: "corp", organization: "acme",
                                    principal: svc.principal, role: "service" })
    ignored = id.grant_access(auth, { realm: "corp", organization: "acme",
                                      principal: svc.principal, operation: "ledger.post" })
    sd = id.authorize(auth, { session: svc.session, organization: "acme",
                              operation: "ledger.post" })
    G = same(G, "the service is authorized for its own operation", sd.allowed, true)
    G = same(G, "  at the role it was given", sd.role, "service")
    G = same(G, "  and not for the people's", id.authorize(auth, { session: svc.session,
                                                                   organization: "acme",
                                                                   operation: "ledger.read" }).allowed, false)

    print ""
    print "-- REVOCATION, MEMBERSHIP AND THE TENANT ITSELF --"
    G = same(G, "revoking a grant takes the access away",
             id.revoke_access(auth, { realm: "corp", organization: "acme",
                                      principal: boss.principal,
                                      operation: "ledger.read" }).revoked, 1)
    G = same(G, "  so the same question is denied again",
             id.authorize(auth, { session: boss.session, organization: "acme",
                                  operation: "ledger.read" }).allowed, false)
    ' REMOVING A MEMBER DENIES EVERYTHING, without finding every grant: the
    ' membership is asked before the grants are.
    ignored = id.grant_access(auth, { realm: "corp", organization: "acme",
                                      principal: clerk.principal, operation: "ledger.list" })
    G = same(G, "a member with a grant is allowed",
             id.authorize(auth, { session: clerk.session, organization: "acme",
                                  operation: "ledger.list" }).allowed, true)
    G = same(G, "  removed from the tenant, they are denied",
             denied_after_removal(auth, clerk), "not a member of that organization")
    ' AND A GRANT GOES TO A MEMBER, which is why granting to a non-member is a
    ' refusal here rather than a denial later that reads like a missing grant.
    G = refused(G, "granting to somebody who does not belong is refused", auth,
                "grant_access", { realm: "corp", organization: "acme",
                                  principal: clerk.principal,
                                  operation: "ledger.list" }, "NOT_A_MEMBER")

    print ""
    print "-- AND NOT ONE EXTERNAL CALL IN ANY OF IT --"
    ' THE CONTROL FOR THE WHOLE FIXTURE. Every decision above came from this
    ' authority's own tables, and the proof that no provider could have been
    ' involved is that asking for one is refused by name.
    G = refused(G, "the external method is not even available in this realm", auth,
                "authenticate", { realm: "corp", method: "external",
                                  claim: "anything-at-all" }, "METHOD")
    G = same(G, "  and the audit shows the run was all local",
             len(id.notices(auth, { realm: "corp", principal: boss.principal })), 0)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' Removing the member and asking again, in one place, so the check above reads
' as the one fact it is asserting.
function denied_after_removal( auth, who )
    ignored = id.remove_member(auth, { realm: "corp", organization: "acme",
                                       principal: who.principal })
    return id.authorize(auth, { session: who.session, organization: "acme",
                                operation: "ledger.list" }).reason
end function

function sign_up( auth, realm, account )
    r = id.register_account(auth, { realm: realm, account: account,
                                    secret: "a good long password" })
    a = id.authenticate(auth, { realm: realm, method: "password",
                                account: account, secret: "a good long password" })
    return { ok: a.ok, principal: r.principal, session: a.session }
end function

' ---- the helpers --------------------------------------------------------
' A REFUSAL IS READ IN A FRAME OF ITS OWN: `on error goto next` is frame-scoped,
' so a refusal raised while it is armed in this same frame is recorded and
' stepped over rather than raised.
function refusal( auth, which, q )
    on error goto next
    if which = "register_organization" then
        r = id.register_organization(auth, q)
    end if
    if which = "add_member" then
        r = id.add_member(auth, q)
    end if
    if which = "grant_access" then
        r = id.grant_access(auth, q)
    end if
    if which = "authenticate" then
        r = id.authenticate(auth, q)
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
