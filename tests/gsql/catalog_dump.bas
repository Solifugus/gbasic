' For tests/gsql/catalog_oracle.py: runs schema_N.sql in a new G-SQL database
' and writes what the catalog answers as gsql_N.json, for each N in DIR.
' usage: gbasic catalog_dump.bas DIR
load gsql

program main(args)
    dir = args[0]
    n = 0
    while exists({file}(dir + "/schema_" + string(n) + ".sql"))
        db = gsql.connect(dir + "/db_" + string(n) + ".gsql", { create: true })
        for each s in split(read({file}(dir + "/schema_" + string(n) + ".sql")), "\n")
            if s != "" then
                r = db.exec(s)
            end if
        next
        answer = { tables: db.tables(), columns: db.columns({}), pkeys: db.primary_keys(),
                   fkeys: db.foreign_keys(), indexes: db.indexes() }
        w = write({file}(dir + "/gsql_" + string(n) + ".json"), json_encode(answer))
        c = db.close()
        n = n + 1
    end while
    print "dumped " + string(n)
end program
