#!/usr/bin/env python3
"""WS-Security requests checked by programs that are not ours (tests/run_soap.sh
tier wsse, docs/soap_design.md §3.2):

  verify CERT REQUEST.json [tamper]   the recorded request's ds:Signature
      verified by python3-xmlsec (xmlsec1) with CERT, its references named;
      `tamper` (body, timestamp) changes a byte of the signed element first,
      and then the signature must FAIL. Prints "verified <refs>" or
      "refused <why>".
  digest REQUEST.json PASSWORD        a digest UsernameToken's password
      recomputed from the profile's formula, Base64(SHA-1(nonce + created +
      password)): prints "digest ok" or the two values.
  zeep USER PASSWORD NONCE CREATED digest|text   the wsse:Security header
      zeep makes for those values, Exclusive C14N, on stdout."""
import base64, datetime, hashlib, json, sys
from lxml import etree

WSSE = "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd"
WSU = "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd"
DS = "http://www.w3.org/2000/09/xmldsig#"

def load(path):
    return etree.fromstring(json.load(open(path, encoding="utf-8"))["body"].encode("utf-8"))

def verify(cert, path, tamper=None):
    import xmlsec
    root = load(path)
    xmlsec.tree.add_ids(root, ["Id"])
    if tamper == "body":
        body = root.find("{*}Body")
        el = next(e for e in body.iter() if e.text and e.text.strip())
        el.text = el.text + "x"
    elif tamper == "timestamp":
        c = root.find(".//{%s}Created" % WSU)
        c.text = c.text.replace("0", "1", 1)
    sig = root.find(".//{%s}Signature" % DS)
    if sig is None:
        print("refused no signature")
        return
    refs = [r.get("URI") for r in sig.iter("{%s}Reference" % DS)]
    ctx = xmlsec.SignatureContext()
    ctx.key = xmlsec.Key.from_file(cert, xmlsec.KeyFormat.CERT_PEM)
    try:
        ctx.verify(sig)
    except xmlsec.Error as e:
        print("refused " + str(e))
        return
    print("verified " + " ".join(refs))

def digest(path, password):
    root = load(path)
    t = root.find(".//{%s}UsernameToken" % WSSE)
    nonce = base64.b64decode(t.find("{%s}Nonce" % WSSE).text)
    created = t.find("{%s}Created" % WSU).text
    want = base64.b64encode(hashlib.sha1(nonce + created.encode() + password.encode()).digest()).decode()
    got = t.find("{%s}Password" % WSSE).text
    print("digest ok" if got == want else "digest got %s want %s" % (got, want))

def zeep_header(user, password, nonce, created, kind):
    from zeep.wsse.username import UsernameToken
    env = etree.fromstring('<soap:Envelope xmlns:soap="http://schemas.xmlsoap.org/soap/envelope/"><soap:Header/><soap:Body/></soap:Envelope>')
    when = datetime.datetime.strptime(created, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=datetime.timezone.utc)
    t = UsernameToken(user, password, use_digest=(kind == "digest"), nonce=nonce, created=when, zulu_timestamp=True)
    env, _ = t.apply(env, {})
    tok = env.find(".//{%s}UsernameToken" % WSSE)
    sys.stdout.write(etree.tostring(tok, method="c14n", exclusive=True).decode())

cmd = sys.argv[1]
if cmd == "verify":
    verify(sys.argv[2], sys.argv[3], sys.argv[4] if len(sys.argv) > 4 else None)
elif cmd == "digest":
    digest(sys.argv[2], sys.argv[3])
else:
    zeep_header(*sys.argv[2:7])
