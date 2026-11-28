' process.exec: the program becomes the command. usage: exec.bas MODE LOCKFILE [REPO]
load net
program main(args)
    mode = args[0]
    lockfile = {file}args[1]
    if mode = "probe" then
        print "before exec"
        with lock(lockfile)
            process.exec({ command: "python3", args: ["-I", args[2] + "/tests/process_exec/probe.py", args[1]], env: { GB_EXEC_X: "carried" }, cwd: "/" })
        end with
        print "never reached"
    else if mode = "signals" then
        ' a socket makes gBASIC ignore SIGPIPE itself; print what this process
        ' holds before the exec, then what the command was given
        s = net.datagram()
        for each l in split(read({file}"/proc/self/status"), "\n")
            if starts_with(l, "SigIgn") then print "before " + l
        next
        process.exec({ command: "grep", args: ["-E", "^Sig(Ign|Blk)", "/proc/self/status"] })
    else if mode = "order" then
        print "printed before exec"
        process.exec({ command: "echo", args: ["the command's own line"] })
    else if mode = "refuse" then
        process.exec({ command: "echo", shell: true })
    else if mode = "status" then
        process.exec({ command: "sh", args: ["-c", "exit 7"] })
    else if mode = "signal" then
        process.exec({ command: "sh", args: ["-c", "kill -TERM $$"] })
    else if mode = "failed" then
        on error goto next
        process.exec({ command: "gbasic-no-such-command", env: { GB_EXEC_X: "leaked" }, cwd: "/" })
        e = error
        print e.message
        print "env after: " + string(env("GB_EXEC_X"))
        print "cwd kept: " + string(exists({file}"tests/process_exec/exec.bas"))
        process.exec({ command: "echo", args: ["and then it ran"] })
    end if
end program
