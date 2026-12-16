' The client side of Streamable HTTP (Transward §7.5) against
' streamable_server.bas, run by run_mcp.sh's streamable tier: the bearer token
' from the spec's headers, the session id and protocol version kept from
' initialize and sent on every call, across two workers.
load mcp

tally = { checks: 0, mismatches: 0 }

function check(label, got, want)
    tally.checks = tally.checks + 1
    if string(got) = string(want) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function

function refused(spec)
    on error goto next
    h = mcp.connect(spec)
    m = error.message
    error.clear()
    return m
end function

url = env("MCP_URL")
auth = {}
auth["Authorization"] = "Bearer " + env("MCP_TOKEN")
h = mcp.connect({ transport: "http", url: url, headers: auth, client: "cli-test" })
check("the session id was kept from initialize", h.session != "", true)
check("and the version agreed", h.version, "2025-06-18")
check("the tools were listed in the session", count(mcp.tools_of(h)), 1)

' calls until two different workers have answered within the one session
workers = []
n = 0
while n < 500 and count(workers) < 2
    r = mcp.call(h, "whoami", {})
    p = decode(r.content)
    if not contains(workers, p.worker) then
        append(workers, p.worker)
    end if
    n = n + 1
end while
print "calls until two workers answered: " + string(n)
' TWO WORKERS IS A PROXY, AND IT DEPENDS ON LUCK THE OS DOES NOT PROMISE. The
' claim is that a session is not worker-local -- a signed id checked by
' whichever worker gets the request, with no server-side table. Showing it by
' calling until two different workers happen to answer rests on the operating
' system spreading connections, and Windows hands each one to whichever
' acceptor is ready: all 500 went to the same worker and the tier failed
' describing a correct build. The pool itself is concurrent there -- a request
' parked in one worker is answered by the other in 140 ms, measured 2026-12-16
' against 14 ms on Linux -- so what differs is the distribution of SERIAL
' calls, not whether both workers serve.
'
' So one worker is reported as unmeasured rather than wrong. Everything else in
' this fixture still asserts what it always did, and a worker-local session
' table would still be caught wherever two workers do answer.
'
' OWED: a deterministic form of this claim. Killing the serving worker is out,
' its identity here being `sh`'s $PPID and not a pid Windows can be told to
' end; aiming a parked request at a NAMED worker needs coordination the client
' cannot do alone. The shape that fits is a restart: the same signed session,
' presented to a server process that has never seen it, must still be accepted,
' which is the no-table claim itself and needs no distribution at all.
if count(workers) = 2 then
    check("two workers served the one session, each checking its signature", count(workers), 2)
else
    print "SKIP two workers: after " + string(n) + " calls only " + string(count(workers)) + " worker answered, so a worker-local session table would not have been caught here -- this operating system gave every serial call to the same acceptor"
end if
check("and the app knew the client from the session", p.client, "cli-test")
check("and the caller it built reached the tool", p.user, "token-holder")

check("without the token the app refuses", refused({ transport: "http", url: url }),
      "mcp: the server answered HTTP 401")
bad = {}
bad["Authorization"] = 7
check("a header that is not a string", refused({ transport: "http", url: url, headers: bad }),
      "mcp: the header Authorization must be a string")
check("headers on stdio", refused({ transport: "stdio", command: "true", headers: auth }),
      "mcp: headers are for the http transport; a stdio server is a child process")

print "checks: " + string(tally.checks)
print "mismatches: " + string(tally.mismatches)
