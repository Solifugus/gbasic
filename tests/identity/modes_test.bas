' THE SAME SIGN-IN, EMBEDDED AND OVER A SOCKET (docs/identity_1_1_design.md
' §12 increment 2, the `modes` tier).
'
' WHAT THIS FIXTURE PRINTS IS WHAT MUST NOT DIFFER. Everything an authority
' answers that is random by construction -- a session id, a principal id, a
' claim reference -- is replaced by its SHAPE, and everything that is a clock
' reading is replaced by whether the ordering holds. What remains is the part a
' transport could get wrong: the subject the provider vouched for, the strength
' earned, the realm policy read from the configuration, each refusal's named
' code, and whether a single-use thing is single-use. The runner diffs the two
' transcripts byte for byte.
'
' THE TRANSPORT ITSELF GOES TO STANDARD ERROR, not into the transcript: it is
' the one thing that is SUPPOSED to differ, and a fixture that had to be
' diffed with a line excluded would be a fixture whose own output nobody could
' check.
'
'   gbasic modes_test.bas PROVIDER_DIR CONFIG
'
' The configuration decides the mode -- there is no mode argument, because
' §9a's whole point is that the application does not change.
load identity as id
load webclient

program main( args )
    cfg = json_decode(read(join_path(args[0], "provider.json")))
    auth = id.authority({ config: args[1] })

    c = id.capabilities(auth)
    print to error "transport: " + c.transport + " (" + auth.source + ")"

    say("interface", string(c.interface))
    say("issues tokens", string(c.issues_tokens))
    say("synchronizes", string(c.synchronizes))
    ' TO STDERR, BESIDE THE TRANSPORT, because it is the second thing that MUST
    ' differ by mode and so cannot be in the diffed transcript: §9b requires a
    ' credential over a socket and none embedded, where the calling application
    ' IS the process. Putting it in the transcript made the two runs differ and
    ' the tier say so -- which was the tier working, not a defect. The runner
    ' holds the two values to §9b's claim instead.
    print to error "application credential required: " + string(c.application_credential)
    say("operations", join(sort(c.operations), ","))
    say("providers", join(c.providers, ","))
    say("health", string(id.health(auth).ok))

    ' The realm takes its deadlines from the configuration's `session:`
    ' section, which is 25 minutes and 11 hours -- deliberately not the
    ' built-in 30 and 12, so these numbers could only have been read.
    ' THE CREDENTIAL IS PASSED IN BOTH RUNS and printed in neither, so the two
     ' transcripts stay byte-identical while the LOCAL run is the only one that
     ' needs it: registering a realm is realm policy, which §9b makes
     ' administrative, and embedded the calling application IS the process.
    ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                        methods: ["external"],
                                        returns: ["/dashboard"],
                                        realm: "site",
                                        application: args[2], secret: args[3] })
    r = id.realm(auth, "site")
    say("the realm's idle seconds, from the configuration", string(r.idle_seconds))
    say("the realm's absolute seconds, from the configuration", string(r.absolute_seconds))

    b = id.begin_external(auth, { realm: "site", provider: "fixture",
                                  return_to: "/dashboard" })
    say("the location is the provider's", string(starts_with(b.location, cfg.base + "/authorize")))
    say("  it carries a PKCE challenge", string(contains(b.location, "code_challenge_method=S256")))
    say("  and no client secret", string(contains(b.location, cfg.client_secret)))
    say("one binding cookie", string(len(b.cookies)))
    say("  HttpOnly/SameSite", string(b.cookies[0].http_only) + "/" + b.cookies[0].same_site)
    shape("the state", b.state)

    back = webclient.get(b.location)
    say("the provider answered the authorization request", string(back.status))
    handoff = json_decode(back.body)
    say("  and echoed our state", string(handoff.state = b.state))

    done = id.complete_external(auth, { realm: "site",
                                        callback: { state: handoff.state,
                                                    code: handoff.code,
                                                    binding: b.cookies[0].value } })
    say("the subject", done.subject)
    say("  email and whether it is verified", done.email + "/" + string(done.email_verified))
    say("  the strength earned", done.strength)
    say("  the return destination", done.return_to)
    shape("  the claim reference", done.reference)

    ' §9b: a claim RECORD where a reference belongs, which an application
    ' could have assembled. The code must be the same whichever side of a
    ' socket the refusal was decided on.
    named("a forged claim record", auth, "authenticate",
         { realm: "site", method: "external", claim: { subject: "forged" } })

    s = id.authenticate(auth, { realm: "site", method: "external",
                                claim: done.reference })
    shape("the session", s.session)
    say("  its strength", s.strength)
    say("  its realm", s.realm)
    shape("  its principal", s.principal)
    say("  the idle deadline is before the absolute one",
        string(to_epoch(s.idle_deadline) <= to_epoch(s.absolute_deadline)))

    ' THE SAME REFERENCE AGAIN. Single use is decided by an UPDATE whose WHERE
    ' holds `consumed_at is null`, so this must refuse in either mode.
    named("the same claim reference a second time", auth, "authenticate",
         { realm: "site", method: "external", claim: done.reference })

    v = id.validate(auth, s.session)
    say("validate answers the same principal", string(v.principal = s.principal))
    say("  and the same realm", v.realm)
    say("validate of an id nobody issued", type(id.validate(auth, "nope")))
    say("validate of nothing", type(id.validate(auth, nothing)))

    a = id.authorize(auth, { session: s.session, organization: "tedderland",
                             operation: "read", resource: "post/1" })
    say("authorize with no grant table defaults to", string(a.allowed) + "/" + a.reason)
    ' §9b's table says `authorize` is "refused when ... evidence that does not
    ' validate". It is DENIED rather than raised, and the design doc is
    ' corrected to say so: an authorization question gets an authorization
    ' answer, and the invariant that matters -- never `allowed` on evidence
    ' that did not validate -- holds either way. What a raise would add is a
    ' caller who forgot to catch it.
    bad = id.authorize(auth, { session: "nope", organization: "tedderland",
                               operation: "read" })
    say("authorize on evidence that does not validate", string(bad.allowed) + "/" + bad.reason)
    say("  and it names no principal", type(bad.principal))
    named("authorize with no organization", auth, "authorize",
          { session: s.session, operation: "read" })

    fresh = id.rotate_session(auth, s.session)
    shape("the rotated session", fresh)
    say("  the old identifier stops validating", type(id.validate(auth, s.session)))
    say("  the new one validates", string(not is_nothing(id.validate(auth, fresh))))

    say("revoking the new one", string(id.revoke_session(auth, fresh)))
    say("  after which it does not validate", type(id.validate(auth, fresh)))
    say("revoking it again", string(id.revoke_session(auth, fresh)))

    ignored2 = id.release(auth)
    print "done"
end program

' A value whose bytes are random by construction is printed as its SHAPE, so
' the two transcripts can be compared at all.
function shape( what, v )
    print what + ": " + type(v) + "[" + string(len(v)) + "]"
    return nothing
end function

function say( what, v )
    print what + ": " + v
    return nothing
end function

' A refusal is printed as its NAMED CODE (§6 rule 7), not its words: the words
' are the same here, but the code is the thing a caller branches on and the
' thing that has to survive a socket.
function named( what, auth, verb, arg )
    on error goto next
    answered = _reach(auth, verb, arg)
    if error then
        f = "ERROR"
        d = error.details
        if is_record(d) then
            if has(d, "failure") then
                f = d.failure
            end if
        end if
        error.clear()
        print what + " -> refused " + f
        return nothing
    end if
    print what + " -> NOT REFUSED (" + type(answered) + ")"
    return nothing
end function

function _reach( auth, verb, arg )
    if verb = "authenticate" then
        return id.authenticate(auth, arg)
    end if
    return id.authorize(auth, arg)
end function
