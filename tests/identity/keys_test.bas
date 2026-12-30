' Keys at rest: where they live, how they rotate, and what happens when one is
' gone (docs/identity_1_1_design.md §5, §22; Matthew's ruling of 2026-12-29).
'
' THE INTERESTING CHECKS HERE ARE THE FAILURES. A key provider that works is
' easy; what §5 asks for is a provider that REFUSES -- a key file other accounts
' can read, a key version a sealed secret names and the file does not hold, and
' above all a freshly minted key beside credentials that are already encrypted,
' which means the keys were lost and not that this is a new deployment. The last
' of those is the one way a key provider can quietly destroy data, and it is
' checked by doing it.
'
' BACKUP AND RESTORE ARE DEMONSTRATED RATHER THAN DESCRIBED: the bundle is
' exported, the file is doctored until the factor cannot be read, and the bundle
' is put back and the factor read again.
load identity as id
load identity_store_gsql as store
load identity_keys_local as kp
load accounts
load otp

program main( args )
    G = { passed: 0, failed: 0 }
    db_path = args[0]
    key_dir = db_path + "-keys"
    key_file = join_path(key_dir, "keys.json")
    auth = id.authority({ transport: "embedded",
                          store: store.open(db_path, { create: true }),
                          keys: kp.open(key_dir, { create: true }),
                          accounts: { minimum_length: 8, factor_ceiling: 50,
                                      ' A SHORT PERIOD NEEDS A WIDE SKEW, and that
                                      ' pairing is the whole of why this is here.
                                      ' The period is 2s so the fixture can reach
                                      ' the NEXT counter without waiting out a
                                      ' real 30s step -- but then the default
                                      ' skew of 1 leaves only +/-2s between
                                      ' computing a code and the authority
                                      ' checking it, which is a race against the
                                      ' machine. It lost it in lane 2 of the gate
                                      ' on 2026-12-30 (compiled, under parallel
                                      ' load): the code fell outside the window,
                                      ' confirm answered `bad_code` and the
                                      ' fixture read `.enrolled` off a denial.
                                      ' A 30s period would have no margin problem
                                      ' and no way to reach the next counter;
                                      ' widening the skew keeps both.
                                      totp_step: 2, totp_window: 5 } })
    ignored = id.register_realm(auth, { id: "site", kind: "consumer",
                                        methods: ["password"], idle_seconds: 1800,
                                        absolute_seconds: 43200, returns: ["/"] })

    print "-- WHERE THE KEY LIVES --"
    G = same(G, "the key file is owner-only, read from the filesystem",
             permissions({file}key_file).mode, "0600")
    G = same(G, "  in a directory only its owner may enter",
             permissions({file}key_dir).mode, "0700")
    ' OUTSIDE THE IDENTITY DATABASE, which is Matthew's wording and a property
    ' rather than a habit: a backup of the database must not be a backup of the
    ' keys, or encrypting the secrets protects nothing a copy of the database
    ' does not already defeat.
    G = same(G, "  and NOT inside the database directory, so a database backup cannot carry it",
             starts_with(key_file, db_path + "/"), false)

    ' WHICH MECHANISM IS IN FORCE, asked of the authority rather than assumed:
    ' the mode on POSIX, a protected owner-only DACL on Windows, where
    ' `permissions` synthesises a mode from one attribute and `chmod` can
    ' express only the owner write bit. A deployment has to be able to see which
    ' of the two it is relying on.
    G = same(G, "the authority names the protection it is relying on",
             id.capabilities(auth).key_protection, expected_protection())
    G = same(G, "  and the provider says whether it CHECKED it, rather than implying it did",
             kp.open(key_dir, { create: false }).driver.protection({ path: key_dir, file: key_file }).checked,
             platform() != "windows")

    print ""
    print "-- A FACTOR, SEALED --"
    one = sign_up(auth, "person@example.com")
    e = id.enroll_factor(auth, { session: one.session, method: "totp" })
    done = id.confirm_factor(auth, { session: one.session, method: "totp",
                                     code: code_at(e, -1) })
    ' `ok` FIRST: reading `.enrolled` off a denial is an "unknown record field"
    ' runtime error, which says nothing about why the confirm was refused.
    G = same(G, "the confirmation is accepted", done.ok, true)
    G = same(G, "  and a factor is enrolled", done.enrolled, true)
    peek = store.open(db_path, { create: false })
    row = store.read_credential(peek.handle, one.principal, "totp")
    G = same(G, "  its secret stored sealed", accounts.is_sealed(row.verifier), true)
    G = same(G, "  under key version 1", row.key_version, 1)
    first = id.present_factor(auth, { session: one.session, method: "totp",
                                      code: code_at(e, 0) })
    G = same(G, "  and it opens, which is what sealing has to still allow", first.ok, true)

    print ""
    print "-- ROTATION IS TWO HALVES --"
    ' The provider mints; the authority re-seals. An old key is KEPT, because a
    ' secret sealed under it still needs it, and a deployment decides when
    ' nothing does.
    ' TWO BACKUPS, taken either side of the rotation, because WHEN a backup was
    ' taken turns out to be the whole of whether it restores anything.
    before_rotation = export_of(key_dir)
    turned = id.rotate_keys(auth)
    after_rotation = export_of(key_dir)
    G = same(G, "a new current version", turned.version, 2)
    G = same(G, "  and the sealed secrets were re-sealed under it", turned.resealed >= 1, true)
    G = same(G, "  with the old version still held, since a backup may name it",
             contains(turned.versions, 1), true)
    moved = store.read_credential(peek.handle, one.principal, "totp")
    G = same(G, "  the row now names the new version", moved.key_version, 2)
    G = differs(G, "  and its bytes changed", moved.verifier, row.verifier)
    sleep(3)
    after = id.present_factor(auth, { session: first.session, method: "totp",
                                      code: code_at(e, 0) })
    G = same(G, "AND THE FACTOR STILL WORKS, which is the only proof rotation kept it",
             after.ok, true)

    print ""
    print "-- A KEY OTHERS CAN READ IS REFUSED, NOT USED --"
    ' The protection this provider offers IS the mode, so using the file while
    ' the mode is wrong would be offering nothing while saying otherwise. And it
    ' is refused rather than repaired: a key that has been world-readable has to
    ' be assumed read.
    ignored = chmod({file}key_file, "0644")
    G = refused(G, "presenting the factor is refused by name", auth,
                { session: after.session, method: "totp", code: code_at(e, 0) },
                "KEYS_EXPOSED")
    ignored = chmod({file}key_file, "0600")

    print ""
    print "-- A KEY VERSION THAT IS GONE --"
    ' Doctored by hand, because this is the state a half-restored backup leaves:
    ' the row names a version the file no longer holds. It must be refused BY
    ' NAME and point at the backup -- a provider that minted a replacement here
    ' would hand back something that decrypts nothing, and the failure would
    ' read as "that factor is broken" rather than "the key is not here".
    ignored = write({file}key_file, without_version(export_of(key_dir), 2))
    ignored = chmod({file}key_file, "0600")
    G = refused(G, "the factor cannot be read, and the refusal names the version", auth,
                { session: after.session, method: "totp", code: code_at(e, 0) },
                "NO_KEY")
    ' THE RESTORE, and the lesson about WHEN a backup was taken. The bundle from
    ' before the rotation holds version 1 only, so putting it back restores
    ' nothing the row needs -- and says so by the same name, which is an
    ' operator being told to find a newer backup rather than being told the
    ' factor is broken.
    ignored = write({file}key_file, before_rotation)
    ignored = chmod({file}key_file, "0600")
    G = refused(G, "  a backup from BEFORE the rotation does not restore it", auth,
                { session: after.session, method: "totp", code: code_at(e, 0) },
                "NO_KEY")
    ignored = write({file}key_file, after_rotation)
    ignored = chmod({file}key_file, "0600")
    sleep(3)
    back = id.present_factor(auth, { session: after.session, method: "totp",
                                     code: code_at(e, 0) })
    G = same(G, "AND WITH THE RIGHT BACKUP RESTORED IT READS AGAIN", back.ok, true)

    print ""
    print "-- AND A KEY THAT WAS NEVER THERE --"
    ' THE ONE WAY A KEY PROVIDER CAN QUIETLY DESTROY DATA: a new key file beside
    ' credentials that are already sealed. The provider cannot know -- it cannot
    ' see the database -- so the authority asks, and refuses to start.
    ignored = delete_tree({file}key_dir)
    G = same(G, "the key directory is gone", exists({file}key_file), false)
    G = same(G, "  and the store still holds sealed secrets",
             store.count_sealed(peek.handle) > 0, true)
    ' CALLED ONCE, into a variable: calling it twice would create the key
    ' directory on the first call and the second would find it already there,
    ' which is a green check measuring nothing.
    lost = start_refusal(db_path, key_dir)
    G = same(G, "A FRESH KEY BESIDE SEALED CREDENTIALS REFUSES TO START", lost, "KEY_LOST")
    ' And the same provider against a store with nothing sealed is fine, which
    ' is the control: the refusal is about the CREDENTIALS, not about the keys
    ' being new.
    G = same(G, "  while a new store with nothing sealed starts on a new key",
             start_refusal(db_path + "-fresh", key_dir + "-fresh"), "ANSWERED")
    ' A provider told it may NOT create one refuses too, which is what a
    ' production deployment sets so that a missing key file is never a start.
    G = same(G, "  and `create: false` refuses a key directory that is not there",
             open_refusal(key_dir + "-nothing"), "NO_KEYS")
    ignored = store.close(peek.handle)

    print ""
    print "checks: " + string(G.passed + G.failed)
    print "failed: " + string(G.failed)
    if G.failed > 0 then
        exit(1)
    end if
end program

' The mechanism this platform's key file is protected by. A fixture that said
' `mode` unconditionally would be asserting it is not on Windows.
function expected_protection()
    if platform() = "windows" then
        return "dacl"
    end if
    return "mode"
end function

function export_of( dir )
    p = kp.open(dir, { create: false })
    return p.driver.export_keys(p.handle)
end function

' A bundle with one version removed -- the state a half-restored backup leaves.
function without_version( bundle, version )
    held = json_decode(bundle)
    out = { format: 1, current: held.current, keys: { } }
    for each k in keys(held.keys)
        if k != string(version) then
            out.keys[k] = held.keys[k]
        end if
    next
    return json_encode(out)
end function

' Starting an authority on a provider that just minted its first key, against a
' store that may or may not hold sealed secrets. Answers the failure's name, or
' ANSWERED when it started.
function start_refusal( db_path, key_dir )
    on error goto next
    a = id.authority({ transport: "embedded",
                       store: store.open(db_path, { create: true }),
                       keys: kp.open(key_dir, { create: true }),
                       accounts: { minimum_length: 8 } })
    if error then
        d = error.details
        error.clear()
        return failure_of(d)
    end if
    return "ANSWERED"
end function

function open_refusal( key_dir )
    on error goto next
    p = kp.open(key_dir, { create: false })
    if error then
        d = error.details
        error.clear()
        return failure_of(d)
    end if
    return "ANSWERED"
end function

function failure_of( d )
    if is_record(d) then
        if has(d, "failure") then
            return d.failure
        end if
    end if
    return "refused"
end function

function code_at( e, shift )
    o = { digits: e.digits, period: e.period, algorithm: e.algorithm }
    return otp.totp(e.secret, to_epoch(now()) + (shift * e.period), o)
end function

function sign_up( auth, account )
    r = id.register_account(auth, { realm: "site", account: account,
                                    secret: "a good long password" })
    a = id.authenticate(auth, { realm: "site", method: "password",
                                account: account, secret: "a good long password" })
    return { principal: r.principal, session: a.session }
end function

function refusal( auth, q )
    on error goto next
    r = id.present_factor(auth, q)
    if error then
        m = error.message
        d = error.details
        error.clear()
        return { refused: true, failure: failure_of(d), message: m }
    end if
    return { refused: false, failure: "", message: "" }
end function

function refused( G, what, auth, q, failure )
    g = G
    got = refusal(auth, q)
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
