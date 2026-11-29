' gsql.query's `{ columns: true }` by hand: the frame of a small table, each
' answer written out, every form of the call (text, a block alone, a block on
' a connection, a path, a method), and each refusal beside the call that
' works. Self-checking; run by tests/run_gsql_module.sh (tier columns).
' usage: gbasic query_columns_hand.bas DIR
load gsql

function check(label, got, want)
    tally.checks = tally.checks + 1
    if type(got) = type(want) and string(got) = string(want) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + " (" + type(got) + "), want " + string(want) + " (" + type(want) + ")"
    end if
    return nothing
end function

function refusal(f)
    on error goto next
    x = f()
    if error then
        return error.message
    end if
    return "no refusal"
end function

function misplaced()
    return held.db.query("select id from t", { columns: true })
end function

function misplaced_block()
    return gsql.query(held.ids, { columns: true })
end function

function unknown_option()
    return held.db.query("select id from t", [], { column: true })
end function

function not_a_record()
    return held.db.query("select id from t", [], true)
end function

function not_true()
    return held.db.query("select id from t", [], { columns: "yes" })
end function

function too_many()
    return held.db.query("select id from t", [], { columns: true }, 4)
end function

database shop( file: "hand.gsql", create: true )
sql ids on shop
    select id from t order by id
end sql
sql above on shop
    select id, name from t where id > :lo order by id
end sql

program main(args)
    tally = { checks: 0, mismatches: 0 }
    db = gsql.connect(args[0], { create: true, wait: 600 })
    held = { db: db, ids: ids }
    gsql.exec(db, "create table t (id integer primary key, name text, amt money(USD), mixed money, d date, ok boolean, x number, du duration)")
    db.insert("t", [{ id: 1, name: "a", amt: {USD}12.50, mixed: {USD}1, d: {date}"2026-01-05", ok: true, x: 1.5, du: {duration}"3 days" },
                    { id: 2, amt: {USD}3, mixed: {EUR}5, d: {date}"2026-02-01", ok: false, x: 2 },
                    { id: 3, name: "c", x: 7, du: {duration}"1 day" }])
    f = db.query("select * from t order by id", [], { columns: true })
    check("the fields, in the select list's order", keys(f), ["id", "name", "amt", "mixed", "d", "ok", "x", "du"])
    check("an integer column", array(f.id), [1, 2, 3])
    check("  is a column", type(f.id), "column")
    check("text with a null", array(f.name), ["a", unknown, "c"])
    check("money of one currency", array(f.amt), [{USD}12.50, {USD}3, unknown])
    check("  is a column", type(f.amt), "column")
    check("money in two currencies stays an array", type(f.mixed), "array")
    check("  holding both", string(f.mixed), "[1.00,5.00,unknown]")
    check("dates", type(f.d), "column")
    check("booleans", array(f.ok), [true, false, unknown])
    check("numbers keep exactness", array(f.x), [1.5, 2, 7])
    check("durations are no column's: an array", type(f.du), "array")
    check("a frame: a condition in brackets", array(f[.amt > {USD}5].id), [1])
    check("a column at a time: arithmetic", array(f.x * 2), [3.0, 4, 14])
    check("no rows: each field an empty column", db.query("select id, name from t where id > 9", [], { columns: true }), { id: column([]), name: column([]) })
    check("with :name parameters", array(db.query("select id from t where id > :lo", { lo: 1 }, { columns: true }).id), [2, 3])
    check("with $1 parameters", array(db.query("select id from t where id > $1", [2], { columns: true }).id), [3])
    check("columns: false is the rows", db.query("select id from t order by id", [], { columns: false }), db.query("select id from t order by id"))
    check("a statement reading :columns takes the record as its values", db.query("select :columns as c", { columns: 5 }), [{ c: 5 }])

    print ""
    print "-- every form of the call"
    check("gsql.query(db, text, [], options)", array(gsql.query(db, "select id from t order by id", [], { columns: true }).id), [1, 2, 3])
    gsql.exec(shop, "create table if not exists t (id integer primary key, name text, amt money(USD), mixed money, d date, ok boolean, x number, du duration)")
    gsql.exec(shop, "delete from t")
    shop.insert("t", [{ id: 4, name: "d" }, { id: 5, name: "e" }])
    check("a block alone", array(gsql.query(ids, {}, { columns: true }).id), [4, 5])
    check("a block with its values", array(gsql.query(above, { lo: 4 }, { columns: true }).name), ["e"])
    check("a block on a connection", array(gsql.query(shop, above, { lo: 0 }, { columns: true }).id), [4, 5])
    check("the method form", array(shop.query(ids, {}, { columns: true }).id), [4, 5])
    check("a path", array(db.t[.id > 1].query({}, { columns: true }).id), [2, 3])

    print ""
    print "-- refusals, each beside the call that works above"
    check("options in the parameters' place", refusal(misplaced), "gsql.query: this record is in the parameters' place, and the statement reads no :columns; options come after the parameters, as in gsql.query(db, statement, [], { columns: true })")
    check("  and for a block", refusal(misplaced_block), "gsql.query: this record is in the parameters' place, and the statement reads no :columns; options come after the parameters, as in gsql.query(block, {}, { columns: true })")
    check("an unknown option", refusal(unknown_option), "gsql.query: unknown option 'column' (the options are: columns)")
    check("options not a record", refusal(not_a_record), "gsql.query's options must be a record, such as { columns: true }, not boolean")
    check("columns not true or false", refusal(not_true), "gsql.query: columns must be true or false")
    check("an argument past the options", refusal(too_many), "gsql.query expects a connection, a statement, and optionally its parameters and then a record of options")

    print "ok " + string(tally.checks) + " checks, " + string(tally.mismatches) + " mismatches"
end program
