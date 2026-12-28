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
' tests/run_identity.sh's `surface` tier reads this source and fails if it
' names a table, writes SQL, hands back a connection or computes a deadline,
' with a planted violation of each as the control. The rules are only worth
' writing down if something checks them.
'
' WHAT THIS FILE IS NOT: the authority. In embedded mode the authority runs in
' this process (`identity_authority`), and in local-service mode it is another
' process reached over a socket. Only `authority()`'s argument differs -- that
' is rule 1 doing its job.
library identity

    load identity_authority as core

    ' The interface major this library speaks. An authority reporting another
    ' is REFUSED BY NAME rather than guessed at, which is what lets a remote
    ' authority be upgraded independently of its callers (§3).
    function interface_version()
        return 1
    end function

    ' ---- obtaining an authority --------------------------------------------
    ' `{ transport: "embedded", store: ... }` -- embedded is the default, as
    ' Matthew ruled on 2026-12-27; local-service is the recommended production
    ' configuration and is configured, never fallen back to (§9d).
    function authority( options )
        if not is_record(options) then
            _refuse("OPTIONS", "identity: an authority is obtained from a record of options")
        end if
        transport = "embedded"
        if has(options, "transport") then
            transport = options.transport
        end if
        if transport = "embedded" then
            return _embedded(options)
        end if
        if transport = "local" then
            _refuse("TRANSPORT", "identity: the local-service transport is not in this build yet; it is increment 2 step 2 of docs/identity_1_1_design.md")
        end if
        if transport = "remote" then
            _refuse("TRANSPORT", "identity: the remote transport is designed but not built (§4); it is not 1.1")
        end if
        _refuse("TRANSPORT", "identity: there is no transport '" + string(transport) + "'; this build has embedded")
    end function

    function _embedded( options )
        c = core.start(options)
        cap = core.capabilities(c)
        _speaks(cap)
        return { interface: cap.interface, transport: "embedded", _core: c }
    end function

    ' The version refusal of §3, in one place so every transport gets it.
    function _speaks( cap )
        if cap.interface != interface_version() then
            _refuse("INTERFACE", "identity: this authority speaks interface " + string(cap.interface) + "; this library knows " + string(interface_version()))
        end if
        return nothing
    end function

    ' ---- what the authority can do (§6 rule 6) ------------------------------
    function capabilities( auth )
        _authority(auth)
        return core.capabilities(auth._core)
    end function

    function health( auth )
        _authority(auth)
        return core.health(auth._core)
    end function

    ' ---- authenticate -------------------------------------------------------
    ' `{ realm, method, claim }` for an external sign-in, where `claim` is the
    ' single-use REFERENCE complete_external answered -- never a claim record,
    ' which an application could have assembled (§9b).
    function authenticate( auth, q )
        _authority(auth)
        return core.authenticate(auth._core, q)
    end function

    ' ---- the external sign-in -----------------------------------------------
    ' The application asks the authority to BEGIN and to COMPLETE; it performs
    ' no exchange and holds no client secret (§10). `begin_external` answers
    ' where to send the browser and the cookie that binds the transaction to
    ' it (§8); `complete_external` answers a single-use claim REFERENCE, which
    ' is the only thing `authenticate` accepts.
    function begin_external( auth, q )
        _authority(auth)
        return core.begin_external(auth._core, q)
    end function

    function complete_external( auth, q )
        _authority(auth)
        return core.complete_external(auth._core, q)
    end function

    ' ---- validate: the hot path ---------------------------------------------
    ' A record, or `nothing`. The three ways a session can be no good --
    ' unknown, expired, revoked -- are ONE answer on purpose: telling them
    ' apart tells an attacker which identifiers exist.
    function validate( auth, session )
        _authority(auth)
        return core.validate(auth._core, session)
    end function

    ' ---- authorize: from evidence, never from a principal -------------------
    ' `{ session, organization, operation, resource }`. The principal and the
    ' authentication strength are DERIVED by the authority from the session
    ' evidence; a caller cannot name them, because in service mode naming them
    ' would be an authorization bypass (§9b).
    function authorize( auth, q )
        _authority(auth)
        return core.authorize(auth._core, q)
    end function

    ' ---- lifecycle -----------------------------------------------------------
    function revoke_session( auth, session )
        _authority(auth)
        return core.revoke_session(auth._core, session)
    end function

    function revoke_sessions( auth, q )
        _authority(auth)
        return core.revoke_sessions(auth._core, q)
    end function

    ' A new identifier over the same login, the old one revoked. Called after a
    ' login and after any privilege change (§10).
    function rotate_session( auth, session )
        _authority(auth)
        return core.rotate_session(auth._core, session)
    end function

    ' ---- administration -------------------------------------------------------
    ' Administrative verbs are separately granted once there is an application
    ' credential to attach a grant to (§9b); in embedded mode the calling
    ' application IS the process, and `capabilities` says so.
    function register_realm( auth, r )
        _authority(auth)
        return core.register_realm(auth._core, r)
    end function

    function realm( auth, id )
        _authority(auth)
        return core.read_realm(auth._core, id)
    end function

    ' ---- the pieces ------------------------------------------------------------
    function _authority( auth )
        if not is_record(auth) then
            _refuse("NO_AUTHORITY", "identity: every verb takes the authority first, and this one was given " + type(auth))
        end if
        if not has(auth, "_core") then
            _refuse("NO_AUTHORITY", "identity: that is not an authority; see identity.authority")
        end if
        return nothing
    end function

    function _refuse( failure, message )
        error { message: message, source: "identity", failure: failure }
    end function

end library
