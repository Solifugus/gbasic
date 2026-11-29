' gsql_shell.split_statements by hand: where a `;` ends a statement and where
' it does not. Self-checking; run by tests/run_gsql_shell.sh.
load gsql_shell

function check(label, got, want)
    tally.checks = tally.checks + 1
    if string(got) = string(want) then
        print "ok   " + label
    else
        tally.mismatches = tally.mismatches + 1
        print "MISMATCH " + label + ": got " + string(got) + ", want " + string(want)
    end if
    return nothing
end function

program main()
    tally = { checks: 0, mismatches: 0 }
    p = gsql_shell._split_statements("select 1; select 2;")
    check("two on a line", p.statements, ["select 1", " select 2"])
    check("  nothing left", p.rest, "")
    p = gsql_shell._split_statements("select 'a;b'; select \"c;d\"")
    check("a ; in quotes is text", p.statements, ["select 'a;b'"])
    check("  and the rest waits", p.rest, " select \"c;d\"")
    p = gsql_shell._split_statements("select 'it''s'; x")
    check("a doubled quote stays inside", p.statements, ["select 'it''s'"])
    p = gsql_shell._split_statements("select 1 -- not; yet\n;")
    check("a ; in a -- comment is not one", p.statements, ["select 1 -- not; yet\n"])
    p = gsql_shell._split_statements("select /* ; */ 1;")
    check("nor in a block comment", p.statements, ["select /* ; */ 1"])
    p = gsql_shell._split_statements(";;  ;")
    check("empty statements are left out", p.statements, [])
    check("  though each ; is counted", p.ends, 3)
    check("ended", gsql_shell._is_ended("select 1; -- done"), true)
    check("not ended inside a quote", gsql_shell._is_ended("select 1; '"), false)
    check("not ended inside a block comment", gsql_shell._is_ended("select 1; /* open"), false)
    check("not ended with no ;", gsql_shell._is_ended("select 1"), false)
    check("comments taken out, quotes kept", gsql_shell._strip_comments("a -- x\n'--y' /* z */b"), "a \n'--y' b")
    check("a cell: an absence is NULL", gsql_shell._cell(unknown), "NULL")
    check("a table", gsql_shell._table_lines(["id", "name"], [{ id: 1, name: "Ana" }, { id: 22, name: unknown }]),
          ["id | name", "---+-----", " 1 | Ana", "22 | NULL", "(2 rows)"])
    print "checks: " + string(tally.checks)
    print "mismatches: " + string(tally.mismatches)
end program
