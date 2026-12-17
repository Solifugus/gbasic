' A DRAIN THAT CANNOT FINISH, which is the only way to reach §5's middle row.
' The handler takes the request and never answers it, so the server still has
' work in flight when the stop arrives and the drain waits for something that
' will never come. Without a bounded drain this program ran for ever; with one
' it ends when its grace period expires, with the status that says so.
load webserver

program main( args )
    server = webserver.listen(0)
    print "PORT " + string(server.port)
    watch(server.requests)
        while count(server.requests) > 0
            req = take_first(server.requests)
            print "GOT " + req.path
            ' deliberately never answered
        end while
    end watch
end program
