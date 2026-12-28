' The authority as a process (docs/identity_1_1_design.md §4, §9c).
'
' THIS IS THE WHOLE SERVICE. Everything it does is `identity_service.serve`,
' which is the point: the service and the embedded authority are the same
' authority, reached through the same dispatch table, so there is no
' service-side implementation to keep in step with an embedded one.
'
'   gbasic service_main.bas CONFIG READY [STOP_AFTER]
'
' READY is a file the service writes the socket path into once it is listening,
' so a caller waits for the FACT of the socket rather than sleeping and hoping.
' STOP_AFTER is a ceiling in seconds, so a service a test started can never
' outlive the test; the ordinary stop is SIGTERM, which `serve` turns into an
' orderly one through `watch(process.stopping)`.
'
' `gbasic --build service_main.bas -o g-integratord` makes this an executable
' carrying its own libraries, which is the deployment §9a describes: the same
' binary, a different configuration, no recompile.
load identity_service as svc

program main( args )
    seconds = 600
    if len(args) > 2 then
        seconds = number(args[2])
    end if
    exit(svc.serve({ config: args[0], ready: args[1], stop_after: seconds }))
end program
