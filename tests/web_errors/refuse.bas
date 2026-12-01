' The error options' load-time refusals, reported together.
server a( port: 1, branding: { title: "A", colour: "red" } )
    get "/x"( req )
        return 0
    end get
end server
server b( port: 1, branding: { accent: "red; background: url(x)" } )
    get "/x"( req )
        return 0
    end get
end server
server c( port: 1, error_pages: { "302": "a.html", "nope": "b.html" } )
    get "/x"( req )
        return 0
    end get
end server
server d( port: 1, error_pages: { "404": 7 } )
    get "/x"( req )
        return 0
    end get
end server
server e( port: 1, error_page: "render" )
    get "/x"( req )
        return 0
    end get
end server
