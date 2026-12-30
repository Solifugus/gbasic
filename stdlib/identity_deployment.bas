' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' identity_deployment -- configuration-driven initialization
' (docs/identity_1_1_design.md §9a, §9d).
'
' THIS IS THE ONLY FILE THAT KNOWS BOTH HALVES: that a store implementation
' called `identity_store_gsql` exists, and that a transport called
' `identity_local` exists. `identity`, the library an application loads, names
' neither -- it is handed a transport record carrying its own `call`, exactly as
' the core is handed a store carrying its own driver (§5). That is the whole
' reason this file exists rather than its contents living in `identity`: the
' application-facing boundary must not be the place where deployment modes are
' enumerated, or adding a remote authority would change the boundary.
'
' THE SAME COMPILED APPLICATION CHANGES MODE WITHOUT A SOURCE CHANGE. That is
' §9a's requirement and it is not decoration: `gbasic --build` carries the
' program's text into the executable, so a mode written in source is a mode
' frozen into the binary. tests/run_identity.sh's `configured` tier runs ONE
' build against three configurations and checksums it between runs, because a
' tier that rebuilt in between would have proved nothing about recompilation.
'
' AND THERE IS NO FALLBACK (§9d). A configured local authority that cannot be
' reached is a failure, not a reason to open a local store. A fallback would
' leave an application that appears to work while every session it issues is
' invisible to every other worker and every revocation is a lie -- so the
' refusal names the socket, and `_local` never so much as mentions the store.
' The absence of a database file afterwards is what the suite measures, because
' it is the one thing a fallback could not have avoided leaving behind.
library identity_deployment

    load notation
    load identity_authority as core
    load identity_store_gsql as store
    ' THE ONE FILE THAT KNOWS A KEY PROVIDER IMPLEMENTATION EXISTS, as it is the
    ' one that knows a store implementation and a transport do. A second
    ' provider -- an OS credential store, a vault, an enterprise KMS -- is a
    ' second library named here and nowhere else; `identity` names none, so no
    ' application's code moves when one arrives (§5, settled 2026-12-29).
    load identity_keys_local as keystore
    load identity_local as wire

    ' The keys a configuration may carry. An unknown one is refused WITH THIS
    ' LIST, which is what §9a asks for: a misspelling that silently did nothing
    ' is how a deployment ends up in a mode nobody chose.
    function config_keys()
        return ["transport", "socket", "store", "keys", "application",
                "credential", "session", "accounts", "providers"]
    end function

    ' ---- obtaining a transport ---------------------------------------------
    ' Answers { transport, interface, handle, driver }. `driver.call(handle,
    ' verb, arg)` is the one door; see identity_authority.perform.
    function open( options )
        if not is_record(options) then
            _refuse("OPTIONS", "identity: an authority is obtained from a record of options")
        end if
        ' PROGRAMMATIC INITIALIZATION IS RETAINED, not deprecated by the
        ' configured form (§9a): naming a transport or handing in a store says
        ' what you want, and then no file is read. Asking for both at once is
        ' refused rather than silently resolved in one direction.
        programmatic = has(options, "transport") or has(options, "store")
        if programmatic and has(options, "config") then
            _refuse("CONFIG_CONFLICT", "identity: `config` names a configuration to read and `transport`/`store` say not to read one; give one or the other")
        end if
        if programmatic then
            cfg = _from_options(options)
        else
            cfg = resolve(options)
        end if
        if cfg.transport = "embedded" then
            return _embedded(cfg, options)
        end if
        if cfg.transport = "local" then
            return _local(cfg)
        end if
        if cfg.transport = "remote" then
            _refuse("TRANSPORT", "identity: the remote transport is designed but not built (§4); it is not 1.1")
        end if
        _refuse("TRANSPORT", "identity: there is no transport '" + string(cfg.transport) + "'; this build has embedded and local")
    end function

    ' ---- where a configuration comes from (§9a) ----------------------------
    ' In this order, and the first that EXISTS wins. `source` says which, so a
    ' deployment that is in the wrong mode can be asked why rather than guessed
    ' at.
    function resolve( options )
        for each place in search( options )
            if exists(place.path) then
                return _read(place.path, place.source)
            end if
        next
        ' 5. nothing -- and then embedded, with a store under the
        ' application's own data directory, which is Matthew's default of §4.
        return { transport: "embedded", socket: nothing,
                 store: _default_store("g-integrator"),
                 application: "g-integrator", credential: nothing,
                 session: _default_session(), accounts: {}, providers: {},
                 keys: _default_keys(_default_store("g-integrator")),
                 source: "no configuration file; the default is embedded" }
    end function

    ' The search order as DATA, so the suite can assert it rather than infer it
    ' from behaviour, and so a deployment can be told where it looked.
    function search( options )
        places = []
        if is_record(options) then
            if has(options, "config") then
                places = append(places, { path: string(options.config),
                                          source: "the `config` option" })
            end if
        end if
        from_env = env("GINTEGRATOR_CONFIG")
        if not is_unknown(from_env) then
            if from_env != "" then
                places = append(places, { path: from_env,
                                          source: "GINTEGRATOR_CONFIG" })
            end if
        end if
        ' 3. beside the program. §9a said `here()`; that is the directory of
        ' the file a call is WRITTEN in, which for this library is the stdlib
        ' directory -- the wrong answer. `program_file()` answers the program
        ' that was run even when a library asks, and for a built executable it
        ' IS the executable, which is what §9a meant.
        own = program_file()
        if not is_unknown(own) then
            places = append(places, { path: join_path(directory_name(own), "identity.gbn"),
                                      source: "identity.gbn beside the program" })
        end if
        ' 4. the platform's configuration directory -- per user first, then the
        ' system's where there is one. A service is a system thing, so the
        ' system path is searched; packaging it is increment 5's.
        d = user_data_dir("g-integrator")
        if not is_unknown(d) then
            places = append(places, { path: join_path(d, "identity.gbn"),
                                      source: "the per-user data directory" })
        end if
        places = append(places, { path: "/etc/g-integrator/identity.gbn",
                                  source: "the system configuration directory" })
        return places
    end function

    ' Read with `try_from_text`, so a malformed configuration is reported with
    ' its line and column rather than raising from inside `notation` (§9a).
    function _read( path, source )
        text = read({file}path)
        r = notation.try_from_text(text)
        if not r.ok then
            _refuse("CONFIG_MALFORMED", "identity: " + path + " is not a readable configuration: " + r.message)
        end if
        if not is_record(r.value) then
            _refuse("CONFIG_MALFORMED", "identity: " + path + " must hold a record of settings, and holds " + type(r.value))
        end if
        return _judge(r.value, path, source)
    end function

    function _judge( raw, path, source )
        for each k in keys(raw)
            if is_nothing(find(config_keys(), k)) then
                _refuse("CONFIG_OPTION", "identity: " + path + " names no setting '" + k + "'; it takes " + join(config_keys(), ", "))
            end if
        next
        transport = "embedded"
        if has(raw, "transport") then
            transport = string(raw.transport)
        end if
        application = "g-integrator"
        if has(raw, "application") then
            application = string(raw.application)
        end if
        cfg = { transport: transport,
                socket: nothing,
                store: _default_store(application),
                application: application,
                credential: nothing,
                session: _session_of(raw, path),
                accounts: _accounts_of(raw, path),
                providers: _providers_of(raw, path),
                source: source + " (" + path + ")" }
        if has(raw, "socket") then
            cfg.socket = string(raw.socket)
        end if
        if has(raw, "store") then
            cfg.store = string(raw.store)
        end if
        if has(raw, "credential") then
            cfg.credential = string(raw.credential)
        end if
        ' AFTER the store path is settled, because the default key directory is
        ' derived from it -- BESIDE the database and never inside it, so that a
        ' backup of the database is not a backup of the keys and cannot carry
        ' them (§5).
        cfg.keys = _keys_of(raw, path, cfg.store)
        if cfg.transport = "local" then
            if is_nothing(cfg.socket) then
                _refuse("NO_SOCKET", "identity: " + path + " asks for the local transport and names no `socket`")
            end if
        end if
        return cfg
    end function

    ' A duration stays a duration through `notation`, which is why the format
    ' is notation rather than JSON (§9a): the core wants seconds, and the
    ' conversion happens HERE, once, rather than in a deployment's head.
    function _session_of( raw, path )
        s = _default_session()
        if not has(raw, "session") then
            return s
        end if
        sec = raw.session
        if not is_record(sec) then
            _refuse("CONFIG_OPTION", "identity: " + path + "'s `session` must be a record of `idle` and `absolute`")
        end if
        if has(sec, "idle") then
            s.idle_seconds = _seconds(sec.idle, path, "session.idle")
        end if
        if has(sec, "absolute") then
            s.absolute_seconds = _seconds(sec.absolute, path, "session.absolute")
        end if
        return s
    end function

    ' §12 increment 3's policy, read the way `session` is read: a plain number
    ' is seconds and a `{duration}` is converted, so a deployment can write
    ' `attempt_window {duration}: "15 minutes"` and mean it. WHICH FIELDS EXIST
    ' is `accounts`' own business -- this only converts the two that are times
    ' and hands the record over, so a field added there needs no change here.
    function _accounts_of( raw, path )
        if not has(raw, "accounts") then
            return { }
        end if
        sec = raw.accounts
        if not is_record(sec) then
            _refuse("CONFIG_OPTION", "identity: " + path + "'s `accounts` must be a record of policy fields; see accounts.defaults")
        end if
        out = { }
        for each k in keys(sec)
            v = sec[k]
            if k = "attempt_window" or k = "recent_authentication" then
                out[k] = _seconds(v, path, "accounts." + k)
            else
                out[k] = v
            end if
        next
        return out
    end function

    function _seconds( v, path, what )
        if is_number(v) then
            return v
        end if
        if type(v) = "duration" then
            return number(v / (1 seconds))
        end if
        _refuse("CONFIG_OPTION", "identity: " + path + "'s `" + what + "` is " + type(v) + "; it is a duration, as `idle {duration}: \"30 minutes\"`")
    end function

    ' §9a: "The `providers:` section is the authority's, not the
    ' application's." A client secret written as a FILE reference is read from
    ' that file, so the secret lives behind its own permissions and never in
    ' the configuration text -- which is the spelling §9a's example uses.
    function _providers_of( raw, path )
        if not has(raw, "providers") then
            return {}
        end if
        ps = raw.providers
        if not is_record(ps) then
            _refuse("CONFIG_OPTION", "identity: " + path + "'s `providers` must be a record of named providers")
        end if
        out = {}
        for each name in keys(ps)
            p = ps[name]
            if not is_record(p) then
                _refuse("CONFIG_OPTION", "identity: provider '" + name + "' in " + path + " must be a record")
            end if
            q = {}
            for each f in keys(p)
                q[f] = _unfile(p[f], name, f, path)
            next
            out[name] = q
        next
        return out
    end function

    function _unfile( v, name, field, path )
        if type(v) != "file" then
            return v
        end if
        if not exists(v) then
            _refuse("CONFIG_SECRET", "identity: provider '" + name + "' names " + string(v) + " for its " + field + ", and that file is not there")
        end if
        return trim(read(v))
    end function

    ' ---- the two transports -------------------------------------------------
    function _embedded( cfg, options )
        if has(options, "store") then
            st = options.store
        else
            st = store.open(cfg.store, { create: true })
        end if
        started = { store: st, providers: cfg.providers,
                    session: cfg.session, accounts: cfg.accounts }
        kp = _keys_open(cfg, options)
        if not is_nothing(kp) then
            started.keys = kp
        end if
        if has(options, "providers") then
            started.providers = options.providers
        end if
        if has(options, "decide") then
            started.decide = options.decide
        end if
        if has(options, "session") then
            started.session = options.session
        end if
        if has(options, "accounts") then
            started.accounts = options.accounts
        end if
        c = core.start(started)
        return { transport: "embedded", interface: core.interface_version(),
                 handle: c, driver: _embedded_driver(), source: cfg.source }
    end function

    function _embedded_driver()
        return { transport: "embedded", interface: core.interface_version(),
                 call: _embedded_call, close: _embedded_close }
    end function

    function _embedded_call( h, verb, arg )
        return core.perform(h, verb, arg)
    end function

    function _embedded_close( h )
        if is_record(h) then
            ignored = h.store.driver.close(h.store.handle)
        end if
        return nothing
    end function

    ' §9d, and the reason it is a section of its own: THIS FUNCTION DOES NOT
    ' NAME THE STORE. There is no branch here that could open one, so the
    ' refusal below is not a policy that could be edited away -- it is the only
    ' thing this path can do.
    function _local( cfg )
        on error goto next
        h = wire.connect({ path: cfg.socket, timeout: 10 })
        if error then
            why = error.message
            error.clear()
            return { transport: "local", interface: 0, handle: nothing,
                     driver: nothing, source: cfg.source,
                     unreachable: cfg.socket, why: why }
        end if
        return { transport: "local", interface: wire.interface_version(),
                 handle: h, driver: wire.driver(), source: cfg.source,
                 unreachable: nothing, why: "" }
    end function

    ' The refusal is worded out here, outside the frame that armed `on error
    ' goto next`, because a raise inside an armed frame is recorded and stepped
    ' over rather than raised.
    function reached( link )
        if has(link, "unreachable") then
            if not is_nothing(link.unreachable) then
                _refuse("UNREACHABLE", "identity: the configured local authority at " + link.unreachable + " cannot be reached; this is not a reason to start an embedded one (" + link.why + ")")
            end if
        end if
        return link
    end function

    ' ---- the pieces ---------------------------------------------------------
    function _from_options( options )
        transport = "embedded"
        if has(options, "transport") then
            transport = string(options.transport)
        end if
        return { transport: transport,
                 socket: _opt(options, "socket"),
                 store: _opt_text(options, "store_path", _default_store("g-integrator")),
                 application: _opt_text(options, "application", "g-integrator"),
                 credential: _opt(options, "credential"),
                 session: _default_session(),
                 accounts: { },
                 providers: {},
                 ' NOTHING, deliberately: a programmatic authority states its own
                 ' key provider (`keys:`, as it states `store:`), and one that
                 ' does not gets a NAMED refusal the first time a factor is
                 ' reached rather than a secret written in the clear.
                 keys: nothing,
                 source: "the options this call was given" }
    end function

    ' The key provider, opened from the configuration or handed in already
    ' open. `options.keys` is a provider VALUE, as `options.store` is a store
    ' value; `cfg.keys` is the configuration that says where to find one.
    function _keys_open( cfg, options )
        if has(options, "keys") then
            return options.keys
        end if
        if is_nothing(cfg.keys) then
            return nothing
        end if
        return keystore.open(cfg.keys.path, { create: cfg.keys.create })
    end function

    ' A configuration's `keys` section. `kind` is the provider; `local` is the
    ' only one built, and another is refused BY NAME with the list, so a
    ' deployment that asks for a vault hears that it is not here rather than
    ' quietly getting a file.
    function _keys_of( raw, path, store_path )
        held = _default_keys(store_path)
        if not has(raw, "keys") then
            return held
        end if
        sec = raw.keys
        if not is_record(sec) then
            _refuse("CONFIG_OPTION", "identity: " + path + "'s `keys` must be a record: { kind, path, create }")
        end if
        for each k in keys(sec)
            if is_nothing(find(["kind", "path", "create"], k)) then
                _refuse("CONFIG_OPTION", "identity: " + path + "'s `keys` names no setting '" + k + "'; it takes kind, path, create")
            end if
        next
        if has(sec, "kind") then
            if string(sec.kind) != "local" then
                _refuse("CONFIG_OPTION", "identity: " + path + " asks for the key provider '" + string(sec.kind) + "'; this build has `local` (protected local key storage). An OS credential store or a vault is a provider library, and none is here yet")
            end if
        end if
        if has(sec, "path") then
            held.path = _unfile(sec.path, "keys", "path", path)
        end if
        if has(sec, "create") then
            held.create = sec.create
        end if
        return held
    end function

    ' BESIDE THE DATABASE, NOT INSIDE IT. "Outside the identity database, under
    ' the authority's control" is Matthew's wording, and a sibling directory is
    ' both: a database backup does not reach it, and nothing but this authority
    ' has a reason to open it.
    function _default_keys( store_path )
        return { kind: "local", path: string(store_path) + "-keys", create: true }
    end function

    function _default_store( application )
        d = user_data_dir(application)
        if is_unknown(d) then
            return join_path("var", "identity")
        end if
        return join_path(d, "store")
    end function

    function _default_session()
        return { idle_seconds: 1800, absolute_seconds: 43200 }
    end function

    function _opt( r, field )
        if has(r, field) then
            return string(r[field])
        end if
        return nothing
    end function

    function _opt_text( r, field, instead )
        if has(r, field) then
            return string(r[field])
        end if
        return instead
    end function

    function _refuse( failure, message )
        error { message: message, source: "identity", failure: failure }
    end function

end library
