' Recipe 3 -- Search: the permission filter and the ranking in one statement.
'
' A question is embedded the same way the chunks were and the store is asked
' for the nearest by `<->`, WITH the ACL in the same WHERE: the filter
' narrows before the ranking. Ranking first and filtering after fails in a
' way that looks like an ordinary empty result -- the globally nearest chunks
' belong to someone else, every one is dropped, and the reader is told
' nothing matched while their own best match was never considered. Each hit
' carries its provenance, so the answer can cite it.
program main(args)
    load stack from "lib/stack.bas"

    st = stack.build_store(300)
    for each who in [ ["everyone", "staff"], ["everyone"] ]
        print "-- a reader in " + encode(who)
        for each q in [ "How did revenue do this quarter?", "Who approves travel over 500 dollars?", "How many hires were made?" ]
            hits = stack.search(st.db, q, who, 1)
            if count(hits) = 0 then
                print "  " + q + " -> nothing they may see"
            else
                h = hits[0]
                print "  " + q + " -> " + h.file + " line " + h.line + " (distance " + h.distance + ")"
            end if
        end for
    end for
    stack.drop_store(st)
end program
