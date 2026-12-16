' A RESPONSE FOR A CLIENT THAT HAS GONE must not end the listener.
'
' The handler answers through a worker, so the answer arrives after the request
' did -- which is the whole point of a pool, and the window in which the peer
' may leave. Here the departure is forced by the request deadline
' (GBASIC_WEBSERVER_TIMEOUT below the tool's own sleep), because that is the one
' way to make it happen on every platform; on Windows an ordinary disconnect
' does it too, since WSAPoll reports POLLHUP for a client polled with events = 0
' while Linux never sees the close at all.
load tools
load webserver

function slow(args)
    sleep(1.5)
    return "answer for " + args.q
end function

function tool_worker(back, ts)
    tools.serve(back, ts)
    return nothing
end function

ts = tools.define("m", [
    { name: "lookup", describe: "slow", params: [
        { name: "q", type: "string", describe: "the query", required: true }],
      reads: [], mutates: [], fn: slow }
])

pending = {}
server = webserver.listen(0)
print "PORT " + string(server.port)
me = self()
handles = [ spawn tool_worker(me, ts) ]
p = tools.pool(handles)
seq = 0

watch(server.requests)
    while count(server.requests) > 0
        req = take_first(server.requests)
        seq = seq + 1
        cid = "c" + string(seq)
        pending[cid] = req.id
        p = tools.send_call(p, tools.request({}, "run", cid, "lookup", { q: req.query.q }))
        print "started " + string(req.id)
    end while
end watch

watch(inbox.messages)
    while count(inbox.messages) > 0
        m = take_first(inbox.messages)
        if tools.is_result(m) then
            ' The client for this id is long gone. Appending its response is
            ' not a mistake -- the handler answered the request it was given --
            ' so nothing here may raise.
            append(server.responses, { id: pending[m.call_id], body: string(m.result.content) })
            print "answered " + string(pending[m.call_id])
        end if
    end while
end watch
