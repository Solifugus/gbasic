' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' identity_authority -- the authority core (docs/identity_1_1_design.md §3, §5).
'
' THIS IS NOT THE APPLICATION'S LIBRARY. `identity` is; this is what `identity`
' reaches in embedded mode and what the local service runs. The division is
' §5's: policy lives here -- what a session's deadlines are, what strength an
' authentication earned, whether a return destination is allowed -- and the
' store driver only persists. The core therefore has the CLOCK (§6 rule 4:
' deadlines are absolute instants supplied by the authority, never durations a
' caller adds to its own clock) and the store has no opinion about time.
'
' WHAT THE CORE DERIVES RATHER THAN ACCEPTS is the security property of §9b,
' and it is the reason `authorize` takes session evidence instead of a
' principal. In embedded mode taking a principal from the caller is merely
' redundant; the moment the authority is a service it is an authorization
' bypass, because any application that can reach the socket could name any
' principal it liked. Nothing an application asserts about who it is acting for
' is trusted here. Only what this library validated.
'
' NAMED CODES: §6 rule 7 asks that refusals carry codes a caller can branch on
' without reading prose. They arrive as `error.details.failure` rather than
' `error.details.code`, which is the spelling the rest of the tree uses,
' because a gBASIC library CANNOT produce the latter: a text `code` on a
' structured raise is intercepted and silently dropped (DOGFOOD.md,
' 2026-12-27). The name differs; the contract does not.
library identity_authority

    ' THE AUTHORITY OWNS THE NETWORK (§10), and this load is where that stops
    ' being a sentence: the token exchange and the JWKS fetch are made from
    ' here. Until the `modes` tier ran the same sign-in through a service, the
    ' core reached `webclient` without loading it and worked only because the
    ' application in embedded mode had loaded it -- the exact arrangement §10
    ' exists to end. A library's dependencies are its own.
    load webclient
    load oidc
    ' The POLICY of a local credential, kept out of here for the reason §7
    ' keeps `oidc` out of an application: a rate window, a password rule and a
    ' replay verdict are decisions, and decisions are testable against stated
    ' inputs only while nothing in them reads a clock or a store.
    load accounts

    ' ---- the authority -----------------------------------------------------
    ' `options` is { store, providers, decide, interface_wanted }. The store is
    ' a value carrying its own driver (§5), so nothing below names G-SQL.
    function start( options )
        if not is_record(options) then
            _refuse("OPTIONS", "identity: an authority is started from a record of options")
        end if
        if not has(options, "store") then
            _refuse("NO_STORE", "identity: an authority needs a store; see identity_store_gsql.open")
        end if
        st = options.store
        if not is_record(st) then
            _refuse("NO_STORE", "identity: `store` is a store value, and this one is " + type(st))
        end if
        if not has(st, "driver") then
            _refuse("NO_STORE", "identity: `store` carries no driver table; it is not a store")
        end if
        if st.interface != interface_version() then
            _refuse("STORE_INTERFACE", "identity: this store speaks driver interface " + string(st.interface) + "; this core knows " + string(interface_version()))
        end if
        ' THE KEY PROVIDER (§5, settled by Matthew 2026-12-29). A factor's
        ' secret is sealed before it reaches storage, and the key lives outside
        ' the identity database under this authority's control -- so the
        ' provider arrives here as a value carrying its own driver table, the
        ' same arrangement the store has, and a second provider is a second
        ' library with nothing else to change. `identity` names no provider, so
        ' an OS credential store or a KMS later changes no application's code.
        keys = nothing
        if has(options, "keys") then
            kp = options.keys
            if not is_record(kp) then
                _refuse("NO_KEYS", "identity: `keys` is a key provider value, and this one is " + type(kp))
            end if
            if not has(kp, "driver") then
                _refuse("NO_KEYS", "identity: `keys` carries no driver table; it is not a key provider")
            end if
            if kp.interface != interface_version() then
                _refuse("KEYS_INTERFACE", "identity: this key provider speaks interface " + string(kp.interface) + "; this core knows " + string(interface_version()))
            end if
            ' NEVER A SILENTLY REPLACED KEY (Matthew, 2026-12-29). A provider
            ' that has just MINTED its first key, beside a store that already
            ' holds sealed secrets, means the keys were lost -- not that this is
            ' a new deployment. Starting would leave every enrolled factor
            ' unreadable while looking like a clean start, and the person whose
            ' factor it was would discover it at their next login.
            if _flag(kp, "created") then
                sealed = st.driver.count_sealed(st.handle)
                if sealed > 0 then
                    _refuse("KEY_LOST", "identity: a key provider minted a FIRST key, and this store already holds " + string(sealed) + " sealed factor secrets -- a new key leaves every one of them unreadable. Restore the key backup; this authority will not start on fresh keys beside sealed credentials")
                end if
            end if
            keys = kp
        end if
        core = { interface: interface_version(), store: st, keys: keys,
                 providers: _opt_record(options, "providers"),
                 session: _session_of(options),
                 transport: _opt_text(options, "transport", "embedded"),
                 ' ONE HASH AT START, not one per request: what this build's
                 ' password parameters are, and the decoy an unknown account is
                 ' answered against so the uniform answer of §11 is uniform in
                 ' time as well as in words.
                 baseline: accounts.baseline(),
                 accounts: accounts.policy(_opt_record(options, "accounts")),
                 decide: nothing,
                 ' IN ORDER, weakest first: what was done AT THIS LOGIN, which
                 ' is what §10 records on the session. A session that presented
                 ' a second factor reads `totp`, and one that only ever gave a
                 ' password reads `password`, however many factors the account
                 ' has enrolled.
                 strengths: ["external", "password", "recovery", "totp"] }
        if has(options, "decide") then
            core.decide = options.decide
        end if
        return core
    end function

    function interface_version()
        return 1
    end function

    ' ---- one dispatch table, for both transports ---------------------------
    ' `identity` reaches a verb BY NAME, embedded and over a socket alike,
    ' which is what makes §12's `modes` tier a measurement rather than a hope:
    ' there is one table here, not an embedded path and a service path that
    ' have to be kept in step. The service (identity_service) calls this with
    ' the verb a request names; the embedded transport calls it with the verb
    ' the application's call named. Nothing else differs.
    '
    ' AN UNKNOWN VERB IS REFUSED BY NAME rather than ignored: a client built
    ' against a later interface must hear that, and `capabilities` is how it
    ' should have asked first (§3).
    function perform( core, verb, arg )
        r = _attempt(core, verb, arg)
        if r.ok then
            return r.value
        end if
        ' RAISED OUT HERE, outside the frame that armed `on error goto next`:
        ' a raise inside an armed frame is recorded and stepped over, so a
        ' refusal written there would be silently swallowed and `perform`
        ' would answer `nothing` -- which for `validate` is the answer for an
        ' unknown session. The whole reason this is two functions.
        error { message: r.message, source: "identity", failure: r.failure }
    end function

    function _attempt( core, verb, arg )
        on error goto next
        v = _dispatch(core, verb, arg)
        if error then
            m = error.message
            f = ""
            d = error.details
            if is_record(d) then
                if has(d, "failure") then
                    f = d.failure
                end if
            end if
            error.clear()
            if f != "" then
                ' Already one of ours: carried unchanged, so a caller's branch
                ' on `error.details.failure` means the same thing whichever
                ' side of a socket decided it.
                return { ok: false, value: nothing, message: m, failure: f }
            end if
            ' §6 RULE 2: "never ... a store's own error". A lost G-SQL owner, a
            ' full disk or a database another machine has taken reaches a
            ' caller as STORAGE with the storage's own words KEPT in the
            ' message -- useful to an operator, branchable by a program. What
            ' it must never become is `nothing`: that is `validate`'s answer
            ' for an unknown session, and a transient storage failure read as
            ' "no such session" would sign people out for a disk.
            return { ok: false, value: nothing,
                     message: "identity: this authority's storage could not answer (" + m + ")",
                     failure: "STORAGE" }
        end if
        return { ok: true, value: v, message: "", failure: "" }
    end function

    ' WHICH VERBS ARE ADMINISTRATIVE (§9b), as a LIST IN ONE PLACE rather than a
    ' check repeated in each of them. A verb that decides who may do what, or
    ' that acts on somebody other than the caller, is administrative: realm and
    ' tenant policy, membership, grants, another principal's sessions, the keys,
    ' and the applications themselves.
    '
    ' `validate`, `authorize`, `authenticate` and the factor verbs are NOT here:
    ' they act on the session they were handed, which is the caller's own
    ' evidence, and making them administrative would mean an application needed a
    ' grant to let somebody log in.
    function administrative()
        return ["register_realm", "register_organization", "add_member",
                "remove_member", "grant_access", "revoke_access",
                "revoke_sessions", "register_application",
                "rotate_application_secret", "grant_admin", "revoke_admin",
                "admin_grants", "rotate_keys", "notices"]
    end function

    ' REACHABILITY IS NOT AUTHORITY (§9b). An application that can open the
    ' socket can still only do an administrative thing if its own application
    ' identity carries that grant -- so over the local transport the credential
    ' is presented WITH the operation and the grant is read before the verb runs.
    '
    ' EMBEDDED IS DIFFERENT, and the capability record says so rather than
    ' leaving it to be assumed: there the calling application IS the process, it
    ' already holds the store, and a credential it presented to itself would
    ' protect nothing. §9b states that; this is where it is true.
    '
    ' PRESENTED WITH THE OPERATION, not at connect. §9b words it "at connect",
    ' and the transport's own header says the credential is transport-INDEPENDENT:
    ' a per-connection identity is state the embedded transport has nowhere to
    ' keep, and an administrative call is rare enough to afford one verification.
    ' The security property is the one §9b asks for -- an administrative grant on
    ' an authenticated application identity -- and the mechanism is stated here
    ' rather than left to be discovered.
    function _may_administer( core, verb, arg )
        if core.transport = "embedded" then
            return nothing
        end if
        if not is_record(arg) then
            _refuse("NO_APPLICATION", "identity: '" + verb + "' is administrative, and over this transport it takes the calling application's `application` and `secret` (§9b)")
        end if
        _need(arg, ["application", "secret"], "an administrative request")
        realm_id = _text(arg, "realm")
        if realm_id = "" then
            _refuse("OPTIONS", "identity: an administrative request names the `realm` its grant is in")
        end if
        who = string(arg.application)
        cred = core.store.driver.read_credential(core.store.handle, who, "application")
        if is_nothing(cred) then
            _refuse("NO_APPLICATION", "identity: there is no application credential for '" + who + "'; it is enrolled by `register_application` and presented with every administrative call")
        end if
        ' SHORT-LIVED, AND THE DEADLINE IS ENFORCED (Draft 0.2 §8.1): an expired
        ' application credential is refused BY NAME, so a deployment that stopped
        ' rotating hears about it rather than carrying on with a credential that
        ' was meant to have been replaced.
        if not is_unknown(cred.expires) and not is_nothing(cred.expires) then
            if to_epoch(now()) >= to_epoch(cred.expires) then
                _refuse("CREDENTIAL_EXPIRED", "identity: the application credential for '" + who + "' expired at " + string(cred.expires) + "; rotate it with `rotate_application_secret`")
            end if
        end if
        got = accounts.verify_password(string(arg.secret), cred, core.baseline.cost)
        if not got.ok then
            ignored = _audit(core, "administer." + verb, who, "credential_refused", realm_id)
            _refuse("NO_APPLICATION", "identity: that application credential is not right")
        end if
        held = core.store.driver.admin_grants_for(core.store.handle, realm_id, who)
        for each g in held
            if g.operation = verb then
                return nothing
            end if
        next
        ignored = _audit(core, "administer." + verb, who, "ungranted", realm_id)
        _refuse("NO_GRANT", "identity: application '" + who + "' has no administrative grant for '" + verb + "' in realm '" + realm_id + "'; reaching the socket is not authority (§9b)")
    end function

    function _dispatch( core, verb, arg )
        ' THE GATE, ONCE, BEFORE ANY ADMINISTRATIVE VERB RUNS. Here rather than
        ' inside each of them: a verb added to `administrative()` is gated by
        ' being on the list, and one that forgot its own check cannot exist.
        if not is_nothing(find(administrative(), verb)) then
            ignored = _may_administer(core, verb, arg)
        end if
        if verb = "capabilities" then
            return capabilities(core)
        end if
        if verb = "health" then
            return health(core)
        end if
        if verb = "validate" then
            return validate(core, arg)
        end if
        if verb = "authenticate" then
            return authenticate(core, arg)
        end if
        if verb = "authorize" then
            return authorize(core, arg)
        end if
        if verb = "begin_external" then
            return begin_external(core, arg)
        end if
        if verb = "complete_external" then
            return complete_external(core, arg)
        end if
        if verb = "rotate_session" then
            return rotate_session(core, arg)
        end if
        if verb = "revoke_session" then
            return revoke_session(core, arg)
        end if
        if verb = "revoke_sessions" then
            return revoke_sessions(core, arg)
        end if
        if verb = "register_account" then
            return register_account(core, arg)
        end if
        if verb = "enroll_factor" then
            return enroll_factor(core, arg)
        end if
        if verb = "confirm_factor" then
            return confirm_factor(core, arg)
        end if
        if verb = "present_factor" then
            return present_factor(core, arg)
        end if
        if verb = "generate_recovery_codes" then
            return generate_recovery_codes(core, arg)
        end if
        if verb = "rotate_keys" then
            return rotate_keys(core)
        end if
        if verb = "notices" then
            return notices(core, arg)
        end if
        if verb = "link_identity" then
            return link_identity(core, arg)
        end if
        if verb = "unlink_identity" then
            return unlink_identity(core, arg)
        end if
        if verb = "account" then
            return account(core, arg)
        end if
        if verb = "sessions" then
            return sessions(core, arg)
        end if
        if verb = "close_account" then
            return close_account(core, arg)
        end if
        if verb = "register_application" then
            return register_application(core, arg)
        end if
        if verb = "rotate_application_secret" then
            return rotate_application_secret(core, arg)
        end if
        if verb = "grant_admin" then
            return grant_admin(core, arg)
        end if
        if verb = "revoke_admin" then
            return revoke_admin(core, arg)
        end if
        if verb = "admin_grants" then
            return admin_grants(core, arg)
        end if
        if verb = "register_organization" then
            return register_organization(core, arg)
        end if
        if verb = "read_organization" then
            return read_organization(core, arg)
        end if
        if verb = "add_member" then
            return add_member(core, arg)
        end if
        if verb = "remove_member" then
            return remove_member(core, arg)
        end if
        if verb = "members" then
            return members(core, arg)
        end if
        if verb = "grant_access" then
            return grant_access(core, arg)
        end if
        if verb = "revoke_access" then
            return revoke_access(core, arg)
        end if
        if verb = "grants" then
            return grants(core, arg)
        end if
        if verb = "register_realm" then
            return register_realm(core, arg)
        end if
        if verb = "read_realm" then
            return read_realm(core, arg)
        end if
        _refuse("NO_SUCH_VERB", "identity: this authority has no verb '" + string(verb) + "'; ask `capabilities` which it has")
    end function

    ' The verbs `perform` will dispatch, so a service can say what it serves
    ' and a test can assert the table and the capability record agree.
    function verbs()
        return ["capabilities", "health", "validate", "authenticate", "authorize",
                "begin_external", "complete_external", "rotate_session",
                "revoke_session", "revoke_sessions", "register_account",
                "enroll_factor", "confirm_factor", "present_factor",
                "generate_recovery_codes", "rotate_keys", "notices",
                "account", "sessions", "close_account",
                "link_identity", "unlink_identity",
                "register_application", "rotate_application_secret",
                "grant_admin", "revoke_admin", "admin_grants",
                "register_organization", "read_organization", "add_member",
                "remove_member", "members", "grant_access", "revoke_access",
                "grants", "register_realm", "read_realm"]
    end function

    ' What this authority can do, so a caller asks rather than assumes (§3).
    ' NEW ABILITIES ARRIVE HERE (§6 rule 6), never as a changed signature.
    function capabilities( core )
        return { interface: core.interface,
                 ' HOW THIS AUTHORITY IS PUBLISHED, not a guess: the service
                 ' tells the core at start, because the core cannot see its own
                 ' socket and a capability record that said "embedded" to a
                 ' caller across a socket would be lying about the one thing
                 ' §9b's table turns on -- whether the calling application is
                 ' itself a separately authenticated party.
                 transport: core.transport,
                 store: core.store.kind,
                 operations: ["authenticate", "validate", "authorize"],
                 issues_tokens: false,
                 delegates: false,
                 replicates: false,
                 synchronizes: false,
                 ' §9b asks for an application credential whenever the authority
                 ' is a service, and since increment 4 step 2 there is one. TRUE
                 ' EXACTLY WHERE IT IS REQUIRED: over a socket an administrative
                 ' verb takes the calling application's credential and its grant;
                 ' embedded, the calling application IS the process and a
                 ' credential it presented to itself would protect nothing.
                 application_credential: core.transport != "embedded",
                 strengths: core.strengths,
                 ' WHICH FACTORS, asked rather than assumed (§3). WebAuthn is
                 ' absent and says so by not being here: §13 makes it a CBOR
                 ' decoder's increment and not a tier of this one.
                 factors: ["totp", "recovery"],
                 ' SCOPED ACCESS, from the authority's own tables (increment 4):
                 ' an organization, a membership and a grant per operation. A
                 ' configured `decide` may narrow that and never widen it.
                 scoped_access: true,
                 ' WHETHER A FACTOR'S SECRET IS ENCRYPTED AT REST, and under
                 ' which provider. Asked rather than assumed, because §5 makes
                 ' it a requirement and a deployment has to be able to CHECK
                 ' that its authority has a key rather than trust that it does.
                 secrets_encrypted: not is_nothing(core.keys),
                 key_provider: _key_provider(core),
                 key_protection: _key_protection(core),
                 providers: keys(core.providers) }
    end function

    function health( core )
        h = core.store.driver.health(core.store.handle)
        return { ok: h.ok, reason: h.reason, store: core.store.kind }
    end function

    ' ---- realms, which are administrative ----------------------------------
    function register_realm( core, r )
        _need(r, ["id", "kind"], "realm")
        row = { id: r.id, kind: r.kind,
                methods: _opt_array(r, "methods"),
                idle_seconds: _opt_number(r, "idle_seconds", core.session.idle_seconds),
                absolute_seconds: _opt_number(r, "absolute_seconds", core.session.absolute_seconds),
                returns: _opt_array(r, "returns"),
                created: now() }
        if row.idle_seconds <= 0 then
            _refuse("POLICY", "identity: a realm's idle_seconds must be above zero")
        end if
        if row.absolute_seconds < row.idle_seconds then
            _refuse("POLICY", "identity: a realm's absolute_seconds (" + string(row.absolute_seconds) + ") cannot be below its idle_seconds (" + string(row.idle_seconds) + ")")
        end if
        ignored = core.store.driver.put_realm(core.store.handle, row)
        return r.id
    end function

    function read_realm( core, id )
        return core.store.driver.read_realm(core.store.handle, id)
    end function

    ' ---- validate: the hot path --------------------------------------------
    ' Answers a record or `nothing`. NEVER A GUESS and never a reason: an
    ' unknown, expired or revoked session are one answer to a caller, because
    ' telling them apart tells an attacker which ids exist (§9b's table).
    function validate( core, session_id )
        if not is_string(session_id) then
            return nothing
        end if
        if session_id = "" then
            return nothing
        end if
        s = core.store.driver.read_session(core.store.handle, session_id)
        if is_nothing(s) then
            return nothing
        end if
        if not is_nothing(s.revoked_at) then
            return nothing
        end if
        at = now()
        if to_epoch(at) >= to_epoch(s.absolute_deadline) then
            return nothing
        end if
        if to_epoch(at) >= to_epoch(s.idle_deadline) then
            return nothing
        end if
        ' Still good, so the idle deadline moves -- and the NEW deadline is
        ' computed here, from this authority's clock and the realm's policy.
        realm = core.store.driver.read_realm(core.store.handle, s.realm)
        idle = 1800
        if not is_nothing(realm) then
            idle = realm.idle_seconds
        end if
        ' NOT CLAMPED TO THE ABSOLUTE DEADLINE, deliberately. The absolute one
        ' is checked above, before this, so it already governs; clamping would
        ' add nothing but would make the two deadlines indistinguishable from
        ' outside, and tests/run_identity.sh's lifecycle tier has to be able to
        ' tell which of them ended a session.
        moved = from_epoch(to_epoch(at) + idle)
        touched = core.store.driver.touch_session(core.store.handle, session_id, at, moved)
        return { principal: s.principal, realm: s.realm, strength: s.strength,
                 idle_deadline: moved, absolute_deadline: s.absolute_deadline,
                 created: s.created, device: s.device,
                 ' WHEN A FACTOR WAS LAST PROVED ON THIS LOGIN, or absent. An
                 ' application reads it to know whether it must ask for a factor
                 ' again before a privileged step; this authority reads it
                 ' before letting a factor be replaced (§12).
                 factor_at: s.factor_at,
                 ' AND WHETHER THIS SESSION MAY DO ANYTHING BUT FINISH
                 ' RECOVERING (Matthew, 2026-12-29). A recovery code is a
                 ' bypass of the second factor, so accepting one cannot be the
                 ' same thing as having passed it: the session may complete
                 ' recovery -- enroll a factor, confirm it, take a new set of
                 ' codes -- and `authorize` denies it everything else until a
                 ' factor is proved. An application must route a restricted
                 ' session to its recovery page rather than to the site.
                 restricted: _restricted(s.strength) }
    end function

    ' ---- authenticate ------------------------------------------------------
    ' 1.1's methods: `external`, which takes a CLAIM REFERENCE and never a
    ' claim (§9b). `password` and the factors are increment 3's.
    function authenticate( core, q )
        _need(q, ["realm", "method"], "request")
        realm = core.store.driver.read_realm(core.store.handle, q.realm)
        if is_nothing(realm) then
            _refuse("NO_REALM", "identity: there is no realm '" + string(q.realm) + "' at this authority")
        end if
        if not _method_allowed(realm, q.method) then
            _refuse("METHOD", "identity: realm '" + realm.id + "' does not allow the method '" + string(q.method) + "'; it allows " + join(realm.methods, ", "))
        end if
        if q.method = "external" then
            return _authenticate_external(core, q, realm)
        end if
        if q.method = "password" then
            return _authenticate_password(core, q, realm)
        end if
        _refuse("METHOD", "identity: this authority does not implement the method '" + string(q.method) + "'; it implements " + join(realm.methods, ", "))
    end function

    ' ---- authenticate, password (§12 increment 3) ---------------------------
    ' THE ASYMMETRY WITH `external` IS DELIBERATE, and it is the whole of §11's
    ' uniformity requirement. An external authentication that fails is a replay
    ' or a forgery -- a programming error on the caller's part -- and is
    ' REFUSED by name. A password that fails is an ANSWER, given to a person
    ' who may simply have mistyped, and every way it can fail returns the SAME
    ' value: `accounts.denied()`, built in one place so two branches cannot
    ' drift into telling an attacker which accounts exist. A missing FIELD is
    ' still refused, because that is the caller's mistake and not an answer.
    function _authenticate_password( core, q, realm )
        _need(q, ["account", "secret"], "password authentication")
        p = core.accounts
        at = now()
        seconds = to_epoch(at)
        account = accounts.normalize_account(q.account)
        source = _text(q, "source")
        since = from_epoch(seconds - p.attempt_window)

        ' TWO CEILINGS, asked separately, because one of them alone is a denial
        ' of service: keyed on the account, anybody who knows an address can
        ' lock its owner out; keyed on the source, one office address locks out
        ' colleagues. A throttled attempt is NOT recorded -- counting it would
        ' let a locked-out account extend its own window forever.
        tried = core.store.driver.attempts_by_account(core.store.handle, realm.id, account, "password", since)
        verdict = accounts.rate_verdict(tried, seconds, p.attempt_ceiling, p.attempt_window)
        if verdict.allowed and source != "" then
            from_there = core.store.driver.attempts_by_source(core.store.handle, realm.id, source, since)
            verdict = accounts.rate_verdict(from_there, seconds, p.source_ceiling, p.attempt_window)
        end if
        if not verdict.allowed then
            ignored = _audit(core, "authenticate.password", account, "throttled", realm.id)
            return accounts.throttled(verdict.retry_after)
        end if

        ' A LOCAL ACCOUNT IS A LINKED IDENTITY whose issuer is this authority.
        ' Not a new table: `linked_identity` is already unique on
        ' (realm, issuer, subject) (§5), which is the very constraint that has
        ' to hold here -- two principals for one account name is the same
        ' defect as two for one Google account.
        principal = core.store.driver.find_linked_identity(core.store.handle, realm.id, local_issuer(), account)
        credential = nothing
        if not is_nothing(principal) then
            credential = core.store.driver.read_credential(core.store.handle, principal, "password")
        end if
        if is_nothing(credential) then
            ' SPEND THE TIME ANYWAY. Returning here without hashing makes an
            ' unknown account measurably faster to refuse than a known one, and
            ' a uniform answer that takes a different length of time is not
            ' uniform. The result is thrown away on purpose.
            credential = _decoy(core)
        end if
        got = accounts.verify_password(q.secret, credential, core.baseline.cost)
        if not got.ok then
            ignored = _record_attempt(core, realm.id, account, "password", source, at, false)
            ignored = _audit(core, "authenticate.password", account, "denied", realm.id)
            return accounts.denied()
        end if
        if is_nothing(principal) then
            ' The decoy matched, which cannot happen for a password a person
            ' typed and would be a catastrophe if it were ever answered `ok`.
            ignored = _record_attempt(core, realm.id, account, "password", source, at, false)
            return accounts.denied()
        end if

        ignored = _record_attempt(core, realm.id, account, "password", source, at, true)
        ' §15's automatic rehash, after a SUCCESSFUL verification and never
        ' after a failure: the password is in hand exactly here, and rehashing
        ' on failure would let an attacker time the difference.
        if got.rehash then
            made = accounts.new_verifier(q.secret)
            ignored = core.store.driver.rehash_credential(core.store.handle,
                { principal: principal, kind: "password", verifier: made.verifier,
                  version: made.version, cost: made.cost, last_used: at })
        else
            ignored = core.store.driver.touch_credential(core.store.handle, principal, "password", at)
        end if
        session = _new_session(core, realm, principal, "password", _text(q, "device"))
        ignored = _audit(core, "authenticate.password", principal, "ok", realm.id)
        return { ok: true, session: session.id, principal: principal,
                 realm: realm.id, strength: "password",
                 idle_deadline: session.idle_deadline,
                 absolute_deadline: session.absolute_deadline }
    end function

    ' ---- registration --------------------------------------------------------
    ' Administrative in the §9b sense -- it creates a principal -- and refused
    ' rather than denied, because a caller registering an account is the
    ' application itself and not somebody guessing. The ONE thing it must not
    ' leak is whether an account already exists, so a taken account is refused
    ' with the same words whatever the reason, and the suite holds them to it.
    function register_account( core, q )
        _need(q, ["realm", "account", "secret"], "registration")
        realm = core.store.driver.read_realm(core.store.handle, q.realm)
        if is_nothing(realm) then
            _refuse("NO_REALM", "identity: there is no realm '" + string(q.realm) + "' at this authority")
        end if
        if not _method_allowed(realm, "password") then
            _refuse("METHOD", "identity: realm '" + realm.id + "' does not allow local accounts; it allows " + join(realm.methods, ", "))
        end if
        account = accounts.normalize_account(q.account)
        problem = accounts.password_problem(q.secret, core.accounts)
        if problem != "" then
            _refuse("PASSWORD", "identity: " + problem)
        end if
        found = core.store.driver.find_linked_identity(core.store.handle, realm.id, local_issuer(), account)
        if not is_nothing(found) then
            _refuse("ACCOUNT_TAKEN", "identity: that account cannot be registered in realm '" + realm.id + "'")
        end if
        at = now()
        id = new_id()
        ignored = core.store.driver.put_principal(core.store.handle,
            { id: id, realm: realm.id, kind: "user", state: "active", created: at })
        ignored = core.store.driver.link_identity(core.store.handle,
            { realm: realm.id, issuer: local_issuer(), subject: account,
              principal: id, namespace: "local", linked_at: at })
        made = accounts.new_verifier(q.secret)
        ignored = core.store.driver.put_credential(core.store.handle,
            { principal: id, kind: "password", verifier: made.verifier,
              version: made.version, cost: made.cost, created: at,
              last_counter: 0 })
        ignored = _audit(core, "register_account", id, "ok", realm.id)
        return { ok: true, principal: id, realm: realm.id, account: account }
    end function

    ' The verifier an unknown account is answered against. A function of its
    ' own so the suite's `uniform` tier can cut exactly this out of a copy and
    ' show that the timing band is its doing (tests/run_identity.sh).
    function _decoy( core )
        return { verifier: core.baseline.decoy, version: interface_version(),
                 cost: core.baseline.cost }
    end function

    ' The issuer a local account is linked under. A function rather than a
    ' literal in four places, since the value is what makes a local account and
    ' an external one tell apart in one table.
    function local_issuer()
        return "local"
    end function

    ' THE METHOD IS PART OF THE KEY, because a password ceiling and a factor
    ' ceiling are different numbers over different work and a shared row would
    ' make either able to lock the other out.
    function _record_attempt( core, realm, account, method, source, at, ok )
        return core.store.driver.record_attempt(core.store.handle,
            { id: new_id(), realm: realm, account: account, method: method,
              source: source, at: at, ok: ok })
    end function

    ' AND NEVER A SECRET (§5): what is written is who, what, about whom and how
    ' it went. `detail` carries the realm, which is not one.
    function _audit( core, action, subject, outcome, detail )
        return core.store.driver.append_audit(core.store.handle,
            { actor: subject, action: action, subject: subject,
              outcome: outcome, at: now(), detail: detail })
    end function

    ' ---- the second factor (§2.4, §12 increment 3 step 2) --------------------
    ' ENROLLMENT IS TWO CALLS, and that is a security property rather than a
    ' preference about flows: `enroll_factor` hands out a secret, and
    ' `confirm_factor` takes a code made with it before the factor is live. A
    ' factor that became live the moment it was handed out would lock a person
    ' out of their own account every time they failed to finish -- a mistyped
    ' secret, a closed tab, a phone that could not scan -- and the only way back
    ' would be the recovery path the factor exists to protect.
    '
    ' The pending secret is a credential of its own KIND, so an enrollment in
    ' flight never touches a live factor: somebody holding a stolen session
    ' cannot disable the factor by starting an enrollment, and a person who has
    ' one and wants another keeps the old one until the new one is proved.
    function enroll_factor( core, q )
        _need(q, ["session", "method"], "enrollment")
        _factor_method(q)
        held = _factor_session(core, q.session, "enroll a factor")
        ' REPLACING A FACTOR NEEDS PROOF OF THE ONE BEING REPLACED (§12, settled
        ' by Matthew 2026-12-29). Checked here as well as at confirmation so the
        ' answer comes before the person has set anything up in their app.
        if not is_nothing(core.store.driver.read_credential(core.store.handle, held.principal, _factor_kind())) then
            _may_change_factor(core, held, "replace the factor already enrolled")
        end if
        ' THE LABEL IS THE REALM AND THE ACCOUNT, because that is what a person
        ' reads in their authenticator app beside five other entries. A
        ' principal identifier there would be correct and useless.
        made = accounts.new_totp(held.realm, held.account, core.accounts)
        ' SEALED BEFORE IT REACHES STORAGE, pending as well as live: a secret
        ' somebody abandoned half way through an enrollment is as much a secret
        ' as one they finished with, and a database backup carries both.
        sealed = _seal(core, held.principal, _pending_kind(), made.secret)
        gone = core.store.driver.delete_credential(core.store.handle, held.principal, _pending_kind())
        ignored = core.store.driver.put_credential(core.store.handle,
            { principal: held.principal, kind: _pending_kind(),
              verifier: sealed.verifier, version: interface_version(),
              cost: "", created: held.at, last_counter: 0,
              key_version: sealed.key_version })
        ignored = _audit(core, "enroll_factor", held.principal, "pending", held.realm)
        ' THE SECRET CROSSES THIS BOUNDARY EXACTLY ONCE, here, because the
        ' person has to be able to put it into their app -- and never again:
        ' there is no verb that reads an enrolled factor's secret back.
        return { ok: true, method: "totp", pending: true,
                 secret: made.secret, uri: made.uri, digits: made.digits,
                 period: made.period, algorithm: made.algorithm }
    end function

    ' The code that proves the app holds the secret. The matched counter is
    ' stored WITH the factor, so the code that confirmed an enrollment cannot
    ' afterwards be presented -- which is the replay rule applying to its own
    ' first use rather than starting a step late.
    function confirm_factor( core, q )
        _need(q, ["session", "method", "code"], "confirmation")
        _factor_method(q)
        held = _factor_session(core, q.session, "confirm a factor")
        ' THE GATE FIRST, before anything is read about this principal: a caller
        ' without proof of the existing factor is told that, rather than told
        ' whether an enrollment happens to be in flight.
        if not is_nothing(core.store.driver.read_credential(core.store.handle, held.principal, _factor_kind())) then
            _may_change_factor(core, held, "replace the factor already enrolled")
        end if
        pending = core.store.driver.read_credential(core.store.handle, held.principal, _pending_kind())
        if is_nothing(pending) then
            _refuse("NO_ENROLLMENT", "identity: no factor enrollment is in flight for this principal; call enroll_factor first")
        end if
        ' COUNTED AGAINST THE SAME CEILING as a presentation: an enrollment is
        ' not a quieter place to guess six digits in.
        verdict = _factor_rate(core, held, _text(q, "source"), "totp", core.accounts.factor_ceiling)
        if not verdict.allowed then
            ignored = _audit(core, "confirm_factor", held.principal, "throttled", held.realm)
            return accounts.throttled(verdict.retry_after)
        end if
        secret = _unseal(core, held.principal, _pending_kind(), pending)
        got = accounts.check_code(secret, q.code, 0, to_epoch(held.at), core.accounts)
        if not got.ok then
            ignored = _record_attempt(core, held.realm, held.account, "totp", _text(q, "source"), held.at, false)
            ignored = _audit(core, "confirm_factor", held.principal, "denied", held.realm)
            return accounts.bad_code()
        end if
        ' REPLACED IN ONE STATEMENT where a factor is already there, and
        ' inserted where none is: whatever was there, what is there afterwards
        ' is the secret just proved, at the counter that proved it. Deleting and
        ' then inserting would be two writes with a window between them, and a
        ' storage failure in that window would take somebody's second factor
        ' away while telling them it had been replaced.
        ' RE-SEALED FOR THE ROW IT IS MOVING TO. The sealed bytes are bound to
        ' the principal AND the kind they belong under, so the pending row's
        ' secret cannot simply be copied into the live row -- which is the
        ' binding doing its job rather than getting in the way.
        moved = _seal(core, held.principal, _factor_kind(), secret)
        row = { principal: held.principal, kind: _factor_kind(),
                verifier: moved.verifier, version: interface_version(),
                cost: "", created: held.at, last_counter: got.counter,
                key_version: moved.key_version }
        swapped = core.store.driver.replace_credential(core.store.handle, row)
        if swapped != 1 then
            ignored = core.store.driver.put_credential(core.store.handle, row)
        end if
        gone = core.store.driver.delete_credential(core.store.handle, held.principal, _pending_kind())
        ignored = _record_attempt(core, held.realm, held.account, "totp", _text(q, "source"), held.at, true)
        ' AND THE RESTRICTION LIFTS HERE. Confirming is what completing recovery
        ' MEANS: the code just checked is a presentation of the new factor, so
        ' this is the normal authentication requirement being restored rather
        ' than waived. §10 rotates the identifier after any privilege change and
        ' lifting a restriction is one, so the answer carries the session to use
        ' next -- the same one when nothing was restricted, a new one when it
        ' was, which is why `session` is always in the answer.
        onward = q.session
        if _restricted(held.strength) then
            onward = _rotate_to(core, q.session, held, "totp", held.at).id
        end if
        ignored = _audit(core, "confirm_factor", held.principal, "ok", held.realm)
        return { ok: true, method: "totp", enrolled: true, pending: false,
                 session: onward, restricted: false }
    end function

    ' THE PRESENTATION, and §12's control is the write at the end of it: two
    ' concurrent presentations of the same code, one of which must lose.
    '
    ' A code that is simply wrong is an ANSWER; a code that was already spent is
    ' REFUSED by name (§3's table), because a correct code presented twice is a
    ' replay and the application has something to do about it. Both of those are
    ' decided from the counter `accounts` answers -- and the second is decided
    ' AGAIN by the store, since between this process reading `last_counter` and
    ' writing it another process may have spent the same code.
    function present_factor( core, q )
        _need(q, ["session", "method", "code"], "factor presentation")
        held = _factor_session(core, q.session, "present a factor")
        if q.method = "recovery" then
            return _present_recovery(core, held, q)
        end if
        _factor_method(q)
        cred = core.store.driver.read_credential(core.store.handle, held.principal, _factor_kind())
        if is_nothing(cred) then
            _refuse("NO_FACTOR", "identity: this principal has no 'totp' factor; enroll_factor and confirm_factor come first")
        end if
        source = _text(q, "source")
        ' A SIX-DIGIT CODE IS GUESSABLE WITHOUT THIS. `otp` names a missing
        ' lockout as one of the three defects it exists to prevent, and this is
        ' where the lockout is: the window and the source ceiling are the
        ' password path's, the per-account ceiling is the factor's own, because
        ' five wrong codes mean something that ten wrong passwords do not.
        verdict = _factor_rate(core, held, source, "totp", core.accounts.factor_ceiling)
        if not verdict.allowed then
            ignored = _audit(core, "present_factor", held.principal, "throttled", held.realm)
            return accounts.throttled(verdict.retry_after)
        end if
        last = 0
        if is_number(cred.last_counter) then
            last = cred.last_counter
        end if
        secret = _unseal(core, held.principal, _factor_kind(), cred)
        got = accounts.check_code(secret, q.code, last, to_epoch(held.at), core.accounts)
        if got.code = "replayed" then
            ignored = _record_attempt(core, held.realm, held.account, "totp", source, held.at, false)
            ignored = _audit(core, "present_factor", held.principal, "replayed", held.realm)
            _refuse("REPLAYED", "identity: that code has already been used; wait for the next one")
        end if
        if not got.ok then
            ignored = _record_attempt(core, held.realm, held.account, "totp", source, held.at, false)
            ignored = _audit(core, "present_factor", held.principal, "denied", held.realm)
            return accounts.bad_code()
        end if
        ' THE WRITE THAT DECIDES IT, and the row count is the decision: the
        ' store advances the counter only while it is still behind this one, so
        ' of two presentations of one code exactly one is answered `ok`. Reading
        ' and then writing would leave a window between them that the second
        ' process fits through -- which is a defect no single-process test can
        ' see, and is what the suite's `replay` tier exists to measure.
        won = core.store.driver.advance_counter(core.store.handle, held.principal,
                                                _factor_kind(), got.counter, held.at)
        if won != 1 then
            ignored = _record_attempt(core, held.realm, held.account, "totp", source, held.at, false)
            ignored = _audit(core, "present_factor", held.principal, "replayed", held.realm)
            _refuse("REPLAYED", "identity: that code was presented twice at once and this is the presentation that lost; wait for the next one")
        end if
        ignored = _record_attempt(core, held.realm, held.account, "totp", source, held.at, true)
        ' §10's rule, which a second factor is exactly a case of: the identifier
        ' rotates after any privilege change. The caller replaces its cookie
        ' here as it does after a login, and a copy of the pre-factor identifier
        ' taken off a network is worth nothing.
        fresh = _rotate_to(core, q.session, held, "totp", held.at)
        ignored = _audit(core, "present_factor", held.principal, "ok", held.realm)
        return { ok: true, session: fresh.id, principal: held.principal,
                 realm: held.realm, strength: "totp",
                 idle_deadline: fresh.idle_deadline,
                 absolute_deadline: fresh.absolute_deadline }
    end function

    ' 1.1's factor is TOTP (§2.4; WebAuthn is §13 and needs a CBOR decoder that
    ' does not exist anywhere in this tree). Refused by NAME so a caller built
    ' against a later interface hears which factor it asked for.
    function _factor_method( q )
        if q.method != "totp" then
            _refuse("METHOD", "identity: this authority's factor is 'totp', and this asked for '" + string(q.method) + "'; ask `capabilities` which factors it has")
        end if
        return nothing
    end function

    ' FRESH PROOF OF THE EXISTING FACTOR, OR RECOVERY COMPLETED -- and a
    ' recently authenticated session is explicitly NOT enough (Matthew,
    ' 2026-12-29). The whole threat a second factor answers is somebody who has
    ' the password, and "recently authenticated" is exactly what having the
    ' password buys: a thief who could replace the factor with one of their own
    ' would have walked around it rather than through it.
    '
    ' The two ways are the two §12 names. `factor_at` is stamped on the session
    ' when a factor is presented and carried through rotation, so the question
    ' is asked of a FACT about this login rather than of the session's strength,
    ' which says only what the strongest thing was and not how long ago.
    function _may_change_factor( core, held, what )
        if is_nothing(held.factor_at) or is_unknown(held.factor_at) then
            _refuse("NEEDS_FACTOR_PROOF", "identity: to " + what + ", present the factor that is already enrolled, or complete recovery; a recently authenticated session is not enough, since a password is what a second factor exists to be more than")
        end if
        if not accounts.recently_authenticated(to_epoch(held.factor_at), to_epoch(held.at), core.accounts) then
            _refuse("NEEDS_FACTOR_PROOF", "identity: the factor on this session was last proved more than " + string(core.accounts.recent_authentication) + " seconds ago; present it again to " + what)
        end if
        return nothing
    end function

    ' THE RESTRICTION, DERIVED AND NOT STORED. A session carries strength
    ' `recovery` only from a recovery presentation, and only a proof of the
    ' factor moves it off -- so the fact lives on the session where §10 puts it
    ' (what was done at this login) and the POLICY reading of that fact lives
    ' here, in one place, rather than as a second column that could disagree
    ' with the first.
    function _restricted( strength )
        return strength = "recovery"
    end function

    function _key_provider( core )
        if is_nothing(core.keys) then
            return nothing
        end if
        return core.keys.kind
    end function

    function _factor_kind()
        return "totp"
    end function

    ' A pending enrollment is a kind of its own rather than a state column, so
    ' the live factor and the one being set up cannot be the same row.
    function _pending_kind()
        return "totp_pending"
    end function

    ' The session a factor call acts on, with the refusals every factor call
    ' shares made in ONE place: an unknown, expired or revoked session, and a
    ' login too old to count as recent (§3's table). REFUSED rather than denied,
    ' because a caller presenting a factor already has a session in hand -- a
    ' failure here is a stale cookie or its own error, and telling that apart
    ' from a wrong code is what lets an application send the person back to the
    ' login page instead of asking for the code again.
    function _factor_session( core, session_id, what )
        s = validate(core, session_id)
        if is_nothing(s) then
            _refuse("NO_SESSION", "identity: that session is unknown, expired or revoked, so there is nothing to " + what + " for")
        end if
        at = now()
        if not accounts.recently_authenticated(to_epoch(s.created), to_epoch(at), core.accounts) then
            _refuse("NOT_RECENT", "identity: this login is more than " + string(core.accounts.recent_authentication) + " seconds old; authenticate again to " + what)
        end if
        ' The account NAME, for the app's label and for the rate-limit key, so a
        ' factor's attempts are counted beside the password attempts for the
        ' same person rather than under an identifier nothing else uses.
        account = core.store.driver.linked_account(core.store.handle, s.realm,
                                                   local_issuer(), s.principal)
        if is_nothing(account) then
            account = s.principal
        end if
        return { principal: s.principal, realm: s.realm, strength: s.strength,
                 created: s.created, absolute_deadline: s.absolute_deadline,
                 factor_at: s.factor_at, device: s.device,
                 account: account, at: at }
    end function

    function _factor_rate( core, held, source, method, ceiling )
        p = core.accounts
        seconds = to_epoch(held.at)
        since = from_epoch(seconds - p.attempt_window)
        tried = core.store.driver.attempts_by_account(core.store.handle, held.realm,
                                                      held.account, method, since)
        verdict = accounts.rate_verdict(tried, seconds, ceiling, p.attempt_window)
        if verdict.allowed and source != "" then
            from_there = core.store.driver.attempts_by_source(core.store.handle, held.realm, source, since)
            verdict = accounts.rate_verdict(from_there, seconds, p.source_ceiling, p.attempt_window)
        end if
        return verdict
    end function

    ' ---- recovery codes (§12 increment 3 step 3) ----------------------------
    ' TEN CODES, SHOWN ONCE, and the only time they exist in the clear is in
    ' this answer. Each is hashed on its own with the same treatment a password
    ' gets, because a stolen recovery list bypasses the whole factor; what is
    ' stored is ten verifiers and never the codes.
    '
    ' REGENERATION INVALIDATES THE PREVIOUS SET (Matthew, 2026-12-29), so a list
    ' written down last year cannot be used beside the list written down today.
    ' And generating a set when a factor is already enrolled is a FACTOR CHANGE:
    ' somebody holding a stolen session who could mint a new list would have
    ' minted a bypass of the factor, so it needs the same fresh proof replacing
    ' the factor does.
    function generate_recovery_codes( core, q )
        _need(q, ["session"], "recovery codes")
        held = _factor_session(core, q.session, "generate recovery codes")
        unspent = core.store.driver.unspent_recovery_codes(core.store.handle,
                                                           held.realm, held.principal)
        factor = core.store.driver.read_credential(core.store.handle, held.principal, _factor_kind())
        ' ASKED FOR EVERY SET, including the first. Gating only a REPLACEMENT
        ' left a first set ungated -- and the fixture's check that a first set
        ' takes the password passed while the password was being ignored, which
        ' is a green check measuring nothing. `_may_regenerate` decides; there is
        ' no path around it.
        _may_regenerate(core, held, factor, q)
        gone = core.store.driver.clear_recovery_codes(core.store.handle,
                                                      held.realm, held.principal)
        codes = accounts.new_recovery_codes(core.accounts)
        for each code in codes
            made = accounts.new_verifier(accounts.normalize_code(code))
            ignored = core.store.driver.put_recovery_code(core.store.handle,
                { id: new_id(), realm: held.realm, principal: held.principal,
                  verifier: made.verifier, version: made.version,
                  cost: made.cost, created: held.at })
        next
        ignored = _audit(core, "generate_recovery_codes", held.principal, "ok", held.realm)
        return { ok: true, codes: codes, count: len(codes), replaced: gone }
    end function

    ' A recovery code presented where a factor's code would be. The SAME verb,
    ' because §3's table takes a method and a code and this is one of them -- an
    ' application asking for a second factor asks once and lets the person
    ' answer either way.
    function _present_recovery( core, held, q )
        source = _text(q, "source")
        p = core.accounts
        verdict = _factor_rate(core, held, source, "recovery", p.recovery_ceiling)
        if not verdict.allowed then
            ignored = _audit(core, "present_factor.recovery", held.principal, "throttled", held.realm)
            return accounts.throttled(verdict.retry_after)
        end if
        unspent = core.store.driver.unspent_recovery_codes(core.store.handle,
                                                           held.realm, held.principal)
        if len(unspent) = 0 then
            _refuse("NO_RECOVERY_CODES", "identity: this principal has no unspent recovery codes; generate_recovery_codes comes first, and a person with none and no factor has to be helped by an operator")
        end if
        typed = accounts.normalize_code(q.code)
        matched = nothing
        ' EVERY VERIFIER IS TRIED, and the loop is not cut short on a hit: which
        ' of the ten matched is nothing a caller needs to learn from how long
        ' the answer took. Ten verifications is the cost, which is bounded and
        ' is why there are ten codes rather than a hundred.
        for each row in unspent
            got = accounts.verify_password(typed, row, core.baseline.cost)
            if got.ok then
                matched = row
            end if
        next
        if is_nothing(matched) then
            ignored = _record_attempt(core, held.realm, held.account, "recovery", source, held.at, false)
            ignored = _audit(core, "present_factor.recovery", held.principal, "denied", held.realm)
            return accounts.bad_code()
        end if
        ' THE ATOMIC CONSUME, and the same control the TOTP counter gets: of two
        ' processes presenting one code exactly one spends it, because
        ' `consumed_at is null` is in the WHERE and the row count is the
        ' decision. Read, compare, write would let both of them in.
        won = core.store.driver.consume_recovery_code(core.store.handle, matched.id, held.at)
        if won != 1 then
            ignored = _record_attempt(core, held.realm, held.account, "recovery", source, held.at, false)
            ignored = _audit(core, "present_factor.recovery", held.principal, "replayed", held.realm)
            _refuse("REPLAYED", "identity: that recovery code has already been used; each one is good once")
        end if
        ignored = _record_attempt(core, held.realm, held.account, "recovery", source, held.at, true)
        ' NOTIFY AND REVOKE (Matthew, 2026-12-29). Recovery is the path somebody
        ' takes when they have lost the factor -- and it is the path an attacker
        ' takes when they have taken it, which is why every other session goes:
        ' if this was not the account's owner, the owner hears about it and the
        ' attacker's other sessions do not survive it; if it was, they sign in
        ' again, which is a small price beside the alternative.
        gone = core.store.driver.revoke_principal_sessions(core.store.handle,
                                                           held.realm, held.principal, held.at)
        left = len(unspent) - 1
        detail = "recovery codes left: " + string(left)
        ignored = core.store.driver.append_notice(core.store.handle,
            { realm: held.realm, principal: held.principal,
              kind: "recovery_code_used", at: held.at, detail: detail })
        ' THE SESSION THAT RECOVERED IS ROTATED, not revoked with the rest: a
        ' person who has just proved possession of a recovery code is the one
        ' who needs to go and replace their factor, and revoking them too would
        ' leave the only way forward blocked by the step that was meant to open
        ' it. The identifier is new, as it is after any privilege change (§10).
        fresh = _rotate_to(core, q.session, held, "recovery", held.at)
        ignored = _audit(core, "present_factor.recovery", held.principal, "ok", held.realm)
        ' THE NOTICE IS HANDED BACK as well as recorded, because this authority
        ' has no mailer and §5 gives it none: it knows a code was used, and only
        ' the application knows the address to tell about it.
        return { ok: true, session: fresh.id, principal: held.principal,
                 realm: held.realm, strength: "recovery",
                 idle_deadline: fresh.idle_deadline,
                 absolute_deadline: fresh.absolute_deadline,
                 remaining: left, sessions_revoked: gone,
                 notify: { kind: "recovery_code_used", realm: held.realm,
                           principal: held.principal, at: held.at,
                           remaining: left, detail: detail } }
    end function

    ' What this authority recorded about a principal, for an application to
    ' deliver and for an operator to read. Administrative: it is about somebody
    ' else, so it is granted as administrative verbs are (§9b).
    function notices( core, q )
        _need(q, ["realm", "principal"], "request")
        return core.store.driver.notices_for(core.store.handle, q.realm, q.principal)
    end function

    ' ---- keys at rest (§5, Matthew's ruling of 2026-12-29) ------------------
    ' ROTATION IS TWO HALVES and only one of them is the provider's: it mints a
    ' new current version, and this re-seals everything the old one protects,
    ' because only the authority can reach both a key and a credential. An old
    ' key is KEPT -- it is what a secret sealed under it still needs -- and a
    ' deployment decides when nothing needs it any more.
    '
    ' A SECRET THAT WILL NOT OPEN STOPS THE ROTATION rather than being skipped
    ' or re-enrolled: skipping it would leave a row pointing at a key the
    ' operator is about to believe is finished with.
    function rotate_keys( core )
        p = _keys(core)
        version = p.driver.rotate(p.handle)
        key = p.driver.current(p.handle)
        rows = core.store.driver.sealed_credentials(core.store.handle, version)
        done = 0
        for each row in rows
            secret = _unseal(core, row.principal, row.kind,
                             { verifier: row.verifier })
            made = accounts.seal_secret(secret, key.key, key.version,
                                        accounts.seal_context(row.principal, row.kind))
            ignored = core.store.driver.reseal_credential(core.store.handle,
                row.principal, row.kind, made.sealed, key.version)
            done = done + 1
        next
        ignored = _audit(core, "rotate_keys", "", "ok", string(version))
        return { ok: true, version: version, resealed: done,
                 versions: p.driver.versions(p.handle) }
    end function

    ' The key provider, or a refusal naming what is missing. A FACTOR CANNOT
    ' EXIST UNSEALED (§5, settled 2026-12-29), so every verb that reads or
    ' writes one asks this first and an authority without a provider refuses by
    ' name rather than storing a secret in the clear.
    function _keys( core )
        if is_nothing(core.keys) then
            _refuse("NO_KEYS", "identity: this authority has no key provider, and a factor's secret is sealed before it reaches storage; configure `keys` (see identity_keys_local.open) -- a secret stored in the clear is not an option this authority offers")
        end if
        return core.keys
    end function

    ' WHICH MECHANISM PROTECTS THE KEY FILE on this platform -- `mode` on
    ' POSIX, `dacl` on Windows. Reported so a deployment can see which of the
    ' two it is relying on rather than assume the one it knows.
    ' REGENERATING THE WHOLE SET NEEDS THE FACTOR ITSELF -- a confirmation or a
    ' presentation, and NOT a recovery code (Matthew, 2026-12-29). The
    ' asymmetry with replacing a factor is the point of both rules: recovery
    ' exists so that a lost factor CAN be replaced, so a recovery proof is good
    ' for exactly that -- but minting ten fresh bypasses out of the one just
    ' spent is not recovering. It is an attacker with a single stolen code
    ' turning it into a permanent way in, and locking the owner out of their own
    ' account on the way past.
    '
    ' WHERE NO FACTOR IS ENROLLED there is nothing to prove and nothing being
    ' bypassed -- the codes are not a way around a factor, the password is the
    ' only gate either way -- so a recent login governs, as it does for a first
    ' set. That is the one case the stricter rule would make impossible rather
    ' than merely strict: a deployment with codes and no factor could otherwise
    ' never replace a set again.
    function _may_regenerate( core, held, factor, q )
        ' A RESTRICTED SESSION IS INELIGIBLE EITHER WAY (Matthew, 2026-12-30),
        ' factor or no factor: a session that presented a recovery code may
        ' finish recovering and nothing else, and minting a fresh set is not
        ' finishing.
        if _restricted(held.strength) then
            _refuse("NEEDS_FACTOR_PROOF", "identity: a recovery code is not proof enough to replace the whole recovery set; confirm or present the factor first, so that one stolen code cannot be turned into ten")
        end if
        if not is_nothing(factor) then
            _may_change_factor(core, held, "generate new recovery codes")
            return nothing
        end if
        ' WITH NO FACTOR ENROLLED there is no factor to prove -- and a recent
        ' session is NOT enough (Matthew, 2026-12-30). The account's primary
        ' credential is re-presented HERE, now, explicitly: holding a session is
        ' what an attacker who stole one already has, so a verb that mints ten
        ' bypasses must cost them something they do not.
        credential = core.store.driver.read_credential(core.store.handle, held.principal, "password")
        if is_nothing(credential) then
            ' Nothing this authority can re-authenticate against: the primary
            ' method is the provider's, and the authority cannot verify a
            ' provider credential inline. Refused rather than waved through on
            ' the session's age, which is the thing being ruled out.
            _refuse("NO_PRIMARY_CREDENTIAL", "identity: this account has no local password and no factor enrolled, so there is nothing here to re-authenticate against; enroll a factor first, and recovery codes then protect it")
        end if
        _need(q, ["session", "secret"], "recovery codes")
        ' RATE LIMITED UNDER THE PASSWORD'S OWN CEILING, because a verb that
        ' checks a password without a limit is a password oracle for anybody
        ' holding a session -- and it is counted as a password attempt, since
        ' that is what it is.
        p = core.accounts
        verdict = _factor_rate(core, held, _text(q, "source"), "password", p.attempt_ceiling)
        if not verdict.allowed then
            _refuse("THROTTLED", "identity: too many attempts; try again in " + string(verdict.retry_after) + " seconds")
        end if
        got = accounts.verify_password(q.secret, credential, core.baseline.cost)
        ignored = _record_attempt(core, held.realm, held.account, "password", _text(q, "source"), held.at, got.ok)
        if not got.ok then
            ignored = _audit(core, "generate_recovery_codes", held.principal, "reauth_failed", held.realm)
            _refuse("REAUTH", "identity: that password is not right; generating recovery codes for an account with no factor takes the account's own password, presented now")
        end if
        return nothing
    end function

    function _key_protection( core )
        if is_nothing(core.keys) then
            return nothing
        end if
        return core.keys.driver.protection(core.keys.handle).mechanism
    end function

    function _seal( core, principal, kind, secret )
        p = _keys(core)
        k = p.driver.current(p.handle)
        made = accounts.seal_secret(secret, k.key, k.version,
                                    accounts.seal_context(principal, kind))
        return { verifier: made.sealed, key_version: made.version }
    end function

    ' THE KEY VERSION COMES FROM THE SEALED BYTES, not from the column: the
    ' column is what a rotation queries and the bytes are what the open is held
    ' to, so neither is believed over the other. A version the provider does not
    ' hold is refused BY THE PROVIDER, by name, and that refusal travels
    ' unchanged -- an operator reading it is told to restore a backup rather
    ' than left to conclude the factor is broken.
    function _unseal( core, principal, kind, credential )
        version = accounts.sealed_version(credential.verifier)
        if version = 0 then
            _refuse("SECRET_UNSEALED", "identity: this factor's secret is not sealed; it is refused rather than used, because a secret stored in the clear is a secret a database backup carries")
        end if
        p = _keys(core)
        key = p.driver.key_of(p.handle, version)
        got = accounts.open_secret(credential.verifier, key,
                                   accounts.seal_context(principal, kind))
        if not got.ok then
            _refuse("SECRET_UNREADABLE", "identity: this factor's secret does not open with the key of version " + string(version) + " that it names; restore the key backup rather than re-enrolling, since re-enrolling is what loses it")
        end if
        return got.secret
    end function

    function _authenticate_external( core, q, realm )
        if not has(q, "claim") then
            _refuse("NO_REFERENCE", "identity: an external authentication takes `claim`, the single-use reference complete_external answered")
        end if
        ' A RECORD HERE IS A FORGERY ATTEMPT, or an honest mistake that would
        ' become one: if a claim record were accepted, any caller could
        ' assemble one and sign anybody in, and every validation would be
        ' decoration (§9b).
        if not is_string(q.claim) then
            _refuse("CLAIM_NOT_A_REFERENCE", "identity: `claim` is a reference, not a claim; a " + type(q.claim) + " here would let a caller name its own identity")
        end if
        hash = oidc.reference_hash(q.claim)
        taken = core.store.driver.take_claim(core.store.handle, hash, now())
        if is_nothing(taken) then
            _refuse("NO_CLAIM", "identity: no claim is held under that reference, or it has already been used")
        end if
        if to_epoch(now()) >= to_epoch(taken.expires) then
            _refuse("CLAIM_EXPIRED", "identity: that claim reference expired at " + string(taken.expires))
        end if
        if taken.realm != realm.id then
            _refuse("CLAIM_REALM", "identity: that claim was verified for another realm")
        end if
        principal = _principal_for(core, realm, taken)
        session = _new_session(core, realm, principal, taken.strength, _text(q, "device"))
        audited = core.store.driver.append_audit(core.store.handle,
            { actor: principal, action: "authenticate.external", subject: principal,
              outcome: "ok", at: now(), detail: taken.issuer })
        return { ok: true, session: session.id, principal: principal,
                 realm: realm.id, strength: taken.strength,
                 idle_deadline: session.idle_deadline,
                 absolute_deadline: session.absolute_deadline }
    end function

    ' An external account maps to ONE principal per realm, which is what
    ' linked_identity's uniqueness is for (§5): without it one Google account
    ' quietly becomes two people.
    function _principal_for( core, realm, claim )
        found = core.store.driver.find_linked_identity(core.store.handle, realm.id, claim.issuer, claim.subject)
        if not is_nothing(found) then
            return found
        end if
        id = new_id()
        ignored = core.store.driver.put_principal(core.store.handle,
            { id: id, realm: realm.id, kind: "user", state: "active", created: now() })
        ignored = core.store.driver.link_identity(core.store.handle,
            { realm: realm.id, issuer: claim.issuer, subject: claim.subject,
              principal: id, namespace: _namespace_of(claim.issuer), linked_at: now() })
        return id
    end function

    ' ---- sessions ----------------------------------------------------------
    function _new_session( core, realm, principal, strength, device )
        at = now()
        s = { id: new_id(), principal: principal, realm: realm.id,
              created: at, last_seen: at,
              idle_deadline: from_epoch(to_epoch(at) + realm.idle_seconds),
              absolute_deadline: from_epoch(to_epoch(at) + realm.absolute_seconds),
              strength: strength, device: device }
        made = core.store.driver.create_session(core.store.handle, s)
        return s
    end function

    ' ROTATION IS A NEW IDENTIFIER OVER THE SAME LOGIN, not a new login: the
    ' absolute deadline is the original's, so rotating cannot extend a session
    ' past the limit its realm set. The old id is revoked in the same breath,
    ' which is what makes a stolen pre-login identifier worthless (§10).
    function rotate_session( core, session_id )
        s = core.store.driver.read_session(core.store.handle, session_id)
        if is_nothing(s) then
            _refuse("NO_SESSION", "identity: there is no such session to rotate")
        end if
        if not is_nothing(s.revoked_at) then
            _refuse("NO_SESSION", "identity: that session is revoked and cannot be rotated")
        end if
        return _rotate_to(core, session_id, s, s.strength, s.factor_at).id
    end function

    ' The rotation itself, taking the session it is replacing and the strength
    ' the new one carries -- `rotate_session` keeps the old strength, and
    ' `present_factor` raises it, which is the only difference between them.
    ' `created` and the absolute deadline are the ORIGINAL's in both: rotating
    ' cannot extend a login past the limit its realm set, and the age this
    ' authority calls "recently authenticated" is the login's, not the
    ' identifier's.
    function _rotate_to( core, session_id, s, strength, factor_at )
        realm = core.store.driver.read_realm(core.store.handle, s.realm)
        at = now()
        stamp = factor_at
        if is_unknown(stamp) then
            stamp = nothing
        end if
        fresh = { id: new_id(), principal: s.principal, realm: s.realm,
                  created: s.created, last_seen: at,
                  idle_deadline: from_epoch(to_epoch(at) + realm.idle_seconds),
                  absolute_deadline: s.absolute_deadline,
                  strength: strength, device: s.device, factor_at: stamp }
        made = core.store.driver.create_session(core.store.handle, fresh)
        gone = core.store.driver.revoke_session(core.store.handle, session_id, at)
        return fresh
    end function

    function revoke_session( core, session_id )
        n = core.store.driver.revoke_session(core.store.handle, session_id, now())
        return n
    end function

    function revoke_sessions( core, q )
        _need(q, ["realm", "principal"], "request")
        n = core.store.driver.revoke_principal_sessions(core.store.handle, q.realm, q.principal, now())
        ignored = core.store.driver.append_audit(core.store.handle,
            { actor: "", action: "revoke_sessions", subject: q.principal,
              outcome: "ok", at: now(), detail: string(n) })
        return n
    end function

    ' ---- authorize ---------------------------------------------------------
    ' TAKES EVIDENCE, DERIVES THE PRINCIPAL (§9b). The decision itself is the
    ' deployment's -- 1.1 has no grant schema, so an authority with no decision
    ' policy configured DENIES, which is the only safe default. Increment 4
    ' brings scoped access and the tables for it.
    function authorize( core, q )
        _need(q, ["session", "organization", "operation"], "request")
        s = validate(core, q.session)
        if is_nothing(s) then
            return { allowed: false, reason: "no valid session",
                     principal: nothing, strength: nothing }
        end if
        ' DENIED WHILE RECOVERING, before the organization is looked at and
        ' before any decision policy is consulted, so a deployment's own policy
        ' cannot accidentally allow what a recovery code was never proof of. The
        ' reason names the way out, which is to finish recovering.
        if _restricted(s.strength) then
            return { allowed: false,
                     reason: "this session is restricted to completing account recovery; present the factor it enrolls, or confirm a new one, before asking for anything else",
                     principal: s.principal, strength: s.strength }
        end if
        if _text(q, "organization") = "" then
            return { allowed: false, reason: "no organization",
                     principal: s.principal, strength: s.strength }
        end if
        ' THE TENANT MUST BE THERE AND BE LIVE. A suspended organization denies
        ' everything inside it, which is the one lever an operator has that does
        ' not involve finding every grant.
        org = core.store.driver.read_organization(core.store.handle, s.realm, string(q.organization))
        if is_nothing(org) then
            return { allowed: false, reason: "no such organization in this realm",
                     principal: s.principal, strength: s.strength }
        end if
        if org.state != "active" then
            return { allowed: false, reason: "that organization is " + string(org.state),
                     principal: s.principal, strength: s.strength }
        end if
        ' MEMBERSHIP IS ASKED SEPARATELY FROM IDENTITY (§1, the invariant this
        ' design treats as a test rather than a sentence): signing in says who
        ' somebody is, and belonging to a tenant is a second question with its
        ' own row. A principal who signed in perfectly and belongs to nothing is
        ' denied here, and NOTHING about this path creates the membership it
        ' did not find.
        m = core.store.driver.read_membership(core.store.handle, s.realm,
                                              org.id, s.principal)
        if is_nothing(m) then
            return { allowed: false, reason: "not a member of that organization",
                     principal: s.principal, strength: s.strength }
        end if
        ' AND THEN WHAT THEY HOLD THERE. Default deny: an operation nobody
        ' granted is refused, which is why an authority with no grants at all
        ' allows nothing rather than everything.
        held = core.store.driver.grants_for(core.store.handle, s.realm, org.id, s.principal)
        if not _granted(held, string(q.operation), _text(q, "resource")) then
            return { allowed: false, reason: "no grant for that operation",
                     principal: s.principal, strength: s.strength, role: m.role }
        end if
        ' A CONFIGURED POLICY MAY NARROW AND NEVER WIDEN. It runs last, on a
        ' request the grants already allowed, and its `allowed: false` is final
        ' -- so adding a policy to a deployment can only ever take access away.
        ' A policy that could widen would make the grant table advisory, and the
        ' table is what an operator reads to answer "who can do this".
        if not is_nothing(core.decide) then
            ' The policy is handed what the AUTHORITY derived, never what the
            ' caller claimed: a caller-supplied principal never reaches it.
            decide = core.decide
            d = decide({ principal: s.principal, realm: s.realm, strength: s.strength,
                         organization: org.id, operation: q.operation,
                         role: m.role, resource: _text(q, "resource") })
            if not _flag(d, "allowed") then
                reason = ""
                if is_record(d) then
                    reason = _text(d, "reason")
                end if
                if reason = "" then
                    reason = "the deployment's policy refused"
                end if
                return { allowed: false, reason: reason,
                         principal: s.principal, strength: s.strength, role: m.role }
            end if
        end if
        return { allowed: true, reason: "", principal: s.principal,
                 strength: s.strength, role: m.role }
    end function

    ' DOES ANY GRANT COVER THIS? An empty `resource` on a grant means every
    ' resource of that operation; a named one means only that one. The rule is
    ' here, in gBASIC, rather than in the WHERE of a statement, because it is
    ' policy and a reader has to be able to find it.
    function _granted( held, operation, resource )
        for each g in held
            if g.operation = operation then
                if g.resource = "" then
                    return true
                end if
                if g.resource = resource then
                    return true
                end if
            end if
        next
        return false
    end function

    ' ---- the account page, and closing an account (§13.2, increment 5) -----
    ' WHAT THE PERSON THEMSELVES MAY SEE AND DO, which is a different question
    ' from what an administrator may: these take the caller's OWN session and
    ' act on the principal that session derives, so there is nothing to grant
    ' and nothing an application could point at somebody else.
    function account( core, q )
        _need(q, ["session"], "request")
        s = validate(core, q.session)
        if is_nothing(s) then
            _refuse("NO_SESSION", "identity: that session is unknown, expired or revoked")
        end if
        ' THE LOCAL ACCOUNT IS IN THE SAME LIST as the Google and GitHub ones,
        ' because a local credential IS a linked identity (§20). One list is the
        ' point: two -- a local one and an external one -- could disagree about
        ' how somebody signs in.
        linked = core.store.driver.linked_of_principal(core.store.handle,
                                                       s.realm, s.principal)
        shown = []
        for each row in linked
            append(shown, { issuer: row.issuer, subject: row.subject,
                            namespace: row.namespace, linked_at: row.linked_at,
                            local: row.issuer = local_issuer() })
        next
        factor = core.store.driver.read_credential(core.store.handle, s.principal, _factor_kind())
        unspent = core.store.driver.unspent_recovery_codes(core.store.handle,
                                                           s.realm, s.principal)
        return { ok: true, principal: s.principal, realm: s.realm,
                 strength: s.strength, restricted: s.restricted,
                 identities: shown,
                 factor: not is_nothing(factor),
                 recovery_codes_left: len(unspent) }
    end function

    ' THE DEVICES, so a person can sign one of them out. The identifiers are in
    ' the answer because that is what signing one out takes, and they grant
    ' nothing new: a caller holding any session of this principal can already
    ' revoke every one of them. `this` marks the session asking, so a page can
    ' say "this device" without guessing.
    function sessions( core, q )
        _need(q, ["session"], "request")
        s = validate(core, q.session)
        if is_nothing(s) then
            _refuse("NO_SESSION", "identity: that session is unknown, expired or revoked")
        end if
        out = []
        for each row in core.store.driver.sessions_of_principal(core.store.handle, s.realm, s.principal)
            append(out, { session: row.id, device: row.device,
                          strength: row.strength, created: row.created,
                          last_seen: row.last_seen,
                          idle_deadline: row.idle_deadline,
                          absolute_deadline: row.absolute_deadline,
                          this: row.id = string(q.session) })
        next
        return out
    end function

    ' CLOSURE: §13.2's last clause, and the one operation here that destroys
    ' something. It is SELF-SERVICE -- the caller's own session, the principal
    ' derived from it -- because that is what a consumer site offers; an
    ' operator erasing somebody else's data is a different operation with
    ' different auditing needs and is not in 1.1.
    '
    ' THE PROOF IT TAKES IS THE ONE REPLACING A FACTOR TAKES, for the same
    ' reason: a session is what somebody who stole one has. A factor if one is
    ' enrolled, the account's own password presented now if not -- and a
    ' restricted recovery session may not close an account at all, since
    ' closing is not finishing recovering.
    function close_account( core, q )
        _need(q, ["session"], "closure")
        held = _factor_session(core, q.session, "close this account")
        factor = core.store.driver.read_credential(core.store.handle, held.principal, _factor_kind())
        _may_regenerate(core, held, factor, q)
        at = held.at
        ' IN THE ORDER THAT LEAVES NOTHING USABLE AT ANY POINT: the sessions
        ' first, so nothing can act halfway through; then the ways in; then the
        ' grants; then the principal itself.
        sessions_gone = core.store.driver.revoke_principal_sessions(core.store.handle,
                                                                    held.realm, held.principal, at)
        identities_gone = core.store.driver.unlink_all(core.store.handle, held.realm, held.principal)
        credentials_gone = core.store.driver.delete_all_credentials(core.store.handle, held.principal)
        codes_gone = core.store.driver.clear_recovery_codes(core.store.handle, held.realm, held.principal)
        grants_gone = core.store.driver.revoke_all_grants(core.store.handle, held.realm, held.principal, at)
        closed = core.store.driver.close_principal(core.store.handle, held.principal, "closed")
        ignored = core.store.driver.append_notice(core.store.handle,
            { realm: held.realm, principal: held.principal, kind: "account_closed",
              at: at, detail: "identities " + string(identities_gone) +
                              ", grants " + string(grants_gone) })
        ignored = _audit(core, "close_account", held.principal, "ok", held.realm)
        ' THE PRINCIPAL ROW STAYS, marked `closed`. Deleting it would make the
        ' audit rows point at nothing, and "this account was closed" is itself a
        ' fact somebody may need to be answered with -- what goes is everything
        ' that could be used to sign in or act, which is what §13.2 asks for.
        return { ok: true, principal: held.principal, realm: held.realm,
                 sessions_revoked: sessions_gone, identities_removed: identities_gone,
                 credentials_removed: credentials_gone,
                 recovery_codes_removed: codes_gone, grants_revoked: grants_gone,
                 principal_closed: closed = 1 }
    end function

    ' ---- adding and removing a way in (§13.2, increment 5) -----------------
    ' "CONNECT YOUR GOOGLE ACCOUNT": the person is already signed in, completes
    ' an external flow, and the claim it produced is attached to the principal
    ' they already are instead of authenticating as a new one. The two verbs are
    ' the same machinery `authenticate` uses -- the claim is a single-use
    ' REFERENCE read from storage (§9b), never a record a caller assembled.
    '
    ' IT TAKES THE PROOF REPLACING A FACTOR TAKES, and that is the whole point
    ' of the verb being separate from `authenticate`: a stolen session that
    ' could add an attacker's Google account would have bypassed the second
    ' factor permanently, and no later factor check would notice. A factor if
    ' one is enrolled, the account's own password presented now if not, and
    ' never a restricted recovery session.
    function link_identity( core, q )
        _need(q, ["session", "claim"], "link")
        held = _factor_session(core, q.session, "link another way of signing in")
        factor = core.store.driver.read_credential(core.store.handle, held.principal, _factor_kind())
        _may_regenerate(core, held, factor, q)
        if is_record(q.claim) then
            _refuse("CLAIM_NOT_A_REFERENCE", "identity: `claim` is a reference, not a claim; a record here would let a caller name its own identity")
        end if
        ' BY ITS HASH, as `authenticate` takes it: what the authority stores is
        ' never the reference itself (§9b), so a link that looked the claim up
        ' by the raw text would find nothing -- which is exactly what the first
        ' run of this did.
        claim = core.store.driver.take_claim(core.store.handle,
                                             oidc.reference_hash(string(q.claim)), held.at)
        if is_nothing(claim) then
            _refuse("NO_CLAIM", "identity: no claim is held under that reference, or it has already been used")
        end if
        if to_epoch(held.at) >= to_epoch(claim.expires) then
            _refuse("CLAIM_EXPIRED", "identity: that claim reference expired at " + string(claim.expires))
        end if
        if claim.realm != held.realm then
            _refuse("WRONG_REALM", "identity: that claim was verified for realm '" + string(claim.realm) + "' and this session is in '" + held.realm + "'")
        end if
        ' ALREADY SOMEBODY ELSE'S is refused by name rather than moved: §5 keeps
        ' (realm, issuer, subject) unique precisely so one external account
        ' cannot be two principals, and silently re-pointing it would be the
        ' account takeover that constraint exists to prevent.
        existing = core.store.driver.find_linked_identity(core.store.handle, held.realm,
                                                          claim.issuer, claim.subject)
        if not is_nothing(existing) then
            if existing = held.principal then
                return { ok: true, already: true, issuer: claim.issuer,
                         subject: claim.subject, principal: held.principal }
            end if
            _refuse("LINK_TAKEN", "identity: that account at '" + string(claim.issuer) + "' is already linked to another principal here")
        end if
        ignored = core.store.driver.link_identity(core.store.handle,
            { realm: held.realm, issuer: claim.issuer, subject: claim.subject,
              principal: held.principal, namespace: _namespace_of(claim.issuer),
              linked_at: held.at })
        ignored = _audit(core, "link_identity", held.principal, string(claim.issuer), held.realm)
        return { ok: true, already: false, issuer: claim.issuer,
                 subject: claim.subject, principal: held.principal }
    end function

    ' AND REMOVING ONE -- except the last. A principal with no linked identity
    ' cannot sign in by any route, which is closure by accident rather than by
    ' decision, so it is refused by name. Somebody who means to close the
    ' account says so with `close_account`.
    function unlink_identity( core, q )
        _need(q, ["session", "issuer", "subject"], "link")
        held = _factor_session(core, q.session, "remove a way of signing in")
        factor = core.store.driver.read_credential(core.store.handle, held.principal, _factor_kind())
        _may_regenerate(core, held, factor, q)
        mine = core.store.driver.linked_of_principal(core.store.handle, held.realm, held.principal)
        if len(mine) <= 1 then
            _refuse("LAST_IDENTITY", "identity: that is the only way this account can be signed in to; removing it would close the account by accident, which `close_account` does on purpose")
        end if
        owner = core.store.driver.find_linked_identity(core.store.handle, held.realm,
                                                       string(q.issuer), string(q.subject))
        if is_nothing(owner) or owner != held.principal then
            _refuse("NO_IDENTITY", "identity: this account has no identity '" + string(q.subject) + "' at '" + string(q.issuer) + "'")
        end if
        n = core.store.driver.unlink_identity(core.store.handle, held.realm,
                                              string(q.issuer), string(q.subject))
        ignored = _audit(core, "unlink_identity", held.principal, string(q.issuer), held.realm)
        return { ok: true, removed: n }
    end function

    ' ---- applications (§9b, increment 4 step 2) ----------------------------
    ' AN APPLICATION IS A PRINCIPAL, of kind `application`, with a credential
    ' this authority issued. Not a person, not a tenant member by default, and
    ' not a session: it authenticates per administrative call and holds
    ' administrative grants of its own.
    '
    ' THE SECRET CROSSES THIS BOUNDARY ONCE, here, because the application has to
    ' be configured with it -- and never again. What is stored is a verifier,
    ' hashed as a password is, because nothing ever needs the secret back.
    function register_application( core, q )
        _need(q, ["name"], "application")
        ' AN APPLICATION IS THE AUTHORITY'S, NOT A REALM'S. It administers
        ' realms; it is not a member of one, and tying it to a single realm made
        ' the first one impossible to enroll -- the application that creates a
        ' realm cannot be required to already live in it. Its grants name the
        ' realms they act on, one row each, which is where that belongs.
        at = now()
        id = new_id()
        secret = accounts.random_hex(32)
        made = accounts.new_verifier(secret)
        ignored = core.store.driver.put_principal(core.store.handle,
            { id: id, realm: _authority_realm(), kind: "application",
              state: "active", created: at })
        ignored = core.store.driver.put_credential(core.store.handle,
            { principal: id, kind: "application", verifier: made.verifier,
              version: made.version, cost: made.cost, created: at,
              last_counter: 0, expires: _credential_deadline(core, at) })
        ignored = _audit(core, "register_application", id, "ok", _authority_realm())
        return { ok: true, application: id, name: string(q.name), secret: secret,
                 expires: _credential_deadline(core, at) }
    end function

    ' ROTATION IS A NEW SECRET OVER THE SAME IDENTITY, so the grants an
    ' application holds survive it: rotating a credential must not be the same
    ' thing as re-granting everything it could do.
    function rotate_application_secret( core, q )
        _need(q, ["application"], "application")
        who = string(q.application)
        cred = core.store.driver.read_credential(core.store.handle, who, "application")
        if is_nothing(cred) then
            _refuse("NO_APPLICATION", "identity: there is no application credential for '" + who + "'")
        end if
        at = now()
        secret = accounts.random_hex(32)
        made = accounts.new_verifier(secret)
        ignored = core.store.driver.replace_credential(core.store.handle,
            { principal: who, kind: "application", verifier: made.verifier,
              version: made.version, cost: made.cost, created: at,
              last_counter: 0, expires: _credential_deadline(core, at) })
        ignored = _audit(core, "rotate_application_secret", who, "ok", _authority_realm())
        return { ok: true, application: who, secret: secret,
                 expires: _credential_deadline(core, at) }
    end function

    function grant_admin( core, q )
        _need(q, ["realm", "application", "operation"], "grant")
        if is_nothing(find(administrative(), string(q.operation))) then
            _refuse("NO_SUCH_VERB", "identity: '" + string(q.operation) + "' is not an administrative verb; they are " + join(administrative(), ", "))
        end if
        id = core.store.driver.put_admin_grant(core.store.handle,
            { id: new_id(), realm: string(q.realm), application: string(q.application),
              operation: string(q.operation), granted_at: now() })
        ignored = _audit(core, "grant_admin", string(q.application), string(q.operation), string(q.realm))
        return { ok: true, grant: id, application: string(q.application),
                 operation: string(q.operation) }
    end function

    function revoke_admin( core, q )
        _need(q, ["realm", "application", "operation"], "grant")
        n = core.store.driver.revoke_admin_grant(core.store.handle, string(q.realm),
                                                 string(q.application),
                                                 string(q.operation), now())
        ignored = _audit(core, "revoke_admin", string(q.application), string(n), string(q.realm))
        return { ok: true, revoked: n }
    end function

    function admin_grants( core, q )
        _need(q, ["realm", "application"], "request")
        return core.store.driver.admin_grants_for(core.store.handle, string(q.realm),
                                                  string(q.application))
    end function

    ' The realm an application's own principal row carries: the authority
    ' itself, not a tenant realm and not a consumer one. Named rather than left
    ' as a bare empty string in two places.
    function _authority_realm()
        return ""
    end function

    function _credential_deadline( core, at )
        return from_epoch(to_epoch(at) + core.accounts.application_credential_seconds)
    end function

    ' ---- organizations, membership and grants (increment 4) ----------------
    ' ADMINISTRATIVE, every one of them: they decide who may do what, so once
    ' there is an application credential to attach a grant to they are granted
    ' separately (§9b).
    '
    ' AN ORGANIZATION LIVES IN AN ORGANIZATION REALM. A consumer principal is
    ' not a tenantless organizational principal (§1): it is a principal in a
    ' consumer realm, a different realm kind with its own identifier space, so a
    ' tenant in a consumer realm is refused rather than created.
    function register_organization( core, o )
        _need(o, ["realm", "id"], "organization")
        realm = core.store.driver.read_realm(core.store.handle, o.realm)
        if is_nothing(realm) then
            _refuse("NO_REALM", "identity: there is no realm '" + string(o.realm) + "' at this authority")
        end if
        if realm.kind != "organization" then
            _refuse("REALM_KIND", "identity: realm '" + realm.id + "' is a '" + string(realm.kind) + "' realm; a tenant belongs to an `organization` realm, and a consumer principal is not a tenantless organizational one")
        end if
        if not is_nothing(core.store.driver.read_organization(core.store.handle, realm.id, string(o.id))) then
            _refuse("ORGANIZATION_TAKEN", "identity: realm '" + realm.id + "' already holds an organization '" + string(o.id) + "'")
        end if
        at = now()
        ignored = core.store.driver.put_organization(core.store.handle,
            { realm: realm.id, id: string(o.id), name: _text(o, "name"),
              state: "active", created: at })
        ignored = _audit(core, "register_organization", string(o.id), "ok", realm.id)
        return { ok: true, realm: realm.id, organization: string(o.id) }
    end function

    function read_organization( core, q )
        _need(q, ["realm", "organization"], "request")
        return core.store.driver.read_organization(core.store.handle,
                                                   q.realm, string(q.organization))
    end function

    ' THE PRINCIPAL MUST ALREADY EXIST, which is §1's invariant in one line: an
    ' unrecognised identity arriving on an organization route cannot create a
    ' membership, and cannot quietly register an account on the way. Membership
    ' is a lookup from an identity this authority already knows to a tenant, and
    ' this verb refuses to be the place those two steps collapse.
    function add_member( core, q )
        _need(q, ["realm", "organization", "principal"], "membership")
        org = _organization_of(core, q)
        who = core.store.driver.read_principal(core.store.handle, string(q.principal))
        if is_nothing(who) then
            _refuse("NO_PRINCIPAL", "identity: there is no principal '" + string(q.principal) + "' at this authority; membership is a lookup from an identity that already exists, never a way to create one")
        end if
        if who.realm != org.realm then
            _refuse("WRONG_REALM", "identity: principal '" + string(q.principal) + "' belongs to realm '" + string(who.realm) + "' and this organization is in '" + org.realm + "'")
        end if
        n = core.store.driver.add_member(core.store.handle,
            { realm: org.realm, organization: org.id, principal: string(q.principal),
              role: _text(q, "role"), added_at: now() })
        ignored = _audit(core, "add_member", string(q.principal), "ok", org.id)
        return { ok: true, organization: org.id, principal: string(q.principal),
                 role: _text(q, "role") }
    end function

    function remove_member( core, q )
        _need(q, ["realm", "organization", "principal"], "membership")
        org = _organization_of(core, q)
        n = core.store.driver.remove_member(core.store.handle, org.realm, org.id,
                                            string(q.principal), now())
        ignored = _audit(core, "remove_member", string(q.principal), string(n), org.id)
        return { ok: true, removed: n }
    end function

    function members( core, q )
        _need(q, ["realm", "organization"], "request")
        org = _organization_of(core, q)
        return core.store.driver.members_of(core.store.handle, org.realm, org.id)
    end function

    ' A GRANT GOES TO A MEMBER. Granting to somebody who does not belong would
    ' make membership decorative, and `authorize` asks for both anyway -- so the
    ' refusal happens here, where it can be read, rather than as a denial later
    ' that looks like a missing grant.
    function grant_access( core, q )
        _need(q, ["realm", "organization", "principal", "operation"], "grant")
        org = _organization_of(core, q)
        if is_nothing(core.store.driver.read_membership(core.store.handle, org.realm, org.id, string(q.principal))) then
            _refuse("NOT_A_MEMBER", "identity: principal '" + string(q.principal) + "' is not a member of '" + org.id + "'; a grant goes to a member, so add them first")
        end if
        id = core.store.driver.put_grant(core.store.handle,
            { id: new_id(), realm: org.realm, organization: org.id,
              principal: string(q.principal), operation: string(q.operation),
              resource: _text(q, "resource"), granted_at: now() })
        ignored = _audit(core, "grant_access", string(q.principal), string(q.operation), org.id)
        return { ok: true, grant: id, organization: org.id,
                 principal: string(q.principal), operation: string(q.operation),
                 resource: _text(q, "resource") }
    end function

    function revoke_access( core, q )
        _need(q, ["realm", "organization", "principal", "operation"], "grant")
        org = _organization_of(core, q)
        n = core.store.driver.revoke_grant(core.store.handle, org.realm, org.id,
                                           string(q.principal), string(q.operation), now())
        ignored = _audit(core, "revoke_access", string(q.principal), string(n), org.id)
        return { ok: true, revoked: n }
    end function

    function grants( core, q )
        _need(q, ["realm", "organization", "principal"], "request")
        org = _organization_of(core, q)
        return core.store.driver.grants_for(core.store.handle, org.realm, org.id,
                                            string(q.principal))
    end function

    function _organization_of( core, q )
        org = core.store.driver.read_organization(core.store.handle,
                                                  q.realm, string(q.organization))
        if is_nothing(org) then
            _refuse("NO_ORGANIZATION", "identity: there is no organization '" + string(q.organization) + "' in realm '" + string(q.realm) + "'")
        end if
        return org
    end function

    ' ---- the external sign-in, performed INSIDE the authority (§10) --------
    ' The application no longer does the exchange and never holds a client
    ' secret; that is the whole point of the reconciliation Matthew asked for.
    ' In embedded mode it changes nothing, and in local-service mode it is why
    ' the twelve validations of §10 live in one process instead of in every
    ' application that signs anybody in.

    function begin_external( core, q )
        _need(q, ["realm", "provider"], "request")
        realm = core.store.driver.read_realm(core.store.handle, q.realm)
        if is_nothing(realm) then
            _refuse("NO_REALM", "identity: there is no realm '" + string(q.realm) + "' at this authority")
        end if
        p = _provider(core, q.provider)
        return_to = _text(q, "return_to")
        ' AN OPEN REDIRECT IS A LOGIN DEFECT: the destination is checked against
        ' the realm's allowlist here, before a browser is ever sent anywhere,
        ' and never against anything the request carried.
        if return_to != "" then
            if is_nothing(find(realm.returns, return_to)) then
                _refuse("RETURN_TO", "identity: '" + return_to + "' is not a return destination realm '" + realm.id + "' allows; it allows " + join(realm.returns, ", "))
            end if
        end if
        life = 600
        b = oidc.begin(p, { at: now(), lifetime: life, return_to: return_to,
                            operation: "authenticate" })
        t = b.transaction
        made = core.store.driver.put_transaction(core.store.handle,
            { id: new_id(), realm: realm.id, provider: q.provider,
              verifier: t.verifier, state: t.state, nonce: t.nonce,
              binding: t.binding, redirect_uri: t.redirect_uri,
              return_to: t.return_to, operation: t.operation,
              expires: from_epoch(t.expires) })
        return { location: b.location, cookies: b.cookies, state: t.state }
    end function

    ' `q` is { realm, request } as §3 writes it, or { realm, callback } with
    ' the four fields read out, which is how a test drives it with no server.
    function complete_external( core, q )
        _need(q, ["realm"], "request")
        realm = core.store.driver.read_realm(core.store.handle, q.realm)
        if is_nothing(realm) then
            _refuse("NO_REALM", "identity: there is no realm '" + string(q.realm) + "' at this authority")
        end if
        c = _callback_of(q)
        if _text(c, "state") = "" then
            _refuse("NO_STATE", "identity: that callback carries no state, so it names no login transaction")
        end if
        ' THE STORE DECIDES SINGLE USE, not a check here: take_transaction is an
        ' UPDATE whose WHERE clause includes `consumed_at is null`, so of two
        ' callbacks presenting the same state exactly one wins and the other is
        ' answered nothing -- whichever processes they arrive in.
        row = core.store.driver.take_transaction(core.store.handle, c.state, now())
        if is_nothing(row) then
            _refuse("NO_TRANSACTION", "identity: that login transaction is unknown or has already been completed")
        end if
        if row.realm != realm.id then
            _refuse("TRANSACTION_REALM", "identity: that login transaction belongs to another realm")
        end if
        ' `consumed: false` because THIS call is the one that consumed it: the
        ' row's own flag is now set, and passing it on would refuse the winner.
        txn = { state: row.state, binding: row.binding, expires: to_epoch(row.expires),
                consumed: false, verifier: row.verifier, nonce: row.nonce,
                redirect_uri: row.redirect_uri, return_to: row.return_to }
        ready = oidc.check_callback(txn, { at: now(), state: c.state,
                                           code: _text(c, "code"),
                                           error: _text(c, "error"),
                                           binding: _text(c, "binding") })
        p = _provider(core, row.provider)
        answer = _exchange(p, ready)
        if _opt_text(p, "flow", "oidc") = "oauth" then
            claim = _claim_from_oauth(p, answer)
        else
            claim = _claim_from_id_token(p, answer, ready.nonce)
        end if
        ' §9b: the application is handed a REFERENCE. The other fields it gets
        ' back are informational copies -- nothing it does with them can affect
        ' who gets signed in, because authenticate reads the claim from storage
        ' by reference and ignores everything else it is handed.
        made = oidc.claim_reference({ claim: claim, at: now(), lifetime: 120 })
        stored = made.stored
        kept = core.store.driver.put_claim(core.store.handle,
            { hash: stored.hash, realm: realm.id, issuer: claim.issuer,
              subject: claim.subject, email: claim.email,
              email_verified: claim.email_verified,
              attributes: claim.attributes, strength: "external",
              expires: from_epoch(stored.expires) })
        return { reference: made.reference, issuer: claim.issuer,
                 subject: claim.subject, email: claim.email,
                 email_verified: claim.email_verified,
                 attributes: claim.attributes, strength: "external",
                 return_to: row.return_to }
    end function

    function _callback_of( q )
        if has(q, "callback") then
            if is_record(q.callback) then
                return q.callback
            end if
        end if
        if not has(q, "request") then
            _refuse("OPTIONS", "identity: complete_external takes `request`, the callback request, or `callback` with its four fields")
        end if
        req = q.request
        out = { state: "", code: "", error: "", binding: "" }
        if is_record(req) then
            if has(req, "query") then
                out.state = _text(req.query, "state")
                out.code = _text(req.query, "code")
                out.error = _text(req.query, "error")
            end if
            if has(req, "cookies") then
                out.binding = _text(req.cookies, "txn")
            end if
        end if
        return out
    end function

    ' THE ONE PLACE A CLIENT SECRET IS USED, and it is inside the authority.
    function _exchange( p, ready )
        r = oidc.token_request(p, { code: ready.code, verifier: ready.verifier })
        res = webclient.request({ method: "POST", url: r.url,
                                  headers: r.headers, body: r.body })
        if res.status != 200 then
            _refuse("EXCHANGE", "identity: the token endpoint answered " + string(res.status) + " to the code exchange")
        end if
        return oidc.token_response(res.body)
    end function

    function _claim_from_id_token( p, answer, nonce )
        if answer.id_token = "" then
            _refuse("NO_ID_TOKEN", "identity: provider '" + _opt_text(p, "name", "?") + "' returned no id_token, and its flow is oidc")
        end if
        ks = _keys_of(p)
        claims = oidc.validate_id_token(answer.id_token,
            { issuer: p.issuer, audience: p.client_id, nonce: nonce,
              keys: ks, at: now() })
        return oidc.identity_from_claims(claims)
    end function

    ' GitHub is OAuth and issues no ID token, so the identity comes from an
    ' authenticated call to the user endpoint -- made HERE, with the access
    ' token, never by the application.
    function _claim_from_oauth( p, answer )
        if not has(p, "userinfo_endpoint") then
            _refuse("NO_USERINFO", "identity: an oauth provider needs a userinfo_endpoint to read an identity from")
        end if
        h = { "Authorization": "Bearer " + answer.access_token,
              "Accept": "application/json",
              "User-Agent": "g-integrator" }
        res = webclient.request({ method: "GET", url: p.userinfo_endpoint, headers: h })
        if res.status != 200 then
            _refuse("USERINFO", "identity: the user endpoint answered " + string(res.status))
        end if
        emails = ""
        if has(p, "emails_endpoint") then
            e = webclient.request({ method: "GET", url: p.emails_endpoint, headers: h })
            if e.status = 200 then
                emails = e.body
            end if
        end if
        return oidc.github_identity(res.body, emails)
    end function

    ' A provider is the AUTHORITY'S configuration (§9a), never an application's
    ' argument, and this is where that is enforced: a provider name that was
    ' not configured is refused by name rather than assembled from the request.
    function _provider( core, name )
        if not has(core.providers, name) then
            _refuse("NO_PROVIDER", "identity: no provider '" + string(name) + "' is configured at this authority; it has " + join(keys(core.providers), ", "))
        end if
        p = core.providers[name]
        for each f in ["client_id", "redirect_uri"]
            if not has(p, f) then
                _refuse("PROVIDER", "identity: provider '" + string(name) + "' is configured without " + f)
            end if
        next
        if not has(p, "authorization_endpoint") then
            _refuse("PROVIDER", "identity: provider '" + string(name) + "' has no authorization_endpoint, and this build does not fetch discovery documents yet")
        end if
        q = p
        q.name = name
        return q
    end function

    ' The verifying keys, decoded by `oidc` where the document is read. A
    ' provider configured with neither keys nor a JWKS is refused rather than
    ' trusted: a verifier with no key cannot verify anything, and failing
    ' closed is the only safe answer (§9d's spirit).
    function _keys_of( p )
        if has(p, "keys") then
            if is_array(p.keys) then
                return p.keys
            end if
        end if
        if has(p, "jwks") then
            return oidc.keys_from_jwks(p.jwks)
        end if
        if has(p, "jwks_uri") then
            res = webclient.get(p.jwks_uri)
            if res.status != 200 then
                _refuse("JWKS", "identity: the JWKS at " + p.jwks_uri + " answered " + string(res.status))
            end if
            return oidc.keys_from_jwks(res.body)
        end if
        _refuse("NO_KEYS", "identity: provider '" + _opt_text(p, "name", "?") + "' is configured with no keys and no jwks; nothing could verify its tokens")
    end function

    function _opt_text( r, field, instead )
        t = _text(r, field)
        if t = "" then
            return instead
        end if
        return t
    end function

    ' ---- identifiers -------------------------------------------------------
    ' OPAQUE TEXT OF A STATED SHAPE (§6 rule 3): 32 random bytes as base64url,
    ' 43 characters, carrying nothing a caller could parse. An id minted by a
    ' remote authority must be indistinguishable from this one, which is why
    ' nothing about a realm, a principal or a time goes into it.
    function new_id()
        return base64url_encode(random_bytes(32))
    end function

    ' ---- the pieces --------------------------------------------------------
    function _method_allowed( realm, method )
        if len(realm.methods) = 0 then
            return false
        end if
        return not is_nothing(find(realm.methods, method))
    end function

    function _namespace_of( issuer )
        if contains(issuer, "google") then
            return "google"
        end if
        if contains(issuer, "github") then
            return "github"
        end if
        return issuer
    end function

    function _refuse( failure, message )
        error { message: message, source: "identity", failure: failure }
    end function

    function _need( r, fields, what )
        if not is_record(r) then
            _refuse("OPTIONS", "identity: `" + what + "` is a record, and this one is " + type(r))
        end if
        for each f in fields
            if not has(r, f) then
                _refuse("OPTIONS", "identity: `" + what + "` needs " + f + "; it takes " + join(fields, ", "))
            end if
        next
        return nothing
    end function

    ' The deployment's session policy (§9a's `session:` section), which a
    ' realm that states its own overrides. It is HERE rather than in the
    ' configuration reader because it is policy, and §5 puts policy in the
    ' core: the store has no opinion about time and neither has a config file.
    function _session_of( options )
        s = { idle_seconds: 1800, absolute_seconds: 43200 }
        if not has(options, "session") then
            return s
        end if
        given = options.session
        if not is_record(given) then
            _refuse("POLICY", "identity: `session` is a record of idle_seconds and absolute_seconds, and this was " + type(given))
        end if
        if has(given, "idle_seconds") then
            s.idle_seconds = given.idle_seconds
        end if
        if has(given, "absolute_seconds") then
            s.absolute_seconds = given.absolute_seconds
        end if
        if s.idle_seconds <= 0 then
            _refuse("POLICY", "identity: the deployment's idle_seconds must be above zero")
        end if
        if s.absolute_seconds < s.idle_seconds then
            _refuse("POLICY", "identity: the deployment's absolute_seconds (" + string(s.absolute_seconds) + ") cannot be below its idle_seconds (" + string(s.idle_seconds) + ")")
        end if
        return s
    end function

    function _opt_record( r, field )
        if not has(r, field) then
            return {}
        end if
        if not is_record(r[field]) then
            return {}
        end if
        return r[field]
    end function

    function _opt_array( r, field )
        if not has(r, field) then
            return []
        end if
        if not is_array(r[field]) then
            return []
        end if
        return r[field]
    end function

    function _opt_number( r, field, instead )
        if not has(r, field) then
            return instead
        end if
        if not is_number(r[field]) then
            return instead
        end if
        return r[field]
    end function

    function _text( r, field )
        if not has(r, field) then
            return ""
        end if
        if is_nothing(r[field]) then
            return ""
        end if
        if is_unknown(r[field]) then
            return ""
        end if
        if not is_string(r[field]) then
            return string(r[field])
        end if
        return r[field]
    end function

    function _flag( r, field )
        if not has(r, field) then
            return false
        end if
        if r[field] = true then
            return true
        end if
        return false
    end function

end library
