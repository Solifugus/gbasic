' A time given as a number of seconds or a duration, wherever a time is given
' (docs/compatibility_1_0.md §5.2 question 9). One case a run, named by the
' first argument, with the time as the second: "1" (a number), "1 seconds" (a
' duration), "month" (1 months) or "text"; run_time_given times each run from
' outside, since the interpreter's clock has second resolution. Each case
' prints what the call answered, or its refusal. HANG_PORT names
' tests/time_given/hang.py's port, a server that never answers.
load webclient
load http
load smtp
load webserver

function time_of(given)
    if given = "text" then
        return "soon"
    end if
    if given = "month" then
        return 1 months
    end if
    if contains(given, " ") then
        return {duration}given
    end if
    return number(given)
end function

' one line: the refusal, or what the call answered
function said(e, answer)
    if e then
        return e.message
    end if
    return answer
end function

program main( args )
    which = args[0]
    t = time_of(args[1])
    hang = "http://127.0.0.1:" + string(env("HANG_PORT")) + "/"
    on error goto next
    if which = "sleep" then
        sleep(t)
        e = error
        print said(e, "slept")
    else if which = "timer" then
        o = timer.after(t)
        e = error
        print said(e, "fired")
        watch(timer.ticks)
            while count(timer.ticks) > 0
                ev = take_first(timer.ticks)
            end while
        end watch
    else if which = "process.run" then
        r = process.run({ command: "sleep", args: ["5"], timeout: t })
        e = error
        print said(e, "timed_out " + string(r.timed_out) if not e else "")
    else if which = "process.wait" then
        h = process.start({ command: "sleep", args: ["5"] })
        s = process.wait(h, t)
        e = error
        print said(e, "running " + string(s.running) if not e else "")
        process.stop(h)
    else if which = "receive" then
        m = receive("tag", t)
        e = error
        print said(e, "received " + string(m) if not e else "")
    else if which = "wait" then
        ' a watched timer is a source that could end the wait, so the limit does
        n = 0
        keep = timer.after(30)
        watch(timer.ticks)
            while count(timer.ticks) > 0
                ev = take_first(timer.ticks)
            end while
        end watch
        wait until n > 0 for t
        e = error
        print said(e, "condition met")
        timer.cancel(keep)
    else if which = "webclient" then
        r = webclient.request({ url: hang, timeout: t })
        e = error
        print said(e, "answered")
    else if which = "http.start" then
        h = http.start({ url: hang, timeout: t })
        e = error
        if e then
            print e.message
        else
            s = h.wait()
            print "transport_ok " + string(s.transport_ok)
        end if
    else if which = "http.wait" then
        h = http.start({ url: hang })
        s = h.wait(t)
        e = error
        print said(e, "running " + string(s.running) if not e else "")
        http.stop(h)
    else if which = "webserver.listen" then
        sv = webserver.listen(0, { timeout: t })
        e = error
        print said(e, "listening")
        if not e then
            webserver.close(sv)
        end if
    else if which = "smtp" then
        ' nothing listens on port 1: a time accepted reaches the connect
        m = smtp.send({ host: "127.0.0.1", port: 1, timeout: t },
                      { from: "a@b.c", recipients: ["d@e.f"], text: "x" })
        e = error
        print said(e, "sent")
    end if
end program
