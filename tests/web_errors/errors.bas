' Every error a server makes, in both forms (docs/web_openapi_console_design.md
' §7): an RFC 9457 problem for a program, a page for a browser (Accept names
' text/html), the status kept. Four servers: `plain` (the built-in page, no
' branding), `shop` (a designer's pages with escaped slots), `branded` (the
' built-in page in its branding, each value escaped),
' `coded` (its own error_page, which raises for a 404 so the built-in page --
' never its error_pages, which an error_page takes the place of --
' answers instead). `offline` runs the cases through web.dispatch (errors.out,
' by hand); `serve NAME` listens for the live tiers.
shape item
    id:number
    name:text
end shape

' a status raised from a helper: the document cannot see it, so it is
' answered and warned of, once
function withheld(id)
    error web.problem(451, "item " + string(id) + " is withheld")
end function

server plain( port: 0, timeout: 1 )
    get "/item/{id}"( req, id:number ):item
        if id = 410 then
            error web.problem(410, "item 410 was withdrawn")
        end if
        if id = 404 then
            error web.problem(404, "no item " + string(id))
        end if
        if id = 451 then
            withheld(id)
        end if
        return { id: id, name: "thing " + string(id) }
    end get
    get "/boom"( req )
        error "the handler exploded"
        return { body: "unreachable" }
    end get
end server

server shop( port: 0, timeout: 1,
             error_pages: { "404": "tests/web_errors/404.html", default: "tests/web_errors/default.html" } )
    get "/item/{id}"( req, id:number ):item
        return { id: id, name: "thing" }
    end get
    get "/boom"( req )
        error "the handler exploded"
        return { body: "unreachable" }
    end get
end server

server branded( port: 0, branding: { title: "Shop <Ltd>", logo: "/logo.png?a=1&b=\"2\"", accent: "#0a7" } )
    get "/item/{id}"( req, id:number ):item
        return { id: id, name: "thing" }
    end get
end server

function render_error(req, p)
    if p.status = 404 then
        error "the page renderer exploded"
    end if
    return "<p>coded " + string(p.status) + " " + p.code + "</p>"
end function

server coded( port: 0, timeout: 1, error_page: render_error,
              error_pages: { default: "tests/web_errors/default.html" } )
    get "/item/{id}"( req, id:number ):item
        return { id: id, name: "thing" }
    end get
end server

function ask(sv, method, path, html)
    h = {}
    if html then
        h.accept = "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8"
    end if
    r = web.dispatch(sv, { id: 1, method: method, path: path, query: {}, headers: h, body: "" })
    ' a reference is random: twelve hex digits, read as REF
    body = replace(r.body, regex("[0-9a-f]{12}"), "REF")
    allow = ""
    if has(r.headers, "allow") then
        allow = " allow=" + r.headers["allow"]
    end if
    print sv.name + " " + method + " " + path + (" html" if html else "") + " -> " + string(r.status) + " " + r.headers["content-type"] + allow
    print "  " + replace(body, "\n", "\n  ")
end function

program main( args )
    if count(args) > 1 then
        if args[0] = "serve" then
            sv = plain
            if args[1] = "shop" then
                sv = shop
            else if args[1] = "branded" then
                sv = branded
            else if args[1] = "coded" then
                sv = coded
            end if
            h = web.serve(sv)
            print "PORT " + string(h.port)
            return
        end if
    end if
    for each html in [false, true]
        ask(plain, "GET", "/nope", html)
        ask(plain, "POST", "/item/1", html)
        ask(plain, "GET", "/item/x", html)
        ask(plain, "GET", "/item/404", html)
        ask(plain, "GET", "/boom", html)
    end for
    ask(plain, "GET", "/item/410", false)
    ask(plain, "GET", "/item/451", false)
    ask(plain, "GET", "/item/451", false)
    ask(shop, "GET", "/<script>alert(1)</script>", true)
    ask(shop, "GET", "/item/x", true)
    ask(shop, "GET", "/boom", true)
    ask(shop, "GET", "/item/x", false)
    ask(branded, "GET", "/nope", true)
    ask(coded, "GET", "/nope", true)
    ask(coded, "GET", "/item/x", true)
end program
