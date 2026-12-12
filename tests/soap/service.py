#!/usr/bin/env python3
"""SOAP services for tests/run_soap.sh, made by spyne (a SOAP implementation
that is not ours): the same operations as SOAP 1.1 at /soap11 and SOAP 1.2 at
/soap12, each request validated against the service's own schema (lxml), so
an envelope ours gets wrong is refused as a Client fault rather than read
generously. /raw answers a canned reply chosen by ?case= and records what it
was sent (headers and body) under the directory given, for the tiers that
check bytes or answers spyne would never give.
usage: service.py RECORD_DIR   (prints the port, serves until killed)"""
import json, os, sys
from decimal import Decimal
from wsgiref.simple_server import make_server, WSGIRequestHandler
from spyne import Application, rpc, ServiceBase, Unicode, Integer, Decimal as SDecimal, Array, ComplexModel, Fault
from spyne.protocol.soap import Soap11, Soap12
from spyne.server.wsgi import WsgiApplication

TNS = "urn:gbasic.soap.test"

class Quote(ComplexModel):
    __namespace__ = TNS
    symbol = Unicode
    price = SDecimal
    tags = Array(Unicode)

# THE TYPED OPERATIONS (increment 2, the WSDL): every built-in type a WSDL
# commonly names, an enumeration, a nested and a repeated complex type, a
# required child, and an extension (complexContent), each echoed back so a
# value goes out by its type and comes back by it.
from spyne import (Integer32, Integer64, UnsignedInteger32, Double, Float, Boolean, Date, DateTime,
                   Time, Duration, ByteArray)

Color = Unicode(values=["red", "green", "blue"], type_name="Color")

class Item(ComplexModel):
    __namespace__ = TNS
    sku = Unicode(min_occurs=1, nillable=False)
    qty = Integer32
    price = SDecimal

class Order(ComplexModel):
    __namespace__ = TNS
    id = Integer64
    count = UnsignedInteger32
    placed = DateTime
    due = Date
    at = Time
    wait = Duration
    rush = Boolean
    weight = Double
    ratio = Float
    color = Color
    blob = ByteArray
    note = Unicode
    items = Array(Item)

class SpecialOrder(Order):
    __namespace__ = TNS
    reason = Unicode

class Svc(ServiceBase):
    @rpc(Order, _returns=Order)
    def order(ctx, o):
        return o

    @rpc(SpecialOrder, _returns=SpecialOrder)
    def special(ctx, o):
        return o

    @rpc(Unicode, _returns=Unicode)
    def echo(ctx, s):
        return s

    @rpc(Integer, Integer, _returns=Integer)
    def add(ctx, a, b):
        return a + b

    @rpc(Unicode, _returns=Quote)
    def quote(ctx, symbol):
        return Quote(symbol=symbol, price=Decimal("12.50"), tags=["blue", "chip & dip"])

    @rpc(Unicode, _returns=Unicode)
    def fail(ctx, kind):
        if kind == "server":
            raise Fault(faultcode="Server", faultstring="the back end is down")
        raise Fault(faultcode="Client.Bad", faultstring="bad input: " + kind, detail={"why": "kind " + kind})

    @rpc(_returns=Unicode)
    def nothing(ctx):
        return None

def app(proto):
    return WsgiApplication(Application([Svc], TNS, in_protocol=proto(validator="lxml"), out_protocol=proto()))

S11 = "http://schemas.xmlsoap.org/soap/envelope/"
S12 = "http://www.w3.org/2003/05/soap-envelope"
CANNED = {
    "html404": (404, "text/html", "<html><body><h1>Not Found</h1></body></html>"),
    "notxml": (200, "text/plain", "this is not xml"),
    "v12": (200, "application/soap+xml", f"<e:Envelope xmlns:e='{S12}'><e:Body><r>x</r></e:Body></e:Envelope>"),
    "fault200": (200, "text/xml", f"<e:Envelope xmlns:e='{S11}'><e:Body><e:Fault><faultcode>e:Server</faultcode><faultstring>at 200</faultstring></e:Fault></e:Body></e:Envelope>"),
    "empty": (200, "text/xml", f"<e:Envelope xmlns:e='{S11}'><e:Body/></e:Envelope>"),
    "nobody": (200, "text/xml", f"<e:Envelope xmlns:e='{S11}'><e:Header/></e:Envelope>"),
    "notenvelope": (200, "text/xml", "<answer>42</answer>"),
    "fault12": (500, "application/soap+xml", f"<e:Envelope xmlns:e='{S12}'><e:Body><e:Fault><e:Code><e:Value>e:Sender</e:Value><e:Subcode><e:Value>m:BadSymbol</e:Value></e:Subcode></e:Code><e:Reason><e:Text xml:lang='en'>no such symbol</e:Text></e:Reason><e:Node>urn:edge</e:Node><e:Detail><m:sym xmlns:m='urn:m'>ZZZ</m:sym></e:Detail></e:Fault></e:Body></e:Envelope>"),
}

# ANSWERS TO A TYPED CALL THAT SPYNE NEVER GIVES (increment 2, tests/soap/
# invoke_test.bas): an orderResponse whose orderResult holds `inner`, each
# with one thing a WSDL's reader must notice.
def order_answer(inner, attrs=""):
    return (200, "text/xml", f"<e:Envelope xmlns:e='{S11}' xmlns:t='{TNS}' xmlns:xsi='http://www.w3.org/2001/XMLSchema-instance'>"
            f"<e:Body><t:orderResponse><t:orderResult{attrs}>{inner}</t:orderResult></t:orderResponse></e:Body></e:Envelope>")

CANNED.update({
    "badint": order_answer("<t:id>12x</t:id>"),
    "twice": order_answer("<t:id>1</t:id><t:id>2</t:id>"),
    "fraction": order_answer("<t:placed>2027-01-02T03:04:05.1234567Z</t:placed>"),
    "nooffset": order_answer("<t:placed>2027-01-02T03:04:05</t:placed>"),
    "offset": order_answer("<t:placed>2027-01-02T03:04:05+02:00</t:placed><t:due>2027-01-02-05:00</t:due><t:at>23:59:59Z</t:at>"),
    "enum": order_answer("<t:color>purple</t:color>"),
    "extra": order_answer("<t:id>1</t:id><t:surprise>1</t:surprise>"),
    "derived": order_answer("<t:id>9</t:id><t:reason>sub</t:reason>", " xsi:type='t:SpecialOrder'"),
    "double": order_answer("<t:weight>0.1</t:weight><t:ratio>0.2</t:ratio>"),
    "months": order_answer("<t:wait>-P1Y2M3DT4H5M6S</t:wait><t:weight>-INF</t:weight><t:ratio>NaN</t:ratio>"),
    "wrongroot": (200, "text/xml", f"<e:Envelope xmlns:e='{S11}'><e:Body><other xmlns='urn:x'/></e:Body></e:Envelope>"),
})

# SIGNED ANSWERS (increment 3, tests/soap/wsse_test.bas): an addResponse
# signed by python3-xmlsec with the key and certificate SOAP_SIGN_KEY and
# SOAP_SIGN_CERT name (OTHER_ for another pair), the Body and the Timestamp
# referenced by wsu:Id, and the cases a verifier must refuse.
WSSE = "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd"
WSU = "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd"

def signed_answer(case):
    import base64, datetime, xmlsec
    from lxml import etree
    now = datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0)
    expires = now + (datetime.timedelta(seconds=-60) if case == "expired" else datetime.timedelta(seconds=300))
    z = lambda d: d.strftime("%Y-%m-%dT%H:%M:%SZ")
    body_xml = f"<t:addResponse><t:addResult>42</t:addResult></t:addResponse>"
    if case == "encrypted":
        body_xml = "<xenc:EncryptedData xmlns:xenc='http://www.w3.org/2001/04/xmlenc#'><xenc:CipherData><xenc:CipherValue>AAAA</xenc:CipherValue></xenc:CipherData></xenc:EncryptedData>"
    text = (f"<e:Envelope xmlns:e='{S11}' xmlns:t='{TNS}' xmlns:wsse='{WSSE}' xmlns:wsu='{WSU}'><e:Header>"
            f"<wsse:Security e:mustUnderstand='1'><wsu:Timestamp wsu:Id='TS-9'><wsu:Created>{z(now)}</wsu:Created>"
            f"<wsu:Expires>{z(expires)}</wsu:Expires></wsu:Timestamp></wsse:Security></e:Header>"
            f"<e:Body wsu:Id='Body-9'>{body_xml}</e:Body></e:Envelope>")
    root = etree.fromstring(text)
    if case == "unsigned":
        return etree.tostring(root).decode()
    prefix = "OTHER_" if case == "othercert" else ""
    key_file, cert_file = os.environ[prefix + "SOAP_SIGN_KEY"], os.environ[prefix + "SOAP_SIGN_CERT"]
    if case == "forged":
        # another key's signature carrying the pinned certificate: only the
        # signature value can tell
        key_file = os.environ["OTHER_SOAP_SIGN_KEY"]
    sha1 = case == "sha1"
    sec = root.find(f"{{{S11}}}Header/{{{WSSE}}}Security")
    der = open(cert_file).read().split("-----")[2].replace("\n", "")
    bst = etree.SubElement(sec, f"{{{WSSE}}}BinarySecurityToken",
                           {"EncodingType": "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-soap-message-security-1.0#Base64Binary",
                            "ValueType": "http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-x509-token-profile-1.0#X509v3",
                            f"{{{WSU}}}Id": "X509-9"})
    bst.text = der
    sig = xmlsec.template.create(root, xmlsec.constants.TransformExclC14N,
                                 xmlsec.constants.TransformRsaSha1 if sha1 else xmlsec.constants.TransformRsaSha256, ns="ds")
    sec.append(sig)
    digest = xmlsec.constants.TransformSha1 if sha1 else xmlsec.constants.TransformSha256
    for uri in (["#TS-9"] if case == "tsonly" else ["#Body-9", "#TS-9"]):
        ref = xmlsec.template.add_reference(sig, digest, uri=uri)
        xmlsec.template.add_transform(ref, xmlsec.constants.TransformExclC14N)
    xmlsec.tree.add_ids(root, ["Id"])
    ctx = xmlsec.SignatureContext()
    ctx.key = xmlsec.Key.from_file(key_file, xmlsec.KeyFormat.PEM)
    ctx.sign(sig)
    body = root.find(f"{{{S11}}}Body")
    if case == "flipped":
        sv = sig.find("{http://www.w3.org/2000/09/xmldsig#}SignatureValue")
        raw = bytearray(base64.b64decode(sv.text))
        raw[10] ^= 1
        sv.text = base64.b64encode(bytes(raw)).decode()
    if case == "tampered":
        body.find(f".//{{{TNS}}}addResult").text = "43"
    elif case in ("wrapped", "wrapped_dup"):
        # the signed Body moved into the header, another Body in its place
        wrapper = etree.SubElement(sec, f"{{{WSSE}}}Wrapper")
        root.remove(body)
        wrapper.append(body)
        fresh = etree.SubElement(root, f"{{{S11}}}Body")
        if case == "wrapped_dup":
            fresh.set(f"{{{WSU}}}Id", "Body-9")
        r = etree.SubElement(fresh, f"{{{TNS}}}addResponse")
        etree.SubElement(r, f"{{{TNS}}}addResult").text = "666"
    return etree.tostring(root).decode()

def main():
    record = sys.argv[1]
    apps = {"/soap11": app(Soap11), "/soap12": app(Soap12)}

    def dispatch(env, start):
        path = env.get("PATH_INFO", "")
        if path == "/raw":
            n = int(env.get("CONTENT_LENGTH") or 0)
            body = env["wsgi.input"].read(n).decode("utf-8")
            headers = {k[5:].replace("_", "-").lower(): v for k, v in env.items() if k.startswith("HTTP_")}
            headers["content-type"] = env.get("CONTENT_TYPE", "")
            case = env.get("QUERY_STRING", "").replace("case=", "") or "empty"
            with open(os.path.join(record, case + ".json"), "w", newline="\n") as f:
                json.dump({"headers": headers, "body": body}, f)
            # a case with no canned answer is recorded and answered with an
            # empty Body, for a test that reads only what was sent
            if case in CANNED:
                status, ctype, text = CANNED[case]
            elif "soap+xml" in env.get("CONTENT_TYPE", ""):
                status, ctype, text = 200, "application/soap+xml", f"<e:Envelope xmlns:e='{S12}'><e:Body/></e:Envelope>"
            else:
                status, ctype, text = CANNED["empty"]
            start(f"{status} X", [("Content-Type", ctype)])
            return [text.encode("utf-8")]
        if path == "/signed":
            case = env.get("QUERY_STRING", "").replace("case=", "") or "ok"
            n = int(env.get("CONTENT_LENGTH") or 0)
            body = env["wsgi.input"].read(n).decode("utf-8")
            with open(os.path.join(record, "signed_" + case + ".json"), "w", newline="\n") as f:
                json.dump({"body": body}, f)
            start("200 OK", [("Content-Type", "text/xml")])
            return [signed_answer(case).encode("utf-8")]
        if path.startswith("/files/"):
            # the WSDL fixtures served by URL, so their relative imports are
            # resolved against a URL as a vendor's are
            name = os.path.basename(path)
            full = os.path.join(os.path.dirname(os.path.abspath(__file__)), "wsdl", name)
            if not os.path.isfile(full):
                start("404 Not Found", [("Content-Type", "text/plain")])
                return [b"no such file"]
            start("200 OK", [("Content-Type", "text/xml")])
            with open(full, "rb") as f:
                return [f.read()]
        a = apps.get(path)
        if not a:
            start("404 Not Found", [("Content-Type", "text/plain")])
            return [b"no such service"]
        return a(env, start)

    class Quiet(WSGIRequestHandler):
        def log_message(self, *a):
            pass
    srv = make_server("127.0.0.1", 0, dispatch, handler_class=Quiet)
    print(srv.server_port, flush=True)
    srv.serve_forever()

if __name__ == "__main__":
    main()
