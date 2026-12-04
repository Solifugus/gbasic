' Handlers written with locks (docs/web_openapi_console_design.md §3.1): each
' parameter after the request filled from the path, the query string or the
' JSON body and converted by its lock; a declared type's answer written as its
' schema says. `offline` runs every case through web.dispatch with no socket
' (typed.out, worked by hand); `serve` listens for the live tier.
shape line_in
    sku:text
    qty:number
end shape

shape invoice_in
    customer:number
    due:date
    note:text = ""
    first:line_in
end shape

shape invoice
    id:number
    customer:number
    total:money(USD)
    due:date
    issued:datetime
    term:duration
    cutoff:time
    status:text = "open"
    memo = nothing
end shape

' every kind a field can be, for the oracle: a body echoed as its answer
shape every_in
    n:number
    yes:boolean
    words:text
    day:date
    at:datetime
    clock:time
    span:duration
    cost:money(USD)
    yen:money(JPY)
    vec:vector(3)
    inner:line_in
    anything = nothing
    later:date = "2026-01-01"
end shape

server billing( port: 0, openapi: { title: "Billing API", version: "1.4.0",
                            description: "Invoices, as the tests know them.",
                            ui: "/docs" } )

    ' Create an invoice.
    post "/invoices"( req, body:invoice_in ):invoice
        return { id: 1042, customer: body.customer, total: "12.125", due: body.due,
                 issued: "2026-11-30 14:02:11", term: "30 days", cutoff: "17:00",
                 memo: { lines: [body.first.sku], note: body.note } }
    end post

    ' One invoice by its number.
    get "/invoices/{id}"( req, id:number, limit:number = 50, paid:boolean = false ):invoice
        if id = 404 then
            error web.problem(404, "no invoice " + string(id))
        end if
        if id = 409 then
            error web.problem(409, "invoice 409 is locked", { field: "id" })
        end if
        if id = 500 then
            return { id: id, total: "1.00" }
        end if
        if id = 501 then
            return { id: id, customer: 1, total: "lots", due: "2026-12-01",
                     issued: "2026-11-30 14:02:11", term: "1 day", cutoff: "09:30" }
        end if
        s = "open"
        if paid then
            s = "paid"
        end if
        return { id: id, customer: limit, total: "1.5", due: "2026-12-01",
                 issued: "2026-11-30 14:02:11", term: "1 week 2 days", cutoff: "09:30",
                 status: s }
    end get

    ' Every kind, echoed.
    put "/every"( req, body:every_in ):every_in
        return body
    end put

    get "/count/{n}"( req, n:number ):number
        return n * 2
    end get

    get "/due/{n}"( req, n:number ):date
        return {date}"2026-12-01" + n * 1 day
    end get

    ' No type declared: the handler answers a response record, as ever.
    get "/plain/{id}"( req, id:number, who )
        return { body: "id " + string(id * 2) + " for " + who }
    end get

    get "/files/{rest...}"( req, rest:text ):text
        return "file " + rest
    end get

    ' An untyped handler is untouched.
    get "/old/{id}"( req )
        return { body: "old " + req.params.id }
    end get

    ' what a handler is given when a body carries fields its shape does not
    ' name (§5.2 question 8): only the shape's, nested ones too
    post "/lines"( req, body:invoice_in ):text
        return join(keys(body), ",") + " / " + join(keys(body.first), ",")
    end post
end server

function show(r)
    print string(r.status) + " " + string(r.headers["content-type"]) + " " + r.body
end function

' a 500's whole body, its reference (random) read as REF
function show_500(r)
    p = decode(r.body)
    ref = right(p.detail, 12)
    print string(r.status) + " " + r.headers["content-type"] + " " + replace(r.body, ref, "REF")
end function

function ask(method, path, query, body)
    show(web.dispatch(billing, { id: 1, method: method, path: path, query: query,
                                 headers: {}, body: body }))
end function

function first_line_good(due)
    return "{\"customer\": 88, \"due\": \"" + due + "\", \"first\": {\"sku\": \"a-1\", \"qty\": 2}}"
end function

program main( args )
    if count(args) > 0 then
        if args[0] = "serve" then
            h = web.serve(billing)
            print "PORT " + string(h.port)
            return
        end if
        if args[0] = "document" then
            print json_encode(web.openapi(billing))
            return
        end if
    end if
    ask("GET", "/invoices/7", {}, "")
    ask("GET", "/invoices/7", { limit: "3", paid: "true" }, "")
    ask("GET", "/invoices/abc", {}, "")
    ask("GET", "/invoices/7", { limit: "x" }, "")
    ask("GET", "/invoices/7", { paid: "maybe" }, "")
    ask("GET", "/invoices/404", {}, "")
    ask("GET", "/invoices/409", {}, "")
    r = web.dispatch(billing, { id: 1, method: "GET", path: "/invoices/500", query: {}, headers: {}, body: "" })
    show_500(r)
    r = web.dispatch(billing, { id: 1, method: "GET", path: "/invoices/501", query: {}, headers: {}, body: "" })
    show_500(r)
    ask("GET", "/count/21", {}, "")
    ask("GET", "/due/3", {}, "")
    ask("GET", "/plain/21", { who: "ann" }, "")
    ask("GET", "/plain/21", {}, "")
    ask("GET", "/files/a/b.txt", {}, "")
    ask("GET", "/old/5", {}, "")
    ask("POST", "/invoices", {}, first_line_good("2026-12-01"))
    ask("POST", "/invoices", {}, first_line_good("2026-13-01"))
    ' what the lock alone would convert, and the published schema refuses
    ask("POST", "/invoices", {}, first_line_good("2026-12-1"))
    ask("POST", "/invoices", {}, "{\"customer\": \"88\", \"due\": \"2026-12-01\", \"first\": {\"sku\": \"a\", \"qty\": 2}}")
    ask("POST", "/invoices", {}, "{\"customer\": 88, \"due\": \"2026-12-01\", \"first\": {\"sku\": \"a\", \"qty\": \"z\"}}")
    ask("POST", "/invoices", {}, "{\"customer\": 88, \"due\": \"2026-12-01\", \"extra\": 1, \"first\": {\"sku\": \"a\", \"qty\": 2}}")
    ' extra fields, at the top and inside `first`, dropped; sent twice, said once each
    extras = "{\"customer\": 88, \"v2\": true, \"due\": \"2026-12-01\", \"first\": {\"sku\": \"a\", \"colour\": \"red\", \"qty\": 2}, \"extra\": [1]}"
    ask("POST", "/lines", {}, extras)
    ask("POST", "/lines", {}, extras)
    ask("POST", "/invoices", {}, "{\"customer\": 88, \"first\": {\"sku\": \"a\", \"qty\": 2}}")
    ask("POST", "/invoices", {}, "{\"customer\": 88, \"due\": \"2026-12-01\", \"first\": {\"qty\": 2}}")
    ask("POST", "/invoices", {}, "{\"customer\": 88, \"due\": \"2026-12-01\", \"first\": 7}")
    ask("POST", "/invoices", {}, "[1, 2]")
    ask("POST", "/invoices", {}, "not json")
    ask("POST", "/invoices", {}, "")
    ask("POST", "/invoices", {}, "{\"customer\": null, \"due\": \"2026-12-01\", \"first\": {\"sku\": \"a\", \"qty\": 2}}")
end program
