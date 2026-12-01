' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
'
' The calls differential's gBASIC side (tests/soap/calls.py): each case of
' args[1] (JSON, each value's type tagged) made into gBASIC values, sent by
' svc.call through soap.service's reading of the WSDL, its answer printed in
' calls.py's canonical form, which check holds to zeep's answer to the same
' call. args[0] is the spyne service's port.
load soap

program main(args)
    port = args[0]
    cases = json_decode(read({file}args[1]))
    svcs = { "1.1": soap.service("http://127.0.0.1:" + port + "/soap11?wsdl", unknown),
             "1.2": soap.service("http://127.0.0.1:" + port + "/soap12?wsdl", unknown) }
    i = 0
    for each c in cases
        r = svcs[c.version].call(c.op, { o: value_of(c.o) })
        print "ANSWER " + string(i) + " " + canon(r[c.op + "Result"])
        i = i + 1
    next
end program

' a tagged JSON value as the gBASIC value it names
function value_of(v)
    if is_record(v) and count(keys(v)) = 1 then
        k = keys(v)[0]
        x = v[k]
        if k = "int" or k = "dec" then
            return number(x)
        else if k = "dbl" then
            return number(x) * 1e0
        else if k = "dt" then
            return {datetime}x
        else if k = "date" then
            return {date}x
        else if k = "time" then
            return {time}x
        else if k = "dur" then
            return {duration}number(x)
        else if k = "bool" or k = "text" then
            return x
        else if k = "hex" then
            return hex_decode(x)
        end if
    end if
    if is_record(v) then
        out = {}
        for each k in keys(v)
            out[k] = value_of(v[k])
        next
        return out
    end if
    if is_array(v) then
        out = []
        for each x in v
            append(out, value_of(x))
        next
        return out
    end if
    error "calls.bas: an untagged value " + string(v)
end function

function two(n)
    return right("0" + string(n), 2)
end function

' calls.py's canonical form
function canon(v)
    if is_unknown(v) then
        return "null"
    end if
    t = type(v)
    if t = "boolean" then
        return "bool:" + ("true" if v else "false")
    end if
    if t = "number" then
        return "num:" + string(v)
    end if
    if t = "datetime" then
        if is_unknown(v.year) then
            return "time:" + two(v.hour) + ":" + two(v.minute) + ":" + two(v.second)
        end if
        d = right("000" + string(v.year), 4) + "-" + two(v.month) + "-" + two(v.day)
        if is_unknown(v.hour) then
            return "date:" + d
        end if
        return "dt:" + d + "T" + two(v.hour) + ":" + two(v.minute) + ":" + two(v.second) + "Z"
    end if
    if t = "duration" then
        return "dur:" + string(v.total_seconds)
    end if
    if is_record(v) then
        parts = []
        for each k in keys(v)
            append(parts, k + ":" + canon(v[k]))
        next
        return "{" + join(parts, ",") + "}"
    end if
    if is_array(v) then
        parts = []
        for each x in v
            append(parts, canon(x))
        next
        return "[" + join(parts, ",") + "]"
    end if
    return "s:" + hex_encode(v)
end function
