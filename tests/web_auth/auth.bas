' auth: { scheme, check } (docs/web_openapi_console_design.md §6.4, §11):
' every route answered only for a request the check names a principal for,
' the handler run with principal(p); a route marked `public` for anyone.
' `offline` runs each case through web.dispatch (auth.out, worked by hand).
shape invoice_in
    customer:number
end shape

' The bearer token's principal, or nothing: a token is a user here.
function who_is(req)
    h = req.headers
    given = has(h, "authorization")
    if not given then
        return nothing
    end if
    if h.authorization = "Bearer ann-token" then
        return { user: "ann", role: "clerk" }
    end if
    if h.authorization = "Bearer boom" then
        error "the token store is down"
    end if
    if h.authorization = "Bearer text" then
        return "ann"
    end if
    if h.authorization = "Bearer revoked" then
        return false
    end if
    return nothing
end function

server books( port: 0, auth: { scheme: "bearer", check: who_is },
              openapi: { title: "Books", version: "1.0.0" } )

    ' Is the service up?
    get "/health"( req ) public
        return { body: "ok" }
    end get

    ' Who am I?
    get "/me"( req )
        p = principal()
        return { body: "you are " + p.user + ", a " + p.role }
    end get

    ' An invoice, created.
    post "/invoices"( req, body:invoice_in ):number
        p = principal()
        return body.customer
    end post

    get "/count/{n}"( req, n:number ):number public
        return n * 2
    end get

    ' The day's events, for whoever is logged in.
    stream "/events"( req )
        p = principal()
        print "stream for " + p.user
        return 0
    end stream

    root "tests/web_auth/files"

end server

function show(r)
    challenge = ""
    asked = has(r.headers, "www-authenticate")
    if asked then
        challenge = " [" + r.headers["www-authenticate"] + "]"
    end if
    has_body = has(r, "body")
    if has_body then
        print string(r.status) + challenge + " " + r.body
    else
        print string(r.status) + challenge + " a file"
    end if
end function

function ask(method, path, token, body)
    h = {}
    if token != "" then
        h.authorization = "Bearer " + token
    end if
    show(web.dispatch(books, { id: 1, method: method, path: path, query: {},
                               headers: h, body: body }))
end function

program main( args )
    if count(args) > 0 then
        if args[0] = "serve" then
            h = web.serve(books)
            print "PORT " + string(h.port)
            return
        end if
        if args[0] = "document" then
            print json_encode(web.openapi(books))
            return
        end if
    end if
    ask("GET", "/health", "", "")
    ask("GET", "/me", "", "")
    ask("GET", "/me", "wrong", "")
    ask("GET", "/me", "ann-token", "")
    ' false is a refusal, as nothing and unknown are
    ask("GET", "/me", "revoked", "")
    ' a stranger is told 401, never how the body would have been read
    ask("POST", "/invoices", "", "not json")
    ask("POST", "/invoices", "ann-token", "not json")
    ask("POST", "/invoices", "ann-token", "{\"customer\": 7}")
    ask("GET", "/count/21", "", "")
    ask("GET", "/count/x", "", "")
    ' a missing route is still a 404, the wrong verb a 405, logged in or not
    ask("GET", "/nope", "", "")
    ask("DELETE", "/me", "", "")
    ' a check that raises is a 500 with its reference on stderr; one that
    ' answers something not a record is a 500 too, saying what a principal is
    r = web.dispatch(books, { id: 1, method: "GET", path: "/me", query: {}, headers: { authorization: "Bearer boom" }, body: "" })
    print string(r.status) + " " + replace(r.body, right(decode(r.body).detail, 12), "REF")
    r = web.dispatch(books, { id: 1, method: "GET", path: "/me", query: {}, headers: { authorization: "Bearer text" }, body: "" })
    print string(r.status) + " " + replace(r.body, right(decode(r.body).detail, 12), "REF")
    ' a stream opens only for a login; a server's files are behind it too
    ask("GET", "/events", "", "")
    ask("GET", "/secret.txt", "", "")
    ask("GET", "/secret.txt", "ann-token", "")
    ' the documentation is public by default
    r = web.dispatch(books, { id: 1, method: "GET", path: "/openapi.json", query: {}, headers: {}, body: "" })
    print string(r.status) + " the document"
    print "principal outside: " + string(principal())
end program
