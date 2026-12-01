' Each scheme as the OpenAPI document names it, and documentation kept behind
' the login when `openapi: { public: false }` says so.
function who_is(req)
    given = has(req.headers, "cookie")
    if given then
        return { user: "ann" }
    end if
    return nothing
end function

server basic_one( port: 0, auth: { scheme: "basic", check: who_is } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server cookie_one( port: 0, auth: { scheme: "cookie", cookie: "session", check: who_is },
                   openapi: { title: "Private", version: "1", public: false, ui: "/docs" } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

server cert_one( port: 0, auth: { scheme: "client_cert", check: who_is } )
    get "/x"( req )
        return { body: "x" }
    end get
end server

function status(sv, path, headers)
    r = web.dispatch(sv, { id: 1, method: "GET", path: path, query: {}, headers: headers, body: "" })
    challenge = ""
    asked = has(r.headers, "www-authenticate")
    if asked then
        challenge = " [" + r.headers["www-authenticate"] + "]"
    end if
    return string(r.status) + challenge
end function

program main( args )
    for each sv in [basic_one, cookie_one, cert_one]
        d = web.openapi(sv)
        print sv.name + ": " + json_encode(d.components.securitySchemes) + " " + json_encode(d.security)
        print "  /x without a login: " + status(sv, "/x", {})
    end for
    print "private document without a login: " + status(cookie_one, "/openapi.json", {})
    print "private Swagger UI without a login: " + status(cookie_one, "/docs", {})
    print "private document with one: " + status(cookie_one, "/openapi.json", { cookie: "session=1" })
end program
