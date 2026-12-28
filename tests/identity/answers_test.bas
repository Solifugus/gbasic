' ONE PROGRAM, THREE CONFIGURATIONS, NO REBUILD (docs/identity_1_1_design.md
' §9a, §12's `configured` tier).
'
' This file never names a transport, a socket or a store. It is the whole
' claim: the same compiled application changes deployment mode by editing a
' configuration file, which matters most for an executable `gbasic --build`
' made, since that carries the program's text and a mode written in source
' would be a mode frozen into the binary.
'
' The transport goes to standard error for the same reason it does in
' modes_test: it is the one thing that is SUPPOSED to differ between the runs,
' so it must not be in the transcript the runner compares.
'
'   gbasic answers_test.bas CONFIG
load identity as id

program main( args )
    auth = id.authority({ config: args[0] })
    c = id.capabilities(auth)
    print to error "transport: " + c.transport + " (" + auth.source + ")"
    print "interface " + string(c.interface)
    print "providers " + join(c.providers, ",")
    print "issues_tokens " + string(c.issues_tokens)
    print "health " + string(id.health(auth).ok)
    ignored = id.release(auth)
end program
