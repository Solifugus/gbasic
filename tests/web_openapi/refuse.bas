' Every load-time refusal of a handler's parameters (srv_check_params): the
' validation pass reports them all, so one parse exercises the list.
shape thing
    a:number
end shape
server bad( port: 1 )
    get "/a/{id}"( req:number )
        return 0
    end get
    get "/b/{id}"( req = 3 )
        return 0
    end get
    get "/c/{id}"( req, id:number = 4 )
        return 0
    end get
    get "/d/{id}"( req, id:thing )
        return 0
    end get
    get "/e"( req, body:thing )
        return 0
    end get
    post "/f"( req, q:thing )
        return 0
    end post
    stream "/g"( req ):thing
        return 0
    end stream
    stream "/h"( req, n:number )
        return 0
    end stream
    get "/i"( )
        return 0
    end get
end server
