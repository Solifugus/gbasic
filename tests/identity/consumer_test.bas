' THE SINGLE-SITE CONSUMER PROOF (docs/identity_1_1_design.md §12 increment 5,
' Draft 0.2 §13.2): one site signs a person in with a local account and with an
' external provider, the account page lists what they can sign in with,
' sign-out works per device and everywhere, and closure removes what could sign
' in or act.
'
' SINGLE SITE, NO BROKER. Everything here is one authority and one realm: there
' is no accounts.tedderland.com in the middle, no cross-site session, and no
' third party told who signed in. That is the half of §13.2 easiest to lose by
' accident and the reason the fixture is one program.
'
' THE LOCAL ACCOUNT IS IN THE SAME LIST as the external ones, because a local
' credential IS a linked identity (§20). Two lists -- a local one and an
' external one -- could disagree about how somebody signs in, which is exactly
' the kind of disagreement an account page exists to prevent.
load identity as id
load identity_store_gsql as store
load identity_keys_local as kp
load webclient

program main( args )
    G = { passed: 0, failed: 0 }
    prov_a = args[0]
    mode = args[1]
    target = args[2]
    app = args[3]
    secret = args[4]
    prov_b = ""
    if len(args) > 5 then
        prov_b = args[5]
    end if

    if mode = "local" then
        auth = id.authority({ config: target })
    else
        auth = id.authority({ transport: "embedded",
                              store: store.open(target, { create: true }),
                              keys: kp.open(target + "-keys", { create: true }),
                              providers: providers_of(prov_a, prov_b),
                              accounts: { minimum_length: 8 } })
    end if
    print "-- THE SITE, IN " + upper(mode) + " MODE --"
    G = same(G, "the authority is in the mode the runner asked for", auth.transport, mode)

    ignored = id.register_realm(auth, { id: "tedderland", kind: "consumer",
                                       methods: ["password", "external"],
                                       idle_seconds: 1800, absolute_seconds: 43200,
                                       returns: ["/account"],
                                       realm: "tedderland",
                                       application: app, secret: secret })

    print ""
    print "-- A LOCAL ACCOUNT, ON TWO DEVICES --"
    made = id.register_account(auth, { realm: "tedderland",
                                       account: "person@tedderland.test",
                                       secret: "a good long password" })
    laptop = sign_in(auth, "person@tedderland.test", "laptop")
    phone = sign_in(auth, "person@tedderland.test", "phone")
    G = same(G, "signed in on a laptop", laptop.ok, true)
    G = same(G, "  and on a phone", phone.ok, true)
    devices = id.sessions(auth, { session: laptop.session })
    G = same(G, "both devices are listed", len(devices), 2)
    G = same(G, "  and the one asking is marked as this one",
             len(filter_this(devices)), 1)

    page = id.account(auth, { session: laptop.session })
    G = same(G, "the account page lists one way in so far", len(page.identities), 1)
    G = same(G, "  which is the local account", page.identities[0].local, true)
    G = same(G, "  no factor yet", page.factor, false)
    G = same(G, "  and no recovery codes yet", page.recovery_codes_left, 0)

    print ""
    print "-- AND AN EXTERNAL ONE, ADDED TO THE ACCOUNT THEY ALREADY HAVE --"
    ' NOT `authenticate`: that would sign them in AS the external identity and
    ' mint a second principal. Linking attaches it to the principal they are.
    first = claim_from(auth, prov_a)
    linked = id.link_identity(auth, { session: laptop.session, claim: first.reference,
                                      secret: "a good long password" })
    G = same(G, "the external identity is linked", linked.ok, true)
    G = same(G, "  to the principal they already were", linked.principal, made.principal)
    page = id.account(auth, { session: laptop.session })
    G = same(G, "the page now lists two ways in", len(page.identities), 2)
    G = same(G, "  one local and one not", len(local_ones(page.identities)), 1)

    ' THE PROOF IT TAKES IS THE ONE REPLACING A FACTOR TAKES: a session alone
    ' cannot add a way in, because a stolen one that could would have bypassed
    ' the factor permanently.
    second = claim_from(auth, prov_a)
    G = refused(G, "a session alone cannot add a way in", auth, "link",
                { session: laptop.session, claim: second.reference }, "OPTIONS")

    print ""
    print "-- AND SOMEBODY ELSE'S ACCOUNT CANNOT BE TAKEN THIS WAY --"
    ignored = id.register_account(auth, { realm: "tedderland",
                                          account: "other@tedderland.test",
                                          secret: "a good long password" })
    intruder = sign_in(auth, "other@tedderland.test", "laptop")
    third = claim_from(auth, prov_a)
    G = refused(G, "linking an identity that is already somebody's is refused", auth, "link",
                { session: intruder.session, claim: third.reference,
                  secret: "a good long password" }, "LINK_TAKEN")

    print ""
    print "-- REMOVING A WAY IN, EXCEPT THE LAST --"
    gone = id.unlink_identity(auth, { session: laptop.session,
                                      issuer: page.identities[0].issuer,
                                      subject: page.identities[0].subject,
                                      secret: "a good long password" })
    G = same(G, "one of the two can be removed", gone.removed, 1)
    left = id.account(auth, { session: laptop.session })
    G = same(G, "  leaving one", len(left.identities), 1)
    G = refused(G, "AND THE LAST ONE CANNOT, since that closes the account by accident",
                auth, "unlink",
                { session: laptop.session, issuer: left.identities[0].issuer,
                  subject: left.identities[0].subject,
                  secret: "a good long password" }, "LAST_IDENTITY")

    print ""
    print "-- SIGN-OUT, PER DEVICE AND EVERYWHERE --"
    G = same(G, "signing one device out revokes exactly that one",
             id.revoke_session(auth, phone.session), 1)
    G = same(G, "  that device is signed out", is_nothing(id.validate(auth, phone.session)), true)
    G = same(G, "  and the other is not", is_nothing(id.validate(auth, laptop.session)), false)
    again = sign_in(auth, "person@tedderland.test", "tablet")
    G = same(G, "signing out everywhere revokes the rest",
             id.revoke_sessions(auth, { realm: "tedderland", principal: made.principal,
                                        application: app, secret: secret }) >= 2, true)
    G = same(G, "  so neither device is signed in",
             is_nothing(id.validate(auth, again.session)) and is_nothing(id.validate(auth, laptop.session)),
             true)

    print ""
    print "-- CLOSURE --"
    back = sign_in(auth, "person@tedderland.test", "laptop")
    shut = id.close_account(auth, { session: back.session, secret: "a good long password" })
    G = same(G, "the account closes", shut.ok, true)
    G = same(G, "  its sessions revoked", shut.sessions_revoked >= 1, true)
    G = same(G, "  its ways in removed", shut.identities_removed, 1)
    G = same(G, "  its credentials removed", shut.credentials_removed >= 1, true)
    G = same(G, "  and the principal marked closed", shut.principal_closed, true)
    ' WHAT CLOSURE MEANS IS THAT NOTHING WORKS AFTERWARDS, which is a different
    ' claim from the counts above and the one worth making.
    G = same(G, "THE PASSWORD NO LONGER SIGNS ANYBODY IN",
             id.authenticate(auth, { realm: "tedderland", method: "password",
                                     account: "person@tedderland.test",
                                     secret: "a good long password" }).ok, false)
    G = same(G, "  and the session it was closed from is gone",
             is_nothing(id.validate(auth, back.session)), true)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' The providers an EMBEDDED run configures for itself. In local mode they are
' the service's, from its own configuration, which is the arrangement §10 is
' about: the exchange happens inside the authority either way.
function providers_of( prov_a, prov_b )
    out = { fixture: provider_at(prov_a) }
    if prov_b != "" then
        out.second = provider_at(prov_b)
    end if
    return out
end function

function provider_at( dir )
    cfg = json_decode(read(join_path(dir, "provider.json")))
    return { name: "fixture", flow: "oidc", issuer: cfg.issuer,
             authorization_endpoint: cfg.base + "/authorize",
             token_endpoint: cfg.base + "/token",
             client_id: cfg.client_id, client_secret: cfg.client_secret,
             redirect_uri: cfg.redirect_uri,
             jwks: read(join_path(dir, "jwks.json")),
             scopes: ["openid", "email"] }
end function

' One whole external round trip, answering the single-use claim reference.
function claim_from( auth, dir )
    b = id.begin_external(auth, { realm: "tedderland", provider: "fixture",
                                  return_to: "/account" })
    back = json_decode(webclient.get(b.location).body)
    return id.complete_external(auth, { realm: "tedderland",
                                        callback: { state: back.state, code: back.code,
                                                    binding: b.cookies[0].value } })
end function

function sign_in( auth, account, device )
    return id.authenticate(auth, { realm: "tedderland", method: "password",
                                   account: account, secret: "a good long password",
                                   device: device })
end function

function filter_this( devices )
    out = []
    for each d in devices
        if d.this then
            append(out, d)
        end if
    next
    return out
end function

function local_ones( identities )
    out = []
    for each i in identities
        if i.local then
            append(out, i)
        end if
    next
    return out
end function

' ---- the helpers --------------------------------------------------------
function refusal( auth, which, q )
    on error goto next
    if which = "link" then
        r = id.link_identity(auth, q)
    end if
    if which = "unlink" then
        r = id.unlink_identity(auth, q)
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
