' The `openapi:` head option's own refusals: an unknown word, a word that is
' not text, a path that is not a path.
server a( port: 1, openapi: { title: "A", colour: "blue" } )
    get "/x"( req )
        return 0
    end get
end server
server b( port: 1, openapi: { version: 2 } )
    get "/x"( req )
        return 0
    end get
end server
server c( port: 1, openapi: { path: "docs.json" } )
    get "/x"( req )
        return 0
    end get
end server
server d( port: 1, openapi: "yes" )
    get "/x"( req )
        return 0
    end get
end server
