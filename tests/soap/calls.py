#!/usr/bin/env python3
"""The calls differential for tests/run_soap.sh's tier calls (docs/soap_design.md
§2.2): random orders, every field of every type the WSDL names, made by
`gen` as JSON with each value's type tagged; tests/soap/calls.bas sends each
through soap.service and prints its answer in the canonical form below;
`check` makes the same calls by zeep, an independent client, and compares.
The service (spyne) validates every request against its schema.

Canonical: null; bool:true; num:<the number, shortest>, an integer as its
digits and a decimal without trailing zeros; dt:YYYY-MM-DDTHH:MM:SSZ (UTC);
date:YYYY-MM-DD; time:HH:MM:SS; dur:<seconds>; s:<the text's UTF-8, or
the bytes, as hex: gBASIC's bytes are text>; records {k:v,...} in the schema's order; arrays [v,...].
usage: calls.py gen N SEED > cases.json
       calls.py check PORT cases.json answers.txt"""
import datetime, decimal, json, random, sys

def gen(n, seed):
    rnd = random.Random(seed)
    chars = "abcXYZ019 <>&'\"]]>üé€中\n\t"
    def text():
        return "".join(rnd.choice(chars) for _ in range(rnd.randint(0, 12)))
    def dec():
        digits = rnd.randint(0, 4)
        whole = rnd.choice([0, 1, 7, 12, 999, 123456789012])
        v = decimal.Decimal(rnd.randint(-10**8, 10**8)).scaleb(-digits) + whole
        return str(v)
    cases = []
    for i in range(n):
        o = {}
        def maybe(name, value):
            if rnd.random() < 0.85:
                o[name] = value
        maybe("id", {"int": str(rnd.choice([0, -1, 1, 2**31, -2**63, 2**63 - 1, rnd.randint(-2**62, 2**62)]))})
        maybe("count", {"int": str(rnd.choice([0, 1, 2**32 - 1, rnd.randint(0, 2**32 - 1)]))})
        maybe("placed", {"dt": datetime.datetime(rnd.randint(1900, 2100), rnd.randint(1, 12), rnd.randint(1, 28),
                                                rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59)).strftime("%Y-%m-%dT%H:%M:%SZ")})
        maybe("due", {"date": datetime.date(rnd.randint(1900, 2100), rnd.randint(1, 12), rnd.randint(1, 28)).isoformat()})
        maybe("at", {"time": "%02d:%02d:%02d" % (rnd.randint(0, 23), rnd.randint(0, 59), rnd.randint(0, 59))})
        maybe("wait", {"dur": str(rnd.choice([0, 59, 3600, 86400 + 7200 + 3, rnd.randint(0, 10**7)]))})
        maybe("rush", {"bool": rnd.random() < 0.5})
        maybe("weight", {"dbl": repr(rnd.choice([0.0, -1.5, 1e20, 1e-7, 3.141592653589793, rnd.uniform(-1e6, 1e6)]))})
        maybe("ratio", {"dbl": repr(rnd.choice([0.5, -0.25, 2.0, 1024.0]))})
        maybe("color", {"text": rnd.choice(["red", "green", "blue"])})
        maybe("blob", {"hex": bytes(rnd.randint(0, 255) for _ in range(rnd.randint(0, 9))).hex()})
        maybe("note", {"text": text()})
        if rnd.random() < 0.8:
            items = []
            for _ in range(rnd.randint(0, 3)):
                it = {"sku": {"text": "S" + str(rnd.randint(0, 999))}}
                if rnd.random() < 0.8:
                    # spyne refuses an int32's text past 10 characters, so a
                    # 10-digit negative one is refused by it (zeep's too)
                    it["qty"] = {"int": str(rnd.randint(-999999999, 2**31 - 1))}
                if rnd.random() < 0.8:
                    it["price"] = {"dec": dec()}
                items.append(it)
            o["items"] = {"Item": items}
        op = "order"
        if i % 3 == 2:
            op = "special"
            if rnd.random() < 0.8:
                o["reason"] = {"text": text()}
        cases.append({"op": op, "version": "1.1" if i % 2 == 0 else "1.2", "o": o})
    json.dump(cases, sys.stdout, ensure_ascii=False)

def to_python(v):
    if isinstance(v, dict) and len(v) == 1:
        (k, x), = v.items()
        if k == "int": return int(x)
        if k == "dec": return decimal.Decimal(x)
        if k == "dbl": return float(x)
        if k == "dt": return datetime.datetime.strptime(x, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=datetime.timezone.utc)
        if k == "date": return datetime.date.fromisoformat(x)
        if k == "time": return datetime.time.fromisoformat(x)
        if k == "dur": return datetime.timedelta(seconds=int(x))
        if k == "bool": return x
        if k == "hex": return bytes.fromhex(x)
        if k == "text": return x
    if isinstance(v, dict):
        return {k: to_python(x) for k, x in v.items()}
    if isinstance(v, list):
        return [to_python(x) for x in v]
    raise ValueError(repr(v))

def canon(v):
    if v is None: return "null"
    if isinstance(v, bool): return "bool:" + ("true" if v else "false")
    if isinstance(v, int): return "num:" + str(v)
    if isinstance(v, decimal.Decimal):
        t = format(v.normalize(), "f")
        return "num:" + (t if t != "-0" else "0")
    if isinstance(v, float):
        # gBASIC writes an integral double without ".0"
        return "num:" + (str(int(v)) if v.is_integer() and abs(v) < 1e16 else repr(v))
    if isinstance(v, datetime.datetime): return "dt:" + v.astimezone(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    if isinstance(v, datetime.date): return "date:" + v.isoformat()
    if isinstance(v, datetime.time): return "time:" + v.strftime("%H:%M:%S")
    if isinstance(v, datetime.timedelta): return "dur:" + str(int(v.total_seconds()))
    if isinstance(v, bytes): return "s:" + v.hex()     # bytes are text in gBASIC
    if isinstance(v, str): return "s:" + v.encode("utf-8").hex()
    if isinstance(v, dict): return "{" + ",".join(k + ":" + canon(x) for k, x in v.items()) + "}"
    if isinstance(v, list): return "[" + ",".join(canon(x) for x in v) + "]"
    raise ValueError(repr(v))

def check(port, cases_file, answers_file):
    import zeep
    from zeep.helpers import serialize_object
    cases = json.load(open(cases_file, encoding="utf-8"))
    ours = {}
    import re
    empty = re.compile(r"\{(?:[A-Za-z_]+:(?:\[\]|null),?)+\}")
    for line in open(answers_file, encoding="utf-8"):
        if line.startswith("ANSWER "):
            _, i, text = line.rstrip("\n").split(" ", 2)
            # an element of a complex type that is THERE and empty (spyne's
            # <items/>) zeep reads as None, as if it were absent; ours is the
            # record it is, its fields empty. And an empty xs:string element
            # zeep reads as None; it is the empty text. The differences
            # allowed, both zeep's reading of an element that is there.
            text = re.sub(r":s:(?=[,}\]])", ":null", text)
            ours[int(i)] = empty.sub("null", text)
    clients = {v: zeep.Client(f"http://127.0.0.1:{port}/soap{v.replace('.', '')}?wsdl") for v in ("1.1", "1.2")}
    bad = 0
    for i, c in enumerate(cases):
        s = clients[c["version"]].service
        r = getattr(s, c["op"])(to_python(c["o"]))
        theirs = canon(serialize_object(r, dict))
        if ours.get(i) != theirs:
            bad += 1
            if bad <= 5:
                print(f"case {i} ({c['op']}, SOAP {c['version']}):\n  ours  {ours.get(i)}\n  zeep  {theirs}")
    print(f"{len(cases)} calls, {len(ours)} answers, {bad} differences")
    sys.exit(1 if bad or len(ours) != len(cases) else 0)

if sys.argv[1] == "gen":
    gen(int(sys.argv[2]), int(sys.argv[3]))
else:
    check(sys.argv[2], sys.argv[3], sys.argv[4])
