' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' identity -- G-Integrator's application-facing API (docs/identity_1_1_design.md
' §3, §6, §7).
'
' THIS FILE IS THE BOUNDARY, and §6's seven rules are rules about it:
'
'   1. Every verb takes the authority first. No verb reaches a store, a socket
'      or a connection of its own.
'   2. Every verb answers a PLAIN VALUE -- never a cursor, a live object, a
'      connection or a store's own error. The reason is literal: a value can
'      cross a socket and the others cannot, which is what lets the same calls
'      work against a local service and, later, a remote authority.
'   3. Identifiers are opaque text of a stated shape. Nothing here invites an
'      application to parse one.
'   4. Deadlines are absolute instants SUPPLIED BY THE AUTHORITY. This file
'      never reads the clock; a remote authority's clock is not the caller's,
'      and that is exactly the bug that appears only in production.
'   5. No verb exposes a transaction, an ordering or a lock.
'   6. New abilities arrive as capabilities, never as changed signatures.
'   7. Errors are named codes -- `error.details.failure` -- so a caller can
'      branch without reading prose a different implementation would word
'      differently.
'
' EVERY VERB IS ONE LINE, and that is the point rather than a convenience.
' There is a single door out of this file -- `_call`, which reaches the
' transport's own `call` -- so embedded and local-service mode differ in
' nothing this library does. Were there a branch per verb, "the same answers in
' both modes" would be a claim about two code paths staying in step. There is
' one path. `identity_deployment` decides which transport sits behind it, and
' this file names neither the core, the socket, nor any store.
'
' tests/run_identity.sh's `surface` tier reads this source and fails if it
' names a table, writes SQL, names a store implementation, loads anything
' outside its stated allowlist or computes a deadline, with a planted violation
' of each as the control. The rules are only worth writing down if something
' checks them.
library identity

    load identity_deployment as deploy

    ' The interface major this library speaks. An authority reporting another
    ' is REFUSED BY NAME rather than guessed at, which is what lets a remote
    ' authority be upgraded independently of its callers (§3).
    function interface_version()
        return 1
    end function

    ' ---- obtaining an authority --------------------------------------------
    ' Both forms of §9a, and the programmatic one is not deprecated by the
    ' other:
    '
    '   id.authority()                                 configured: §9a's search
    '   id.authority({ config: "etc/identity.gbn" })    a named configuration
    '   id.authority({ transport: "embedded", store: ... })   programmatic
    '
    ' Embedded is the default, as Matthew ruled on 2026-12-27; local-service is
    ' the recommended production deployment and is CONFIGURED, never fallen
    ' back to (§9d).
    '
    ' A record literal cannot be a default parameter value in this runtime
    ' (only literals are admitted, and `{}` is not one), so the no-argument
    ' form arrives as the empty text and is turned into the empty record here.
    ' Anything else that is not a record is still refused.
    function authority( options = "" )
        if is_string(options) then
            if options = "" then
                options = { }
            end if
        end if
        if not is_record(options) then
            _refuse("OPTIONS", "identity: an authority is obtained from a record of options, and this was given " + type(options))
        end if
        link = deploy.reached(deploy.open(options))
        auth = { transport: link.transport, interface: link.interface,
                 source: link.source, _link: link }
        cap = _call(auth, "capabilities", nothing)
        _speaks(cap)
        auth.interface = cap.interface
        return auth
    end function

    ' The version refusal of §3, in one place so every transport gets it.
    function _speaks( cap )
        if cap.interface != interface_version() then
            _refuse("INTERFACE", "identity: this authority speaks interface " + string(cap.interface) + "; this library knows " + string(interface_version()))
        end if
        return nothing
    end function

    ' Let the authority go. In embedded mode this closes the store; over a
    ' socket it closes the connection and the service carries on serving
    ' everybody else.
    function release( auth )
        _authority(auth)
        return auth._link.driver.close(auth._link.handle)
    end function

    ' ---- what the authority can do (§6 rule 6) ------------------------------
    function capabilities( auth )
        return _call(auth, "capabilities", nothing)
    end function

    function health( auth )
        return _call(auth, "health", nothing)
    end function

    ' ---- authenticate -------------------------------------------------------
    ' `{ realm, method, claim }` for an external sign-in, where `claim` is the
    ' single-use REFERENCE complete_external answered -- never a claim record,
    ' which an application could have assembled (§9b).
    function authenticate( auth, q )
        return _call(auth, "authenticate", q)
    end function

    ' ---- the external sign-in -----------------------------------------------
    ' The application asks the authority to BEGIN and to COMPLETE; it performs
    ' no exchange and holds no client secret (§10). `begin_external` answers
    ' where to send the browser and the cookie that binds the transaction to
    ' it (§8); `complete_external` answers a single-use claim REFERENCE, which
    ' is the only thing `authenticate` accepts.
    function begin_external( auth, q )
        return _call(auth, "begin_external", q)
    end function

    function complete_external( auth, q )
        return _call(auth, "complete_external", q)
    end function

    ' ---- validate: the hot path ---------------------------------------------
    ' A record, or `nothing`. The three ways a session can be no good --
    ' unknown, expired, revoked -- are ONE answer on purpose: telling them
    ' apart tells an attacker which identifiers exist.
    function validate( auth, session )
        return _call(auth, "validate", session)
    end function

    ' ---- authorize: from evidence, never from a principal -------------------
    ' `{ session, organization, operation, resource }`. The principal and the
    ' authentication strength are DERIVED by the authority from the session
    ' evidence; a caller cannot name them, because in service mode naming them
    ' would be an authorization bypass (§9b).
    function authorize( auth, q )
        return _call(auth, "authorize", q)
    end function

    ' ---- lifecycle -----------------------------------------------------------
    function revoke_session( auth, session )
        return _call(auth, "revoke_session", session)
    end function

    function revoke_sessions( auth, q )
        return _call(auth, "revoke_sessions", q)
    end function

    ' A new identifier over the same login, the old one revoked. Called after a
    ' login and after any privilege change (§10).
    function rotate_session( auth, session )
        return _call(auth, "rotate_session", session)
    end function

    ' ---- local accounts ---------------------------------------------------
    ' Registration happens INSIDE the authority: the application never sees a
    ' verifier, never chooses a cost and never decides whether an account name
    ' is already taken, because each of those is a decision the authority has to
    ' be the only one making (§7). An application that hashed its own password
    ' would be the place the rate limit lived.
    function register_account( auth, q )
        return _call(auth, "register_account", q)
    end function

    ' ---- the second factor ------------------------------------------------
    ' TWO CALLS TO ENROLL, because a factor that went live the moment its secret
    ' was handed out would lock out everybody who failed to finish; and the
    ' secret the first call answers is the only time it crosses this boundary.
    function enroll_factor( auth, q )
        return _call(auth, "enroll_factor", q)
    end function

    function confirm_factor( auth, q )
        return _call(auth, "confirm_factor", q)
    end function

    ' Answers a NEW session identifier, as `authenticate` does: §10 rotates the
    ' identifier after any privilege change, and presenting a second factor is
    ' one. A caller that kept the old one would hold a revoked session.
    function present_factor( auth, q )
        return _call(auth, "present_factor", q)
    end function

    ' ---- recovery codes ----------------------------------------------------
    ' Ten codes, shown ONCE, in this answer and nowhere else: what is stored is
    ' ten verifiers, each hashed as a password is, because a stolen recovery
    ' list is a bypass of the whole factor. Generating a set when one exists
    ' invalidates the previous one, and doing either while a factor is enrolled
    ' needs fresh proof of that factor (§12).
    function generate_recovery_codes( auth, q )
        return _call(auth, "generate_recovery_codes", q)
    end function

    ' What the authority recorded about a principal -- a recovery code used, and
    ' whatever else it comes to record. The authority has no mailer, so a notice
    ' is a durable row plus a value handed back; delivering it is the
    ' application's, which is the only side that knows an address.
    function notices( auth, q )
        return _call(auth, "notices", q)
    end function

    ' ---- keys at rest ------------------------------------------------------
    ' A NEW CURRENT KEY VERSION, and everything the old one protects re-sealed
    ' under it. Administrative, and the only verb about keys an application can
    ' reach: a key itself never crosses this boundary in either direction, so
    ' backup and restore are the provider's and an operator's, not an
    ' application's (§5, §22).
    function rotate_keys( auth )
        return _call(auth, "rotate_keys", nothing)
    end function

    ' ---- organizations, membership and scoped access -----------------------
    ' A TENANT, WHO BELONGS TO IT, AND WHAT THEY MAY DO THERE. Membership is a
    ' SEPARATE lookup from identity, which is the invariant §1 keeps: signing in
    ' establishes who somebody is, and belonging to a tenant is a second
    ' question with its own row -- so `add_member` refuses a principal this
    ' authority does not already know rather than creating one.
    function register_organization( auth, o )
        return _call(auth, "register_organization", o)
    end function

    function organization( auth, q )
        return _call(auth, "read_organization", q)
    end function

    function add_member( auth, q )
        return _call(auth, "add_member", q)
    end function

    function remove_member( auth, q )
        return _call(auth, "remove_member", q)
    end function

    function members( auth, q )
        return _call(auth, "members", q)
    end function

    ' A grant is per (tenant, principal, operation), with an optional resource:
    ' no resource means every resource of that operation. `authorize` answers
    ' from these, and default-deny means an operation nobody granted is refused.
    function grant_access( auth, q )
        return _call(auth, "grant_access", q)
    end function

    function revoke_access( auth, q )
        return _call(auth, "revoke_access", q)
    end function

    function grants( auth, q )
        return _call(auth, "grants", q)
    end function

    ' ---- adding and removing a way in (§13.2) ------------------------------
    ' "Connect your Google account": the person is already signed in, completes
    ' an external flow, and the claim it produced is attached to the principal
    ' they already are. It takes the proof replacing a factor takes, and that is
    ' why it is not `authenticate`: a stolen session that could add an
    ' attacker's account would have bypassed the second factor permanently.
    function link_identity( auth, q )
        return _call(auth, "link_identity", q)
    end function

    ' And removing one -- except the last, which is refused: an account with no
    ' way in is closed by accident, and `close_account` is how it is closed on
    ' purpose.
    function unlink_identity( auth, q )
        return _call(auth, "unlink_identity", q)
    end function

    ' ---- the account page, and closing an account (§13.2) ------------------
    ' WHAT THE PERSON MAY SEE AND DO ABOUT THEMSELVES. Each takes the caller's
    ' own session and acts on the principal that session derives, so there is
    ' nothing to grant and nothing an application can point at somebody else.
    function account( auth, q )
        return _call(auth, "account", q)
    end function

    ' The devices a person is signed in on, each marked whether it is the one
    ' asking -- so a page can say "this device" without guessing. Signing one
    ' out is `revoke_session`; signing out everywhere is `revoke_sessions`.
    function sessions( auth, q )
        return _call(auth, "sessions", q)
    end function

    ' Closure. The one verb here that destroys something, so it takes the proof
    ' that replacing a factor takes: a factor if one is enrolled, the account's
    ' own password presented now if not, and never a restricted recovery
    ' session. What goes is everything that could sign in or act; the principal
    ' row stays, marked closed, so the audit still points at something.
    function close_account( auth, q )
        return _call(auth, "close_account", q)
    end function

    ' ---- applications, and what they may administer (§9b) ------------------
    ' REACHABILITY IS NOT AUTHORITY. An application that can open the socket can
    ' still only do an administrative thing if its own identity carries that
    ' grant, so over the local transport every administrative call takes
    ' `application` and `secret` beside its own arguments. Embedded, the calling
    ' application IS the process and none is needed -- `capabilities` says which
    ' of those is in force rather than leaving it to be assumed.
    function register_application( auth, q )
        return _call(auth, "register_application", q)
    end function

    ' A new secret over the same identity, so the grants it holds survive the
    ' rotation: rotating a credential must not mean re-granting everything.
    function rotate_application_secret( auth, q )
        return _call(auth, "rotate_application_secret", q)
    end function

    function grant_admin( auth, q )
        return _call(auth, "grant_admin", q)
    end function

    function revoke_admin( auth, q )
        return _call(auth, "revoke_admin", q)
    end function

    function admin_grants( auth, q )
        return _call(auth, "admin_grants", q)
    end function

    ' ---- administration -------------------------------------------------------
    ' Administrative verbs are separately granted once there is an application
    ' credential to attach a grant to (§9b); in embedded mode the calling
    ' application IS the process, and `capabilities` says so.
    function register_realm( auth, r )
        return _call(auth, "register_realm", r)
    end function

    function realm( auth, id )
        return _call(auth, "read_realm", id)
    end function

    ' ---- the one door ----------------------------------------------------------
    function _call( auth, verb, arg )
        _authority(auth)
        return auth._link.driver.call(auth._link.handle, verb, arg)
    end function

    function _authority( auth )
        if not is_record(auth) then
            _refuse("NO_AUTHORITY", "identity: every verb takes the authority first, and this one was given " + type(auth))
        end if
        if not has(auth, "_link") then
            _refuse("NO_AUTHORITY", "identity: that is not an authority; see identity.authority")
        end if
        return nothing
    end function

    function _refuse( failure, message )
        error { message: message, source: "identity", failure: failure }
    end function

end library
