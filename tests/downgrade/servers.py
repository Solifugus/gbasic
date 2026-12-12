#!/usr/bin/env python3
"""Two loopback servers for run_webclient's downgrade tier.

https on one port (certificate argv[2], key argv[3]), plain http on another;
both ports are written to argv[1] as "https_port http_port" once listening.
Every request the PLAIN server receives is appended to argv[4] as
"METHOD PATH BODY" -- so the tier can show nothing crossed in clear text.

https routes:
  /down         302 to http://127.0.0.1:<http>/landed   (the downgrade)
  /down307      307 to the same: a 307 sends the body again
  /same         302 to https://127.0.0.1:<https>/landed (https to https)
  /landed       200 "landed over https"
http routes:
  /up           302 to https://127.0.0.1:<https>/landed (an upgrade)
  /landed       200 "landed over http"
"""
import http.server, ssl, sys, threading

ports = {}
log_path = sys.argv[4]


def handler(scheme):
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def answer(self):
            n = int(self.headers.get("Content-Length") or 0)
            body = self.rfile.read(n).decode("utf-8", "replace") if n else ""
            if scheme == "http":
                with open(log_path, "a", newline="\n") as f:
                    f.write("%s %s %s\n" % (self.command, self.path, body))
            go, code = None, 302
            if scheme == "https" and self.path in ("/down", "/down307"):
                go = "http://127.0.0.1:%d/landed" % ports["http"]
                code = 307 if self.path == "/down307" else 302
            elif scheme == "https" and self.path == "/same":
                go = "https://127.0.0.1:%d/landed" % ports["https"]
            elif scheme == "http" and self.path == "/up":
                go = "https://127.0.0.1:%d/landed" % ports["https"]
            if go:
                self.send_response(code)
                self.send_header("Location", go)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            out = ("landed over %s" % scheme).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(out)))
            self.end_headers()
            self.wfile.write(out)

        do_GET = do_POST = answer
    return H


plain = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler("http"))
secure = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler("https"))
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(sys.argv[2], sys.argv[3])
secure.socket = ctx.wrap_socket(secure.socket, server_side=True)
ports["http"] = plain.server_address[1]
ports["https"] = secure.server_address[1]
threading.Thread(target=plain.serve_forever, daemon=True).start()
with open(sys.argv[1] + ".tmp", "w", newline="\n") as f:
    f.write("%d %d\n" % (ports["https"], ports["http"]))
import os
os.rename(sys.argv[1] + ".tmp", sys.argv[1])
secure.serve_forever()
