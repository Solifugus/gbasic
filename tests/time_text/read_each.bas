' Reads each line of a file through {duration} or {datetime} (args[0]),
' printing what it became or REFUSED, one line each, for the oracle tiers of
' run_time_text.sh. A duration prints as its fields, so the oracle need not
' read gBASIC's words; a datetime as UTC text.
program main( args )
    kind = args[0]
    lines = split(read(args[1]), "\n")
    for each t in lines
        if t = "" then
            continue
        end if
        on error goto next
        if kind = "duration" then
            d = {duration}t
        else
            d = {datetime}t
        end if
        if error then
            print "REFUSED"
        else
            if kind = "duration" then
                print string(d.years) + " " + string(d.months) + " " + string(d.weeks) + " " + string(d.days) + " " + string(d.hours) + " " + string(d.minutes) + " " + string(d.seconds)
            else
                print string(d)
            end if
        end if
        on error stop
    end for
end program
