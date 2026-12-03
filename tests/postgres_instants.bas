' run_postgres.sh: a `timestamptz` arrives as the UTC moment it is and an
' `interval` as a duration (docs/compatibility_1_0.md §5.2 question 1, ruled
' 2026-12-02; until then both came back as the server's text). Self-checking:
' each line says ok or what it got.
load pg

function check(name, got, want)
    if got = want then
        print "ok   " + name
    else
        print "FAIL " + name + ": got " + string(got) + ", wanted " + string(want)
    end if
    return nothing
end function

program main(args)
    db = pg.connect({})
    noon = {datetime}"2026-11-10 08:00:00"
    ' one moment, whatever zone the session writes it in; Kolkata's is a half
    ' hour, Lord Howe's (+10:30/+11) too, Kathmandu's a quarter
    for each z in ["UTC", "America/New_York", "Asia/Kolkata", "Asia/Kathmandu", "Australia/Lord_Howe", "Pacific/Kiritimati"]
        done = pg.exec(db, "set timezone = '" + z + "'")
        r = pg.query(db, "select timestamptz '2026-11-10 08:00:00+00' as t")[0]
        check("timestamptz in " + z, r.t, noon)
        check("  is a datetime", type(r.t), "datetime")
    end for
    ' before 1883 New York was on local mean time, an offset with SECONDS
    ' (-04:56:02), which the server writes as such
    done = pg.exec(db, "set timezone = 'America/New_York'")
    r = pg.query(db, "select timestamptz '1800-01-01 00:00:00+00' as t, timestamptz '1800-01-01 00:00:00+00'::text as s")[0]
    check("a seconds offset (" + r.s + ")", r.t, {datetime}"1800-01-01 00:00:00")
    ' a parameter sent as UTC comes back as the same moment
    r = pg.query(db, "select $1::timestamptz as t", [noon])[0]
    check("round trip", r.t, noon)
    ' an array of them, element by element
    r = pg.query(db, "select array[timestamptz '2026-11-10 08:00:00+00', timestamptz '2026-11-10 09:30:00+00'] as a")[0]
    check("timestamptz[]", r.a, [noon, {datetime}"2026-11-10 09:30:00"])
    ' a fraction is cut, as a timestamp's is (2123 on stderr)
    r = pg.query(db, "select timestamptz '2026-11-10 08:00:00.75+00' as t")[0]
    check("a fraction cut", r.t, noon)
    ' infinity is no moment gBASIC holds: refused, by name
    r = try pg.query(db, "select timestamptz 'infinity' as t")
    check("infinity refused", contains(error.message, "timestamptz"), true)

    ' intervals, each part keeping its sign, in the default IntervalStyle and ISO
    for each style in ["postgres", "iso_8601"]
        done = pg.exec(db, "set intervalstyle = '" + style + "'")
        r = pg.query(db, "select interval '1 year 2 mons -3 days +04:05:06' as a, interval '-00:00:30' as b, interval '0' as c, interval '100 hours' as d")[0]
        check(style + ": mixed signs", r.a, {duration}"1 year 2 months -3 days 4 hours 5 minutes 6 seconds")
        check(style + ": negative", r.b, {duration}"-30 seconds")
        check(style + ": zero", r.c, {duration}"0 seconds")
        check(style + ": past a day", r.d, {duration}"100 hours")
        check(style + ": is a duration", type(r.a), "duration")
    end for
    done = pg.exec(db, "set intervalstyle = 'sql_standard'")
    r = try pg.query(db, "select interval '1 day' as a")
    check("sql_standard refused, by name", contains(error.message, "IntervalStyle"), true)
    pg.close(db)
    ' the last line, so a run ended part way by a raise cannot pass
    print "done"
end program
