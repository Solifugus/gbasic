' PLAT-PROC: handles ABANDONED without release must not leak an fd or leave a
' zombie. Two loops cover both shapes:
'   A. start -> stop -> abandon   (child already dead; must have been reaped)
'   B. start -> abandon           (child still RUNNING; fds must close anyway)
' Abandonment is expressed by overwriting the only variable holding the handle, so
' the last reference goes away with no explicit release.
'
' Measurement is taken from the interpreter's own /proc: a child `sh` sees the
' gbasic process as $PPID, so it can count our open descriptors and our zombie
' children. Both counts are compared as DELTAS against a baseline taken the same
' way, so the transient fds of the measuring process.run itself cancel out.
'
' Each child also records its own pid in a file the RUNNER inspects after this
' program exits, to prove that teardown left none of them behind.

function open_fds()
  r = process.run({ command: "sh", args: ["-c", "ls /proc/$PPID/fd | wc -l"] })
  return number(trim(r.stdout))
end function

' A COUNT CANNOT BE CHASED. The gate's lane 2 failed here on 2026-12-17 with
' `A_fd_delta=1` and nothing else -- no descriptor named, no listing kept -- and
' the fixture then passed 30 times standalone, 30 interpreted, 40 under
' fork-heavy load and 3 times under its own suite, so there was nothing to go
' on but the number. The listing below is written TO ERROR, and only when a
' delta is not zero, so the golden stays byte-exact and a recurrence arrives
' with the open descriptors of both moments attached.
function fd_detail()
  r = process.run({ command: "sh", args: ["-c", "ls -l /proc/$PPID/fd"] })
  return r.stdout
end function

function zombie_children()
  r = process.run({ command: "sh", args: ["-c", "ps -o stat= --ppid $PPID | grep -c Z || true"] })
  return number(trim(r.stdout))
end function

pidfile = "/tmp/gbasic_plat_proc_abandon.pids"
pf{file} = pidfile
if exists(pf) then
  delete(pf)
end if

base_fds = open_fds()
base_detail = fd_detail()

i = 0
while i < 25
  h = process.start({ command: "tests/native_platform/helpers/proc_abandon_child.sh", args: [pidfile] })
  process.stop(h, { force_after: 5 })
  h = 0
  i = i + 1
end while
a_fds = open_fds()
print "A_fd_delta=" + (a_fds - base_fds)
if a_fds != base_fds then
  print to error "A: " + base_fds + " descriptors at the baseline, " + a_fds + " after the loop"
  print to error "--- at the baseline"
  print to error base_detail
  print to error "--- after loop A"
  print to error fd_detail()
end if
print "A_zombies=" + zombie_children()

i = 0
while i < 25
  h = process.start({ command: "tests/native_platform/helpers/proc_abandon_child.sh", args: [pidfile] })
  h = 0
  i = i + 1
end while
b_fds = open_fds()
print "B_fd_delta=" + (b_fds - base_fds)
if b_fds != base_fds then
  print to error "B: " + base_fds + " descriptors at the baseline, " + b_fds + " after the loop"
  print to error "--- at the baseline"
  print to error base_detail
  print to error "--- after loop B"
  print to error fd_detail()
end if
print "B_zombies=" + zombie_children()
