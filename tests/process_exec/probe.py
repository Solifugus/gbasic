# Run BY the program process.exec became: reports what it inherited, so the
# runner can hold each claim to the kernel's own answer.
import fcntl, os, sys
lock = sys.argv[1]
fds = sorted(int(n) for n in os.listdir("/proc/self/fd"))
status = dict(line.split(":", 1) for line in open("/proc/self/status"))
try:
    with open(lock, "a", newline="\n") as f:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    free = "free"
except OSError:
    free = "held"
print("pid", os.getpid())
print("fds", " ".join(str(fd) for fd in fds if fd > 2 and os.path.exists("/proc/self/fd/%d" % fd)))
print("sigign", status["SigIgn"].strip())
print("sigblk", status["SigBlk"].strip())
print("lock", free)
print("env", os.environ.get("GB_EXEC_X", "(unset)"))
print("cwd", os.getcwd())
