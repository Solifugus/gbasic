' run_websocket.sh's stall tier, against tests/websocket/ws_stall.py:
' websocket.receive with no timeout WAITS (a message 31 s late arrives; it
' gave up at 30 s before 2026-12-02), and a timeout INSIDE a frame closes the
' connection, 1006, rather than leave it out of step.
'
'   gbasic ws_stall.bas PORT
load websocket

program main(args)
    base = "ws://127.0.0.1:" + args[0]
    late = websocket.connect(base + "/late")
    ev = websocket.receive(late)
    print "late: " + ev.kind + " " + ev.data
    stalled = websocket.connect(base + "/stall")
    ev = websocket.receive(stalled, 1)
    print "stalled: " + ev.kind + " " + string(ev.code) + " " + ev.reason
    ev = websocket.receive(stalled, 1)
    print "after: " + ev.kind
end program
