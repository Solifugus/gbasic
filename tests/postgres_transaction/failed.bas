' A transaction after an absorbed error, and a connection closed with one
' open (docs/compatibility_1_0.md §5.2 question 29, ruled 2026-12-05).
' Self-checking: every line says ok, the last says done. The runner reads
' stderr for 2134: once at the close with a transaction open (line 61), never
' at the closes after a commit or a rollback. Each raise is read with `if
' error`, never `error.message` alone: after a statement that did NOT raise,
' reading it raises in turn and `on error goto next` skips the check, so a
' missing raise read as nothing (found by perturbing the commit check).
load pg

function check(what, got, want)
    if got = want then
        print "ok   " + what
    else
        print "MISMATCH " + what + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function

function rows(db)
    return pg.query(db, "select count(*)::int as c from q29_failed")[0].c
end function

db = pg.connect({})
pg.exec(db, "drop table if exists q29_failed")
pg.exec(db, "create table q29_failed (n int)")

' the control: a clean transaction commits, silently
pg.begin(db)
pg.exec(db, "insert into q29_failed values (1)")
pg.commit(db)
check("a clean transaction commits", rows(db), 1)

on error goto next
pg.begin(db)
pg.exec(db, "insert into q29_failed values (2)")
pg.exec(db, "insert into q29_failed (nosuch) values (3)")
said = "no error"
if error then
    said = error.message
end if
check("the failing statement raises", contains(said, "42703"), true)
pg.exec(db, "insert into q29_failed values (4)")
said = "no error"
if error then
    said = error.message
end if
check("the next is refused, saying what to do",
      contains(said, "25P02") and contains(said, "pg.rollback(db) to go on"), true)
pg.commit(db)
said = "no error"
if error then
    said = error.message
end if
check("a commit of a failed transaction raises", contains(said, "nothing was committed"), true)
check("and nothing of it was saved", rows(db), 1)

' the transaction is over: the connection takes another
pg.begin(db)
pg.exec(db, "insert into q29_failed values (5)")
pg.close(db)
db = pg.connect({})
check("a close with one open rolled it back", rows(db), 1)

' the controls for 2134: a rollback, then a close, are silent
pg.begin(db)
pg.exec(db, "insert into q29_failed values (6)")
pg.rollback(db)
pg.exec(db, "drop table q29_failed")
pg.close(db)
print "done"
