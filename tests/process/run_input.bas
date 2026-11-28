' process.run's `input:` (2026-11-28): the text is the child's standard input,
' then its end. The runner gives THIS program a stdin of its own, so a child
' that read ours instead would print it.
texts = ["line one\nline two\n", "", "no newline at the end", "a" + chr(0) + "b" + chr(0), repeat("0123456789", 200000)]
for each t, i in texts
    r = process.run({ command: "cat", input: t })
    print "round trip " + string(i) + ": " + string(r.stdout = t) + " " + string(len(r.stdout))
next
r = process.run({ command: "sh", args: ["-c", "read x; echo status $? read [$x]"], input: "" })
print "empty: " + trim(r.stdout)
r = process.run({ command: "sh", args: ["-c", "read x; echo read [$x]"] })
print "absent, inherited: " + trim(r.stdout)
on error goto next
r = process.run({ command: "cat", input: 5 })
e = error
print e.message
