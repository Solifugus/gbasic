' The catalog (2026-11-29, Studio's schema browser): db.tables(),
' db.columns({ table }), db.primary_keys, db.foreign_keys, db.indexes, as
' ODBC's catalog calls answer, under ODBC's column names, with `nothing` where
' there is none. Every answer written here by hand. Run by
' tests/run_gsql_module.sh with GSQL_DIR an empty directory.
load gsql

checks = { n: 0, bad: 0 }

function check(label, got, want)
    checks.n = checks.n + 1
    if type(got) = type(want) and string(got) = string(want) then
        return nothing
    end if
    checks.bad = checks.bad + 1
    print "MISMATCH " + label + ": got " + type(got) + " " + string(got) + ", want " + type(want) + " " + string(want)
    return nothing
end function

function refusal(db, verb, options)
    on error goto next
    if verb = "tables" then
        r = db.tables(options)
    else if verb = "columns" then
        r = db.columns(options)
    else
        r = db.foreign_keys(options)
    end if
    if error then
        return error.message
    end if
    return "no refusal"
end function

function pick(rows, field)
    out = []
    for each r in rows
        append(out, r[field])
    next
    return out
end function

dir = env("GSQL_DIR")
db = gsql.connect(dir + "/catalog.gsql", { create: true })
check("an empty database has no tables", db.tables(), [])
check("nor columns", db.columns({}), [])
check("nor keys", db.foreign_keys(), [])

r = db.exec("create table customer (id integer primary key, name text not null, city text default 'Rome', credit money(USD) default 0)")
r = db.exec("create table invoice (id integer serial primary key, customer integer not null references customer on delete cascade, total money(USD), at date, e vector(3))")
r = db.exec("create table line (invoice integer, n integer, item text, primary key (invoice, n), foreign key (invoice) references invoice (id))")
r = db.exec("create table nokey (a text)")
r = db.exec("create unique index by_name on customer (name)")
r = db.exec("create index by_at on invoice (at desc, total)")
r = db.exec("create view big as select * from invoice")

t = db.tables()
check("tables then views, each with its type", pick(t, "TABLE_NAME"), ["customer", "invoice", "line", "nokey", "big"])
check("TABLE_TYPE", pick(t, "TABLE_TYPE"), ["TABLE", "TABLE", "TABLE", "TABLE", "VIEW"])
check("a G-SQL database has no catalog", t[0].TABLE_CAT, nothing)
check("nor schema", t[0].TABLE_SCHEM, nothing)
check("one table by name", pick(db.tables({ table: "line" }), "TABLE_NAME"), ["line"])
check("its name as an unquoted SQL name is, case folded", len(db.tables({ table: "LINE" })), 1)
check("a table there is none of", db.tables({ table: "nosuch" }), [])

c = db.columns({ table: "customer" })
check("columns in order", pick(c, "COLUMN_NAME"), ["id", "name", "city", "credit"])
check("ORDINAL_POSITION from 1", pick(c, "ORDINAL_POSITION"), [1, 2, 3, 4])
check("TYPE_NAME as the DDL spells it", pick(c, "TYPE_NAME"), ["INTEGER", "TEXT", "TEXT", "MONEY(USD)"])
check("a key and NOT NULL are not nullable", pick(c, "NULLABLE"), [0, 0, 1, 1])
check("IS_NULLABLE", pick(c, "IS_NULLABLE"), ["NO", "NO", "YES", "YES"])
check("COLUMN_DEF is the default's SQL", c[2].COLUMN_DEF, "'Rome'")
check("a money default, as its literal", c[3].COLUMN_DEF, "CAST('0' AS MONEY(USD))")
check("no default is nothing", c[1].COLUMN_DEF, nothing)
ic = db.columns({ table: "invoice" })
check("SERIAL is said", ic[0].GENERATED, "SERIAL")
check("and a serial column is not nullable", ic[0].NULLABLE, 0)
check("a vector's dimension", ic[4].TYPE_NAME, "VECTOR(3)")
check("every table's columns", len(db.columns({})), 4 + 5 + 3 + 1)
check("the query form still describes a query", db.columns("select 1 as x"), [{ name: "x", kind: "any" }])

k = db.primary_keys({ table: "line" })
check("a composite key in its order", pick(k, "COLUMN_NAME"), ["invoice", "n"])
check("KEY_SEQ", pick(k, "KEY_SEQ"), [1, 2])
check("a table with no key has none", db.primary_keys({ table: "nokey" }), [])
check("every table's keys", len(db.primary_keys()), 1 + 1 + 2)

f = db.foreign_keys()
check("one row a column pair", len(f), 2)
check("the child", pick(f, "FKTABLE_NAME"), ["invoice", "line"])
check("its column", pick(f, "FKCOLUMN_NAME"), ["customer", "invoice"])
check("the parent", pick(f, "PKTABLE_NAME"), ["customer", "invoice"])
check("the parent's key where the key names no column", f[0].PKCOLUMN_NAME, "id")
check("or the column it names", f[1].PKCOLUMN_NAME, "id")
check("ON DELETE CASCADE is SQL_CASCADE (0), else SQL_NO_ACTION (3)", pick(f, "DELETE_RULE"), [0, 3])
check("FK_NAME", f[0].FK_NAME, "invoice_customer_fkey")
check("by the child", pick(db.foreign_keys({ table: "line" }), "PKTABLE_NAME"), ["invoice"])
check("by the parent", pick(db.foreign_keys({ referenced_table: "customer" }), "FKTABLE_NAME"), ["invoice"])

ix = db.indexes()
check("one row an index column", pick(ix, "INDEX_NAME"), ["by_name", "by_at", "by_at"])
check("NON_UNIQUE", pick(ix, "NON_UNIQUE"), [0, 1, 1])
check("ASC_OR_DESC", pick(ix, "ASC_OR_DESC"), ["A", "D", "A"])
check("the columns in the index's order", pick(ix, "COLUMN_NAME"), ["name", "at", "total"])
check("by table", len(db.indexes({ table: "customer" })), 1)

check("a schema refused, naming it", refusal(db, "tables", { schema: "public" }), "gsql.tables: a G-SQL database has no schema; leave `schema` out")
check("an absent catalog is taken, as ODBC code passes it", len(db.tables({ catalog: nothing, table: "line" })), 1)
check("an option misspelt", refusal(db, "columns", { tabel: "x" }), "gsql.columns: unknown option 'tabel' (the options are: table, and catalog and schema left out)")
check("a table named by a number", refusal(db, "foreign_keys", { table: 3 }), "gsql.foreign_keys: `table` is a table's name, as text")
check("the options are a record", refusal(db, "tables", "line"), "gsql.tables takes its options as a record, such as { table: \"invoice\" }, not string")

r = db.exec("drop view big")
check("a view dropped is gone", len(db.tables()), 4)
print "ok " + string(checks.n) + " checks, " + string(checks.bad) + " mismatches"
