# Starts the fixture with SIGHUP ignored (as `nohup` leaves it) and SIGUSR1
# blocked, and prints the child's pid, so the runner can say the command IS
# that process and was handed what the program was handed.
import signal, subprocess, sys
def setup():
    signal.signal(signal.SIGHUP, signal.SIG_IGN)
    signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGUSR1})
p = subprocess.Popen(sys.argv[1:], preexec_fn=setup, stdout=subprocess.PIPE, text=True)
out, _ = p.communicate()
print("launched", p.pid)
print(out, end="")
