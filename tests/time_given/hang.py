#!/usr/bin/env python3
"""A loopback server that accepts and never answers, for run_time_given:
webclient's and http's timeouts must end a request it holds. Writes its port
to argv[1] once listening; runs until killed."""
import os, socket, sys, time
s = socket.socket()
s.bind(("127.0.0.1", 0))
s.listen(64)
with open(sys.argv[1] + ".tmp", "w", newline="\n") as f:
    f.write("%d\n" % s.getsockname()[1])
os.rename(sys.argv[1] + ".tmp", sys.argv[1])
held = []
while True:
    c, _ = s.accept()
    held.append(c)
