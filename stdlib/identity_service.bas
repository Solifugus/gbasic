' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' identity_service -- the authority as a process (docs/identity_1_1_design.md
' §4, §9c, §9d).
'
' THE SERVICE IS THE SAME AUTHORITY, not a second implementation of it. It owns
' a store, starts `identity_authority`, and answers requests by calling
' `core.perform` -- the one dispatch table `identity`'s embedded transport calls
' too. That is deliberate and it is what makes §12's `modes` tier measurable: if
' there were a service-side dispatch and an embedded-side dispatch, "the same
' fixture answers identically in both modes" would be a statement about two
' pieces of code staying in step, which is the kind of statement that stops
' being true quietly.
'
' WHAT THE SERVICE ADDS over the embedded path is exactly three things, and each
' is a place a defect could live:
'
'   1. the frame (identity_local, both ends in one file);
'   2. `serialize`, which decides what may cross -- and REFUSES a connection by
'      name, so §6 rule 2 is enforced here by a builtin;
'   3. a refusal's words and its named code travelling as data rather than as a
'      raise, since the raise happened in another process.
'
' A VERB THAT REFUSES MUST NOT END THE SERVICE. One application presenting a
' consumed claim reference is an ordinary refusal; a service that died of it
' would turn every such refusal into an outage for every other application on
' the socket. So each request is answered in a frame of its own and the refusal
' is written back.
'
' Run as a program:
'
'   load identity_service as svc
'   program main( args )
'       exit(svc.serve({ config: args[0], ready: args[1] }))
'   end program
'
' and `gbasic --build` makes that an executable carrying its own libraries,
' which is the deployment §9a describes: the same binary, a different
' configuration, no recompile.
library identity_service

    load net
    load identity_local as wire
    load identity_authority as core
    load identity_deployment as deployment
    load identity_store_gsql as store
    load identity_keys_local as keystore

    ' `options`: { config, ready, create, stop_after, quiet }.
    '   config      a configuration file, else §9a's search order
    '   ready       a file to write the socket path into once listening, so a
    '               caller WAITS FOR THE FACT rather than sleeping and hoping
    '   create      make the store when it is not there (true)
    '   stop_after  a ceiling in seconds, so a service started by a test can
    '               never outlive the test; the ordinary stop is SIGTERM
    '   quiet       do not write a line per connection to standard error
    function serve( options )
        if not is_record(options) then
            options = {}
        end if
        cfg = deployment.resolve(options)
        if cfg.transport != "local" then
            _refuse("TRANSPORT", "identity: a service serves the local transport, and this configuration asks for '" + cfg.transport + "' (" + cfg.source + ")")
        end if
        quiet = _flag(options, "quiet", false)
        st = store.open(cfg.store, { create: _flag(options, "create", true) })
        started = { store: st, providers: cfg.providers,
                    session: cfg.session, accounts: cfg.accounts,
                    transport: "local" }
        ' THE SERVICE OWNS THE KEYS, which is the arrangement §5 asks for: the
        ' application reaching this socket has no access to the database
        ' directory (§12's `modes` tier) and none to the key directory either,
        ' so a factor's secret is sealed and opened in a process of its own.
        if not is_nothing(cfg.keys) then
            started.keys = keystore.open(cfg.keys.path, { create: _flag(options, "create", true) })
        end if
        c = core.start(started)
        served = 0
        refused = 0
        stopping = false
        if not quiet then
            print to error "identity: serving " + cfg.socket + " from " + cfg.store + " (" + cfg.source + ")"
        end if

        ' The watches are registered BEFORE the listener, as a watched server
        ' must be: a connection that arrived first would otherwise have no
        ' handler to be delivered to.
        watch(net.events)
            while count(net.events) > 0
                e = take_first(net.events)
                if e.kind = "accepted" then
                    if not quiet then
                        p = wire.peer(e.connection)
                        print to error "identity: a caller identified by " + p.identifies + " (pid " + string(p.pid) + ", uid " + string(p.uid) + ")"
                    end if
                end if
                if e.kind = "data" then
                    done = _pump(c, e.connection)
                    served = served + done.served
                    refused = refused + done.refused
                end if
            end while
        end watch
        watch(process.stopping)
            stopping = true
        end watch
        ' A tick a second, so the loop wakes to re-read the condition below
        ' even with no caller -- and so a wait that nothing else could end is
        ' never the thing being relied on.
        beat = timer.every(1)
        watch(timer.ticks)
            while count(timer.ticks) > 0
                tick = take_first(timer.ticks)
            end while
        end watch

        srv = wire.listen({ path: cfg.socket })
        if has(options, "ready") then
            ignored = write({file}string(options.ready), cfg.socket + chr(10))
        end if
        deadline = to_epoch(now()) + _number(options, "stop_after", 600)
        wait until stopping or to_epoch(now()) >= deadline

        if not quiet then
            print to error "identity: stopping after " + string(served) + " requests (" + string(refused) + " refused)"
        end if
        timer.stop(beat)
        srv.close()
        ignored2 = st.driver.close(st)
        return 0
    end function

    ' Every whole request waiting on this connection. `data` means NEW bytes,
    ' not unread ones, so bytes left behind here would not be reported again
    ' until more arrived -- a request that sat unanswered until the next one
    ' turned up. The loop is the fix, and it ends when a frame is incomplete.
    function _pump( c, conn )
        served = 0
        refused = 0
        req = wire.take_request(conn)
        while not is_unknown(req)
            r = _answer(c, req)
            if r.ok then
                served = served + 1
                could = _send_ok(conn, r.value)
                if could != "" then
                    ' §6 RULE 2, ENFORCED BY A BUILTIN AND PAID FOR BY ONE
                    ' REQUEST. `serialize` refuses a database connection by
                    ' name, so an authority verb that answered with its store's
                    ' handle fails here -- and it fails THIS call, with a named
                    ' code, rather than the service. A service that died of it
                    ' would turn one application's defect into everybody's
                    ' outage.
                    served = served - 1
                    refused = refused + 1
                    ignored = wire.reply_error(conn, "identity: this authority's answer to '" + string(req.verb) + "' cannot cross a socket (" + could + ")", "identity", "NOT_A_VALUE")
                end if
            else
                refused = refused + 1
                ignored2 = wire.reply_error(conn, r.message, r.source, r.failure)
            end if
            req = wire.take_request(conn)
        end while
        return { served: served, refused: refused }
    end function

    ' ONE REQUEST, ONE FRAME. `on error goto next` is frame-scoped, so a
    ' refusal is caught here and nowhere wider: the loop above, the event
    ' handler and the service itself are all outside it.
    function _answer( c, req )
        if not is_record(req) then
            return { ok: false, value: nothing,
                     message: "identity: a request is a record of { verb, arg }, and this was " + type(req),
                     source: "identity", failure: "PROTOCOL" }
        end if
        if not has(req, "verb") then
            return { ok: false, value: nothing,
                     message: "identity: a request names no verb",
                     source: "identity", failure: "PROTOCOL" }
        end if
        arg = nothing
        if has(req, "arg") then
            arg = req.arg
        end if
        on error goto next
        v = core.perform(c, string(req.verb), arg)
        if error then
            m = error.message
            s = error.source
            f = "ERROR"
            d = error.details
            if is_record(d) then
                if has(d, "failure") then
                    f = d.failure
                end if
            end if
            error.clear()
            return { ok: false, value: nothing, message: m, source: s, failure: f }
        end if
        return { ok: true, value: v, message: "", source: "identity", failure: "" }
    end function

    ' The write in a frame of its own, for the same reason `_answer` is: `on
    ' error goto next` is frame-scoped, and a refusal raised while it is armed
    ' in the same frame is recorded and stepped over rather than raised.
    function _send_ok( conn, value )
        on error goto next
        ignored = wire.reply_ok(conn, value)
        if error then
            m = error.message
            error.clear()
            return m
        end if
        return ""
    end function

    function _flag( r, field, instead )
        if has(r, field) then
            return r[field]
        end if
        return instead
    end function

    function _number( r, field, instead )
        if has(r, field) then
            return r[field]
        end if
        return instead
    end function

    function _refuse( failure, message )
        error { message: message, source: "identity", failure: failure }
    end function

end library
