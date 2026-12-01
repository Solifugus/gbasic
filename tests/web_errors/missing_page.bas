' A designer's page that is not there is refused when the server starts.
server s( port: 0, error_pages: { "404": "tests/web_errors/no_such_page.html" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server
program main( args )
    h = web.serve(s)
    print "PORT " + string(h.port)
end program
