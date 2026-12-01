' Swagger UI in a server's branding, at paths of its own: the header above
' Swagger's layout, the title escaped, the accent on the page.
server branded( port: 0,
                openapi: { title: "Ledger", version: "2.0.0", path: "/api/spec.json", ui: "/api/docs" },
                branding: { title: "Acme <b>&</b> Co", logo: "/logo.png", accent: "#c0392b" } )

    ' The balance of one account.
    get "/accounts/{id}"( req, id:number ):number
        return id * 100
    end get

end server

program main( args )
    h = web.serve(branded)
    print "PORT " + string(h.port)
end program
