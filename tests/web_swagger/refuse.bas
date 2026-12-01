' openapi's ui refused where it could never be served.
server a( port: 0, openapi: { ui: "docs" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server b( port: 0, openapi: { ui: "/" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server c( port: 0, openapi: { ui: "/docs/" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server d( port: 0, openapi: { path: "/spec", ui: "/spec" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server e( port: 0, openapi: { ui: 7 } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

program main( args )
    print "ran"
end program
