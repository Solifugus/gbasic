' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' identity_local -- the local-service transport (docs/identity_1_1_design.md
' §9c), BOTH ENDS IN ONE FILE so the framing cannot drift between them. A
' length prefix read by one function and written by another, in two files, is
' the classic place for a protocol to grow a half-byte disagreement that only
' appears under load.
'
' WHAT CROSSES THE SOCKET IS `serialize`'s BYTES, which is why §6 rule 2 reads
' "a value can cross a socket and the others cannot" rather than something
' vaguer: `serialize` REFUSES a database connection by name, so an authority
' verb that tried to answer with its store's handle fails here, loudly, on the
' service's own side -- the rule is enforced by a builtin rather than by review.
'
' The frame is a 4-byte big-endian length and that many bytes of `serialize`
' output. There is no version byte: `serialize` carries its own version (v3),
' and an authority's interface major is answered by `capabilities`, which is the
' first call every client makes (§3). A frame bigger than the ceiling is refused
' before anything is read, rather than waiting for bytes that may never come.
'
' PEER IDENTITY, and what it is worth, is §9c's table. On POSIX the service
' reads `{ pid, uid, gid }` from the kernel (SO_PEERCRED) and may match the uid
' against a permitted set. On Windows there is no uid and the pid is reusable,
' so it is RECORDED AND NEVER TRUSTED as authorization; what closes that gap is
' the application credential of §9b, which is transport-independent. This file
' reads what the platform gives and says which it was, because a transport that
' hid that difference would be hiding a security property.
library identity_local

    load net

    ' The largest frame either end will read. A request is a handful of short
    ' texts and a reply a session record; a megabyte is already generous, and
    ' the point of a ceiling is that a bad length is refused rather than
    ' waited on.
    function ceiling()
        return 1048576
    end function

    function interface_version()
        return 1
    end function

    ' ---- the client end ----------------------------------------------------
    ' Answers the handle `call` and `close` take, or RAISES. It does not soften
    ' a failure to reach the service into a value, because §9d turns on the
    ' caller being unable to carry on: see identity_deployment, which words the
    ' refusal.
    function connect( options )
        if not is_record(options) then
            _refuse("OPTIONS", "identity: the local transport connects from a record of options")
        end if
        if not has(options, "path") then
            _refuse("NO_SOCKET", "identity: the local transport needs the authority's socket `path`")
        end if
        seconds = 10
        if has(options, "timeout") then
            seconds = options.timeout
        end if
        c = net.connect({ path: string(options.path), timeout: seconds })
        return { path: string(options.path), connection: c, timeout: seconds }
    end function

    ' The function table identity.bas dispatches through, as a store carries
    ' its own (§5's idiom one layer out): the application-facing library names
    ' neither this transport nor the core.
    function driver()
        return { transport: "local", interface: interface_version(),
                 call: call, close: close }
    end function

    function call( h, verb, arg )
        if not is_record(h) then
            _refuse("NO_LINK", "identity: the local transport was given " + type(h) + " where its connection belongs")
        end if
        _write_frame(h.connection, { verb: verb, arg: arg })
        reply = _read_frame(h.connection, h.timeout, h.path)
        if not is_record(reply) then
            _refuse("PROTOCOL", "identity: the authority at " + h.path + " answered " + type(reply) + ", not a reply")
        end if
        if not has(reply, "ok") then
            _refuse("PROTOCOL", "identity: the authority at " + h.path + " answered a record with no verdict in it")
        end if
        if reply.ok then
            return reply.value
        end if
        ' The refusal is RE-RAISED WITH ITS OWN NAMED CODE, not wrapped in a
        ' transport error: §6 rule 7 promises a caller can branch on
        ' `error.details.failure` without knowing which transport it is behind.
        error { message: reply.message, source: reply.source, failure: reply.failure }
    end function

    function close( h )
        if is_record(h) then
            if h.connection.open then
                ignored = h.connection.close()
            end if
        end if
        return nothing
    end function

    ' ---- the service end ---------------------------------------------------
    ' A listener whose socket is owner-only (§9c): the mode is asked for here,
    ' and tests/run_identity.sh's socketmode tier reads the mode BACK FROM THE
    ' FILESYSTEM rather than from this line.
    function listen( options )
        if not is_record(options) then
            _refuse("OPTIONS", "identity: the local transport listens from a record of options")
        end if
        if not has(options, "path") then
            _refuse("NO_SOCKET", "identity: a local authority needs a socket `path` to listen on")
        end if
        path = string(options.path)
        dir = directory_name(path)
        if dir != "" then
            if not exists(dir) then
                made = make_dir(dir, { parents: true })
            end if
        end if
        return net.listen({ path: path, mode: "0600" })
    end function

    ' What the service learns about the process at the other end, and HOW MUCH
    ' OF IT IS WORTH, in one record so a log and a decision read the same facts.
    function peer( c )
        p = c.peer_credentials
        if not is_record(p) then
            return { pid: unknown, uid: unknown, gid: unknown,
                     identifies: "nothing", trusted: false }
        end if
        if is_unknown(p.uid) then
            ' Windows: SIO_AF_UNIX_GETPEERPID and no uid at all. A pid is
            ' reusable, so it is logged and never trusted as authorization.
            return { pid: p.pid, uid: unknown, gid: unknown,
                     identifies: "pid", trusted: false }
        end if
        return { pid: p.pid, uid: p.uid, gid: p.gid,
                 identifies: "uid", trusted: true }
    end function

    ' Reads one request from a WATCHED connection, or answers `unknown` when
    ' the whole frame has not arrived. `data` means new bytes, not unread ones,
    ' so a service loops on this until it answers unknown.
    function take_request( c )
        head = c.peek_exactly(4)
        if is_unknown(head) then
            return unknown
        end if
        n = unpack(">I", head)[0]
        if n > ceiling() then
            _refuse("TOO_LONG", "identity: a request frame of " + string(n) + " bytes is past the " + string(ceiling()) + "-byte ceiling")
        end if
        if c.buffered() < 4 + n then
            return unknown
        end if
        frame = c.take_exactly(4 + n)
        return deserialize(byte_slice(frame, 4, n))
    end function

    function reply_ok( c, value )
        _write_frame(c, { ok: true, value: value })
        return nothing
    end function

    ' A refusal crosses as its WORDS AND ITS CODE. `error.details.failure` is
    ' G-Integrator's named code (a text `code` on a structured raise is
    ' silently dropped by this runtime -- DOGFOOD.md, 2026-12-27), and it is
    ' what a caller branches on, so it must survive the socket.
    function reply_error( c, message, source, failure )
        _write_frame(c, { ok: false, value: nothing,
                          message: message, source: source, failure: failure })
        return nothing
    end function

    ' ---- the frame, written once -------------------------------------------
    function _write_frame( c, value )
        b = serialize(value)
        n = byte_count(b)
        if n > ceiling() then
            _refuse("TOO_LONG", "identity: a frame of " + string(n) + " bytes is past the " + string(ceiling()) + "-byte ceiling")
        end if
        ignored = c.write(pack(">I", [n]) + b)
        return nothing
    end function

    ' The risky read is kept in a frame OF ITS OWN, because `on error goto
    ' next` is frame-scoped: a refusal raised while it is armed in the same
    ' frame would be recorded and stepped over rather than raised.
    function _read_bytes( c, n, seconds )
        on error goto next
        b = c.read_exactly(n, seconds)
        if error then
            m = error.message
            error.clear()
            return { ok: false, message: m, bytes: "" }
        end if
        return { ok: true, message: "", bytes: b }
    end function

    function _read_frame( c, seconds, where )
        head = _read_bytes(c, 4, seconds)
        if not head.ok then
            _refuse("UNREACHABLE", "identity: the authority at " + where + " did not answer (" + head.message + ")")
        end if
        n = unpack(">I", head.bytes)[0]
        if n > ceiling() then
            _refuse("TOO_LONG", "identity: a reply frame of " + string(n) + " bytes is past the " + string(ceiling()) + "-byte ceiling")
        end if
        body = _read_bytes(c, n, seconds)
        if not body.ok then
            _refuse("UNREACHABLE", "identity: the authority at " + where + " answered part of a frame and stopped (" + body.message + ")")
        end if
        return deserialize(body.bytes)
    end function

    function _refuse( failure, message )
        error { message: message, source: "identity", failure: failure }
    end function

end library
