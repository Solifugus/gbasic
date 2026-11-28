' A frame's brackets against an array of records' brackets: random frames
' (numbers of every kind, text, booleans, unknowns, some fields plain arrays)
' and a fixed set of conditions covering every shape the mask works and the
' row-by-row fallback; each frame's answer, read back as rows, must be the
' rows' own answer, compared as serialize's bytes. Prints a count, a census
' of rows kept, and every difference. usage: gbasic frames.bas SEED ROUNDS
function next_state(s)
    return mod(s * 1103515245 + 12345, 2147483648)
end function

' { v, s }
function a_number(s)
    s = next_state(s)
    k = mod(s, 8)
    s = next_state(s)
    r = mod(s, 1000)
    v = r
    if k = 0 then
        v = unknown
    else if k = 1 then
        v = r / 4
    else if k = 2 then
        v = number(string(mod(r, 30)) + "." + string(mod(r, 9)) + "5")
    else if k = 3 then
        v = mod(r, 30)
    else if k = 4 then
        v = mod(r, 30) * 1e0
    else if k = 5 and mod(r, 3) = 0 then
        v = decode("nan")
    else if k = 5 and mod(r, 3) = 1 then
        v = 9007199254740993
    end if
    return { v: v, s: s }
end function

function frame_to_rows(f)
    out = []
    names = keys(f)
    if len(names) = 0 then
        return out
    end if
    for i = 0 to len(f[names[0]]) - 1
        row = {}
        for each nm in names
            row[nm] = f[nm][i]
        next
        append(out, row)
    next
    return out
end function

function same_rows(a, b)
    if len(a) != len(b) then
        return false
    end if
    for each r, i in a
        if serialize(r) != serialize(b[i]) then
            return false
        end if
    next
    return true
end function

program main(args)
    on warning ignore
    s = number(args[0])
    rounds = number(args[1])
    texts = ["West", "East", "west", "", "North"]
    checks = 0
    bad = 0
    kept = 0
    for r = 1 to rounds
        s = next_state(s)
        n = mod(s, 25) + 1
        qty = []
        price = []
        region = []
        paid = []
        for i = 1 to n
            d = a_number(s)
            s = d.s
            append(qty, d.v)
            d = a_number(s)
            s = d.s
            append(price, d.v)
            s = next_state(s)
            if mod(s, 7) = 0 then
                append(region, unknown)
            else
                append(region, texts[mod(s, 5)])
            end if
            s = next_state(s)
            k = mod(s, 5)
            if k = 0 then
                append(paid, unknown)
            else
                append(paid, k < 3)
            end if
        next
        s = next_state(s)
        ' some fields plain arrays, some columns
        f = { qty: column(qty), price: price, region: column(region), paid: column(paid) }
        if mod(s, 2) = 0 then
            f = { qty: qty, price: column(price), region: region, paid: column(paid) }
        end if
        rows = frame_to_rows(f)
        cut = mod(s, 30)
        ' a value the column holds, so equality is met: <= and < differ only there
        pick = cut
        for each x in qty
            if not is_unknown(x) then
                pick = x
                break
            end if
        next
        answers = []
        append(answers, [frame_to_rows(f[.qty >= cut]), rows[.qty >= cut]])
        append(answers, [frame_to_rows(f[.qty = 7]), rows[.qty = 7]])
        append(answers, [frame_to_rows(f[.qty != 7.5]), rows[.qty != 7.5]])
        append(answers, [frame_to_rows(f[cut < .price]), rows[cut < .price]])
        append(answers, [frame_to_rows(f[.region = "West"]), rows[.region = "West"]])
        append(answers, [frame_to_rows(f[.region < "N"]), rows[.region < "N"]])
        append(answers, [frame_to_rows(f[.paid]), rows[.paid]])
        append(answers, [frame_to_rows(f[not .paid]), rows[not .paid]])
        append(answers, [frame_to_rows(f[.paid and .qty > 10]), rows[.paid and .qty > 10]])
        append(answers, [frame_to_rows(f[.paid or .region = "East"]), rows[.paid or .region = "East"]])
        append(answers, [frame_to_rows(f[.qty > 5, .price <= 20, not .paid]), rows[.qty > 5, .price <= 20, not .paid]])
        ' inside brackets false and unknown both drop a row, so a wrong and/or table
        ' shows only under a `not`; and <= differs from < only at equality
        append(answers, [frame_to_rows(f[not (.paid and .qty > 10)]), rows[not (.paid and .qty > 10)]])
        append(answers, [frame_to_rows(f[not (.paid or .region = "East")]), rows[not (.paid or .region = "East")]])
        append(answers, [frame_to_rows(f[.qty <= pick]), rows[.qty <= pick]])
        append(answers, [frame_to_rows(f[pick >= .qty]), rows[pick >= .qty]])
        append(answers, [frame_to_rows(f[.qty = pick]), rows[.qty = pick]])
        append(answers, [frame_to_rows(f[.region <= "West"]), rows[.region <= "West"]])
        append(answers, [frame_to_rows(f[.qty * 2 > cut]), rows[.qty * 2 > cut]])
        append(answers, [frame_to_rows(f[.qty > .price]), rows[.qty > .price]])
        append(answers, [frame_to_rows(f[is_unknown(.region)]), rows[is_unknown(.region)]])
        append(answers, [frame_to_rows(f[.missing = 1]), rows[.missing = 1]])
        ' past 2^53, an exact integer against a double compares as doubles
        append(answers, [frame_to_rows(f[.qty = 9007199254740992e0]), rows[.qty = 9007199254740992e0]])
        append(answers, [frame_to_rows(f[.qty != 9007199254740993]), rows[.qty != 9007199254740993]])
        ' number against text: the operator's own answer (never equal; warned)
        append(answers, [frame_to_rows(f[.qty = "7"]), rows[.qty = "7"]])
        append(answers, [frame_to_rows(f[.region != 5]), rows[.region != 5]])
        for each pair, k in answers
            checks += 1
            kept += len(pair[1])
            if not same_rows(pair[0], pair[1]) then
                bad += 1
                print "DIFF round " + string(r) + " condition " + string(k) + ": " + string(pair[0]) + " against " + string(pair[1])
            end if
        next
    next
    print "rows kept " + string(kept)
    print "checks " + string(checks) + ", " + string(bad) + " differences"
end program
