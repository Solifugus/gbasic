' A request begun over https follows redirects only to https
' (docs/compatibility_1_0.md §5.2 question 7). Run by run_webclient's
' downgrade tier against tests/downgrade/servers.py, whose ports arrive in
' HTTPS_PORT and HTTP_PORT; the runner writes them back as <https> and <http>.
load webclient
load http

secure = "https://127.0.0.1:" + env("HTTPS_PORT")
plain = "http://127.0.0.1:" + env("HTTP_PORT")

function asked(request)
    on error goto next
    r = webclient.request(request)
    e = error
    if e then
        return "refused: " + e.message
    end if
    return string(r.status) + " " + r.body
end function

print "302 down:      " + asked({ method: "POST", url: secure + "/down", body: "secret=1" })
print "307 down:      " + asked({ method: "POST", url: secure + "/down307", body: "secret=1" })
print "https->https:  " + asked({ url: secure + "/same" })
print "http->https:   " + asked({ url: plain + "/up" })
' a scheme in capitals is the same scheme (RFC 3986 §3.1): it was refused
print "HTTPS down:    " + asked({ url: replace(secure, "https:", "HTTPS:") + "/down" })
print "HTTP up:       " + asked({ url: replace(plain, "http:", "HTTP:") + "/up" })
r = webclient.request({ url: secure + "/down", follow: false })
print "follow: false: " + string(r.status) + " " + r.headers.location

h = http.start({ method: "POST", url: secure + "/down307", body: "secret=2" })
s = h.wait()
print "http 307 down: " + string(s.transport_ok) + " " + s.error
h = http.start({ url: secure + "/same" })
s = h.wait()
print "http same:     " + string(s.status) + " " + h.read().body
