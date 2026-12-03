' run_postgres.sh: warning 2131 (docs/compatibility_1_0.md §5.2 question 2).
' Run with GBASIC_TEST_PG_REMOTE=1, which counts this machine's server as
' another's: a connect choosing no sslmode warns once at its site (two runs
' of the loop, one warning); one choosing an sslmode is silent.
load pg
program main(args)
    for i = 1 to 2
        db = pg.connect({})
        pg.close(db)
    end for
    chosen = pg.connect({ sslmode: "disable" })
    pg.close(chosen)
    print "done"
end program
