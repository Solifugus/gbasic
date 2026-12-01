' The same after a declared answer type.
server s( port: 0 )
    get "/x"( req ):number open
        return 1
    end get
end server
