"""A raw WebSocket server for run_websocket's stall tier (docs/
compatibility_1_0.md §5.2 question 5): it completes the opening handshake by
hand, then, by the path asked for,

    /late    sends one text frame "late" after LATE seconds (default 31: past
             the 30 s websocket.receive gave up after before 2026-12-02)
    /stall   sends a frame's header for 10 bytes and 3 of them, then nothing

Writes its port to PORT_FILE, serves two connections and exits.

    ws_stall.py PORT_FILE [LATE]
"""
import base64
import hashlib
import socket
import sys
import time

GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def handshake(conn):
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = conn.recv(4096)
        if not chunk:
            return None
        data += chunk
    head = data.split(b"\r\n\r\n")[0].decode()
    lines = head.split("\r\n")
    path = lines[0].split(" ")[1]
    key = [l.split(":", 1)[1].strip() for l in lines[1:] if l.lower().startswith("sec-websocket-key:")][0]
    accept = base64.b64encode(hashlib.sha1(key.encode() + GUID).digest()).decode()
    conn.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                  "Sec-WebSocket-Accept: " + accept + "\r\n\r\n").encode())
    return path


def main():
    late = float(sys.argv[2]) if len(sys.argv) > 2 else 31.0
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", 0))
    s.listen(2)
    with open(sys.argv[1], "w", newline="\n") as f:
        f.write(str(s.getsockname()[1]))
    s.settimeout(120)
    held = []
    for _ in range(2):
        conn, _ = s.accept()
        path = handshake(conn)
        if path == "/late":
            time.sleep(late)
            conn.sendall(bytes([0x81, 4]) + b"late")
        elif path == "/stall":
            conn.sendall(bytes([0x81, 10]) + b"abc")
        held.append(conn)
    time.sleep(2)


main()
