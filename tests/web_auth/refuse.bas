' auth:'s refusals, all at load time, nothing run.
function who_is(req)
    return nothing
end function

server a( port: 0, auth: { scheme: "oauth", check: who_is } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server b( port: 0, auth: { check: who_is } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server c( port: 0, auth: { scheme: "bearer" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server d( port: 0, auth: { scheme: "cookie", check: who_is } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server e( port: 0, auth: { scheme: "bearer", check: "who_is" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server f( port: 0, auth: { scheme: "bearer", check: who_is, realm: "x" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server g( port: 0 )
    get "/x"( req ) public
        return { body: "x" }
    end get
end server

server h( port: 0, auth: { scheme: "basic", check: who_is, cookie: "s" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server i( port: 0, openapi: { public: "no" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

program main( args )
    print "ran"
end program
