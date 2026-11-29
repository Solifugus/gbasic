#!/usr/bin/env python3
"""Holds the soap client's answers (the ANSWER lines tests/soap/soap_test.bas
printed) to zeep's: an independent SOAP client making the same calls to the
same spyne services, from their WSDL. Values compare as the text on the wire
(zeep's numbers and decimals as str, so 12.50 stays 12.50); a fault by its
code's and subcode's LOCAL names (each side writes its own prefix), its
reason, and whether its detail holds the text. Prints every difference and a
count; exits 1 on any, or on fewer answers than calls.
usage: zeep_oracle.py PORT ANSWERS_FILE"""
import json, sys
import zeep
from zeep.helpers import serialize_object

TEXTS = ["a<b", "x & y", "it's \"quoted\"", "  spaced  ", "ünïcödé €", "line\none", "]]>", ""]

def local(code):
    code = code or ""
    return code.split("}")[-1].split(":")[-1]

def plain(v):
    if v is None:
        return ""
    if isinstance(v, dict):
        return {k: plain(x) for k, x in v.items()}
    if isinstance(v, list):
        return [plain(x) for x in v]
    return str(v)

def zeep_answers(port):
    out = {}
    for version, path in (("1.1", "soap11"), ("1.2", "soap12")):
        c = zeep.Client(f"http://127.0.0.1:{port}/{path}?wsdl")
        s = c.service
        for i, t in enumerate(TEXTS):
            out[(version, f"echo{i}")] = {"echoResult": plain(s.echo(t))}
        out[(version, "add")] = {"addResult": plain(s.add(2, 40))}
        out[(version, "quote")] = {"quoteResult": plain(serialize_object(s.quote("ACME"), dict))}
        out[(version, "nothing")] = plain(s.nothing())
        for kind in ("client", "server"):
            try:
                s.fail(kind)
                out[(version, "fail_" + kind)] = "no fault"
            except zeep.exceptions.Fault as f:
                a = {"fault": local(f.code), "subfault": local(f.subcodes[0].localname if f.subcodes else ""),
                     "reason": f.message}
                if kind == "client":
                    detail = "" if f.detail is None else "".join(f.detail.itertext())
                    a["detail"] = "kind client" in detail
                out[(version, "fail_" + kind)] = a
    return out

def ours(path):
    got = {}
    for line in open(path, encoding="utf-8"):
        if line.startswith("ANSWER "):
            _, version, op, rest = line.rstrip("\n").split(" ", 3)
            v = json.loads(rest)
            if isinstance(v, dict) and "fault" in v:
                v["fault"] = local(v["fault"])
                v["subfault"] = local(v["subfault"])
            got[(version, op)] = v
    return got

def main():
    want = zeep_answers(int(sys.argv[1]))
    got = ours(sys.argv[2])
    bad = 0
    for key, w in want.items():
        g = got.get(key, "MISSING")
        if g != w:
            bad += 1
            print("DIFF", key, "ours", json.dumps(g, ensure_ascii=False), "zeep", json.dumps(w, ensure_ascii=False))
    print(f"{len(want)} calls, {bad} differences")
    return 1 if bad or len(got) < len(want) else 0

if __name__ == "__main__":
    sys.exit(main())
