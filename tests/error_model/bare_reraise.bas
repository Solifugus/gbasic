' `error error` re-raises what this frame caught (Matthew, 2026-12-01): bare
' `error` claimed inside `if error then` reads false, so the statement used to
' raise "explicit error" with the cause lost. Its code, message, details, line
' and trace must arrive as `e = error` then `error e` would deliver them.
function inner()
    error { code: 4242, message: "the real cause", details: { field: "x" } }
end function

function claimed()
    on error goto next
    inner()
    on error stop
    if error then
        error error
    end if
end function

function unclaimed()
    on error goto next
    inner()
    on error stop
    error error
end function

function by_label()
    on error goto handler
    inner()
    return 0
handler:
    error error
end function

function by_try()
    x = try inner()
    error error
end function

function caught_nothing()
    error error
end function

function snapshot()
    on error goto next
    inner()
    e = error
    on error stop
    error e
end function

function show(label)
    print label + ": " + string(error.code) + " " + error.message + " details.field=" + error.details.field + " line " + string(error.line) + " first frame " + error.trace[0].name
end function

on error goto next
snapshot()
if error then
    show("snapshot")
end if
claimed()
if error then
    show("claimed")
end if
unclaimed()
if error then
    show("unclaimed")
end if
by_label()
if error then
    show("by_label")
end if
by_try()
if error then
    show("by_try")
end if
caught_nothing()
if error then
    print "caught_nothing: " + string(error.code) + " " + error.message
end if
