# Starts the fixture with SIGPIPE ignored and SIGUSR1 blocked, as a webserver
# or an inherited shell might leave them, and prints the child's pid, so the
# runner can say the command IS that process and saw neither.
import signal, subprocess, sys
def setup():
    signal.signal(signal.SIGPIPE, signal.SIG_IGN)
    signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGUSR1})
p = subprocess.Popen(sys.argv[1:], preexec_fn=setup, stdout=subprocess.PIPE, text=True)
out, _ = p.communicate()
print("launched", p.pid)
print(out, end="")
