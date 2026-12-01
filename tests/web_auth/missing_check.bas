' auth's check naming no function: refused when the server starts.
server m( port: 0, auth: { scheme: "bearer", check: no_such_check } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

program main( args )
    h = web.serve(m)
    print "PORT " + string(h.port)
end program
