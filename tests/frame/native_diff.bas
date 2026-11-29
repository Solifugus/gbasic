' frame.summarize, frame.join and frame.sort_by over the native internals
' against frame_reference.bas, the scanning frame.bas they replaced: random
' frames, of arrays and of columns, keyed by exact integers, decimals, doubles,
' NaN, an integer past 2^53, text, unknown and nothing, each answer compared as
' serialize's bytes (a column read back as its array), a refusal by its words.
' sort_by with several keys and `descending` (2026-11-28) is judged by core sort
' over the same rows made by hand, its own record comparison.
' Prints a count, a census, and every difference. usage: native_diff.bas SEED ROUNDS
load frame
load frame_reference

function next_state(s)
    return mod(s * 1103515245 + 12345, 2147483648)
end function

function total(sub)
    return sum(sub.v)
end function

function n_rows(sub)
    return len(sub.v)
end function

' a frame's fields as arrays, so a column and an array compare by content
function plain(f)
    if type(f) != "record" then
        return f
    end if
    out = {}
    for each nm in keys(f)
        x = f[nm]
        if type(x) = "column" then
            x = array(x)
        end if
        out[nm] = x
    next
    return out
end function

function as_column_if_one_kind(xs)
    kind = ""
    for each x in xs
        t = type(x)
        if t != "unknown" and t != "nothing" then
            if t != "number" and t != "string" and t != "boolean" then
                return xs
            end if
            if kind != "" and t != kind then
                return xs
            end if
            kind = t
        end if
    next
    return column(xs)
end function

function answer_of(kind, df, other)
    on error goto next
    r = nothing
    if kind = "summarize" then
        r = frame.summarize(df, "k", { n: n_rows, total: total })
    else if kind = "join" then
        r = frame.join(df, other, "k")
    else if kind = "sort_desc" then
        r = frame.sort_by(df, ["k", "v"], { descending: ["k"] })
    else if kind = "sort_all" then
        r = frame.sort_by(df, "k", { descending: true })
    else
        r = frame.sort_by(df, "k")
    end if
    if error then
        return "REFUSED " + error.message
    end if
    return serialize(plain(r))
end function

' core sort over the frame's rows, made here, then back into a frame of arrays
function sorted_rows_of(df, by, options)
    p = plain(df)
    rows = []
    for each x, i in p.k
        append(rows, { k: x, v: p.v[i] })
    next
    rows = sort(rows, options)
    out = { k: [], v: [] }
    for each row in rows
        append(out.k, row.k)
        append(out.v, row.v)
    next
    return out
end function

function reference_of(kind, df, other)
    on error goto next
    r = nothing
    if kind = "summarize" then
        r = frame_reference.summarize(df, "k", { n: n_rows, total: total })
    else if kind = "join" then
        r = frame_reference.join(df, other, "k")
    else if kind = "sort_desc" then
        r = sorted_rows_of(df, ["k", "v"], { by: ["k", "v"], descending: ["k"] })
    else if kind = "sort_all" then
        r = sorted_rows_of(df, "k", { by: "k", descending: true })
    else
        r = frame_reference.sort_by(df, "k")
    end if
    if error then
        return "REFUSED " + error.message
    end if
    return serialize(plain(r))
end function

program main(args)
    on warning ignore
    s = number(args[0])
    rounds = number(args[1])
    pool = [0, 1, 2, 2e0, 1.5, 3, 6 / 2, "a", "b", unknown, nothing, decode("nan"), 9007199254740993, 9007199254740992e0]
    checks = 0
    bad = 0
    refused = 0
    rows_out = 0
    for r = 1 to rounds
        s = next_state(s)
        n = mod(s, 30)
        s = next_state(s)
        ' some rounds keyed by one kind, so the keys pack into a column
        narrow = mod(s, 3)
        ks = []
        vs = []
        rk = []
        ws = []
        for i = 1 to n
            s = next_state(s)
            if narrow = 0 then
                append(ks, mod(s, 5))
            else if narrow = 1 then
                append(ks, ["a", "b", "c", unknown][mod(s, 4)])
            else
                append(ks, pool[mod(s, len(pool))])
            end if
            s = next_state(s)
            append(vs, mod(s, 100))
        next
        for i = 1 to mod(s, 12)
            s = next_state(s)
            if narrow = 0 then
                append(rk, mod(s, 6))
            else if narrow = 1 then
                append(rk, ["a", "b", "d", unknown][mod(s, 4)])
            else
                append(rk, pool[mod(s, len(pool))])
            end if
            append(ws, i)
        next
        for each packed in [false, true]
            df = { k: ks, v: vs }
            other = { k: rk, w: ws }
            if packed then
                df = { k: as_column_if_one_kind(ks), v: column(vs) }
                other = { k: as_column_if_one_kind(rk), w: column(ws) }
            end if
            for each kind in ["summarize", "join", "sort_by", "sort_desc", "sort_all"]
                got = answer_of(kind, df, other)
                want = reference_of(kind, df, other)
                checks += 1
                if starts_with(want, "REFUSED") then
                    refused += 1
                else
                    rows_out += len(want)
                end if
                if got != want then
                    bad += 1
                    print "DIFF round " + string(r) + " " + kind + " packed " + string(packed) + ": " + got + " against " + want
                end if
            next
        next
    next
    print "refused alike " + string(refused) + ", answer bytes " + string(rows_out)
    print "checks " + string(checks) + ", " + string(bad) + " differences"
end program
