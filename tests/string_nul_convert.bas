' Every door that turns TEXT into a typed value, asked of a text holding a zero
' byte. gBASIC strings are counted bytes and a NUL in one is content, but each
' parser below walks to a terminator, so the byte ended the read and the rest
' was dropped: `number("1.25" + chr(0) + "9")` answered 1.25 -- four of six
' bytes -- while the same field with a SPACE where the NUL is was refused as
' malformed. One field, two answers (RC3 findings 13 and 14, measured at every
' door rather than at the two reported).
function try_one(label, f)
    on error goto next
    v = f()
    if error then
        print "REFUSED  " + label
        error.clear()
    else
        print "ACCEPTED " + label + " -> " + string(v)
    end if
    on error stop
    return nothing
end function

function bad()
    return "1.25" + chr(0) + "9"
end function
function spaced()
    return "1.25 9"
end function

function f_number()
    return number(bad())
end function
function f_number_exact()
    return number("12" + chr(0) + "34")
end function
function f_money()
    return money.text(money.of("USD", bad()))
end function
function f_money_mod()
    m {USD}= bad()
    return money.text(m)
end function
function f_date()
    d {date}= "2026-03-15" + chr(0) + "junk"
    return d
end function
function f_time()
    t {time}= "12:05:03" + chr(0) + "junk"
    return t
end function
function f_datetime()
    t {datetime}= "2026-03-15 12:05:03" + chr(0) + "junk"
    return t
end function
function f_duration()
    t {duration}= "2 hours" + chr(0) + "junk"
    return t
end function
function f_lock()
    x:number = bad()
    return x
end function
function f_money_lock()
    x:money(USD) = bad()
    return money.text(x)
end function

' THE CONTROL IS THE SAME TEXT WITH A SPACE, which was always refused: without
' it every line above is satisfied by a build that refuses every conversion.
function f_spaced_number()
    return number(spaced())
end function
function f_spaced_money()
    return money.text(money.of("USD", spaced()))
end function
' ...and the undamaged field, which must still convert.
function f_good_number()
    return number("1.259")
end function
function f_good_money()
    return money.text(money.of("USD", "1.259"))
end function
function f_good_date()
    d {date}= "2026-03-15"
    return d
end function
function f_good_text()
    ' TEXT HANDLING IS NOT PARSING: a text modifier still receives the bytes.
    return byte_count(trim(bad()))
end function

program main()
    try_one("number", f_number)
    try_one("number exact", f_number_exact)
    try_one("money.of", f_money)
    try_one("{USD}", f_money_mod)
    try_one("{date}", f_date)
    try_one("{time}", f_time)
    try_one("{datetime}", f_datetime)
    try_one("{duration}", f_duration)
    try_one("x:number", f_lock)
    try_one("x:money(USD)", f_money_lock)
    try_one("CONTROL spaced number", f_spaced_number)
    try_one("CONTROL spaced money.of", f_spaced_money)
    try_one("CONTROL good number", f_good_number)
    try_one("CONTROL good money.of", f_good_money)
    try_one("CONTROL good date", f_good_date)
    try_one("CONTROL trim keeps bytes", f_good_text)
end program
