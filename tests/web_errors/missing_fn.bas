' An error_page naming no declared function is refused when the server starts.
server s( port: 0, error_page: no_such_renderer )
    get "/x"( req )
        return { body: "x" }
    end get
end server
program main( args )
    h = web.serve(s)
    print "PORT " + string(h.port)
end program
