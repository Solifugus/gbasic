' run_postgres.sh: pg.connect to an address that drops packets gives up at
' the default 30 s connect timeout (libpq has none: about 130 s here before
' 2026-12-02), or at a program's own.
load pg
program main(args)
    options = { host: "10.255.255.1", database: "x" }
    if len(args) > 0 then
        options.connect_timeout = number(args[0])
    end if
    db = try pg.connect(options)
    print error.message
end program
