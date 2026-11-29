' gsql.query(db, q, params, { columns: true }) (columnar §8.5, increment 4)
' against the same query's rows: random tables holding every kind of column
' G-SQL keeps (numbers exact, decimal and double; integers; text; booleans;
' money of one currency and of any; dates, times, datetimes; durations;
' records; vectors), nulls anywhere, sometimes more rows than one batch, and
' for each query the frame's fields held to the rows' values gathered by
' column: in the result's order, each the column `column()` makes of them when
' it makes one and their array when not, as serialize's bytes; then a
' condition on the frame against the same condition on the rows. Prints a
' census, a count and every difference.
' usage: gbasic query_columns_test.bas DIR SEED ROUNDS
load gsql

function next_state(s)
    return mod(s * 1103515245 + 12345, 2147483648)
end function

' a value for column `kind` from state s, or unknown now and then
function a_value(s, kind, id)
    k = mod(s, 11)
    r = mod(floor(s / 16), 100000)
    if k = 0 then
        return unknown
    end if
    if kind = "n" then
        if k < 4 then
            return r - 50000
        else if k < 7 then
            return number(string(mod(r, 1000)) + "." + string(mod(r, 97)))
        end if
        return r / 7
    else if kind = "i" then
        return r - 500
    else if kind = "s" then
        return ["West", "East", "North", "", "a'b", "ü"][mod(r, 6)]
    else if kind = "b" then
        return mod(r, 2) = 0
    else if kind = "m" then
        return {USD}(r / 100)
    else if kind = "mm" then
        if k = 10 then
            return {EUR}(r / 100)
        end if
        return {USD}(r / 100)
    else if kind = "d" then
        return {date}"2026-01-01" + {duration}(string(mod(r, 400)) + " days")
    else if kind = "t" then
        return {time}(right(string(100 + mod(r, 24)), 2) + ":" + right(string(100 + mod(r, 60)), 2) + ":00")
    else if kind = "dt" then
        return {datetime}"2026-03-01 00:00:00" + {duration}(string(mod(r, 90000)) + " minutes")
    else if kind = "du" then
        return {duration}(string(mod(r, 50)) + " days")
    else if kind = "r" then
        return { a: mod(r, 5), id: id }
    end if
    return vector([mod(r, 9), 1, mod(r, 4) / 2])
end function

function same(a, b)
    return serialize(a) = serialize(b)
end function

' the rows' values of field k, as `column()` would pack them
function packed_or_array(rows, k)
    out = []
    for each row in rows
        append(out, row[k])
    next
    c = try column(out)
    if is_nothing(c) then
        return out
    end if
    return c
end function

function frame_rows_kept(f, which, x)
    on error goto next
    k = nothing
    if which = 0 then
        k = f[.n > x]
    else if which = 1 then
        k = f[.s = "West" or .b]
    else
        k = f[not (.i < x), .m > {USD}10]
    end if
    if error then
        return "REFUSED " + error.message
    end if
    return [array(k.id), array(k.n), array(k.s), array(k.m)]
end function

function rows_kept(rows, which, x)
    on error goto next
    k = nothing
    if which = 0 then
        k = rows[.n > x]
    else if which = 1 then
        k = rows[.s = "West" or .b]
    else
        k = rows[not (.i < x), .m > {USD}10]
    end if
    if error then
        return "REFUSED " + error.message
    end if
    out = [[], [], [], []]
    for each r in k
        append(out[0], r.id)
        append(out[1], r.n)
        append(out[2], r.s)
        append(out[3], r.m)
    next
    return out
end function

program main(args)
    on warning ignore
    db = gsql.connect(args[0], { create: true, wait: 600 })
    s = number(args[1])
    rounds = number(args[2])
    kinds = ["n", "i", "s", "b", "m", "mm", "d", "t", "dt", "du", "r", "v"]
    census = { columns: 0, arrays: 0, empty: 0, batches: 0, queries: 0, absent: 0 }
    checks = 0
    bad = 0
    for round = 1 to rounds
        gsql.exec(db, "drop table if exists t")
        gsql.exec(db, "create table t (id integer primary key, n number, i integer, s text, b boolean, m money(USD), mm money, d date, t time, dt datetime, du duration, r record, v vector(3))")
        s = next_state(s)
        count = mod(s, 40)
        if mod(round, 5) = 0 then
            count = 500 + mod(s, 700)
        end if
        rows = []
        for id = 1 to count
            row = { id: id }
            for each k in kinds
                s = next_state(s)
                row[k] = a_value(s, k, id)
            next
            append(rows, row)
        next
        if count > 0 then
            gsql.insert(db, "t", rows)
        end if
        s = next_state(s)
        x = mod(s, 1000) - 500
        queries = [
            { q: "select * from t order by id", p: [] },
            { q: "select id, n, s, m from t where i > :lo order by id", p: { lo: x } },
            { q: "select s, count(*) as c, sum(n) as total, max(d) as last from t group by s order by s", p: [] },
            { q: "select id, n * 2 as n2, m + m as m2, case when b then d end as maybe_d, coalesce(s, 'none') as s from t order by id", p: [] },
            { q: "select id, mm from t where id > $1 order by id", p: [count - 3] },
            { q: "select * from t where id < 0", p: [] }
        ]
        for each qp in queries
            census.queries += 1
            want_rows = db.query(qp.q, qp.p)
            f = db.query(qp.q, qp.p, { columns: true })
            names = []
            for each c in db.columns(qp.q, qp.p)
                append(names, c.name)
            next
            checks += 1
            if not same(db.query(qp.q, qp.p, { columns: false }), want_rows) then
                bad += 1
                print "DIFF round " + string(round) + " " + qp.q + ": columns: false is not the rows"
            end if
            checks += 1
            if not same(keys(f), names) then
                bad += 1
                print "DIFF round " + string(round) + " " + qp.q + ": fields " + string(keys(f)) + " against " + string(names)
                continue
            end if
            if len(want_rows) = 0 then
                census.empty += 1
            end if
            if len(want_rows) > 500 then
                census.batches += 1
            end if
            for each k in names
                want = packed_or_array(want_rows, k)
                checks += 1
                if type(want) = "column" then
                    census.columns += 1
                else
                    census.arrays += 1
                end if
                if type(f[k]) != type(want) or not same(f[k], want) then
                    bad += 1
                    print "DIFF round " + string(round) + " " + qp.q + " field " + k + ": " + type(f[k]) + " " + string(f[k]) + " against " + type(want) + " " + string(want)
                end if
            next
        next
        for each row in rows
            for each k in kinds
                if is_unknown(row[k]) then
                    census.absent += 1
                end if
            next
        next

        ' a frame's conditions against the rows'
        all = db.query("select * from t order by id", [])
        f = db.query("select * from t order by id", [], { columns: true })
        for which = 0 to 2
            checks += 1
            want = rows_kept(all, which, x)
            got = frame_rows_kept(f, which, x)
            if not same(got, want) then
                bad += 1
                print "DIFF round " + string(round) + " condition " + string(which) + ": " + string(got) + " against " + string(want)
            end if
        next
    next
    print "census " + string(census)
    print "checks " + string(checks) + ", " + string(bad) + " differences"
end program
