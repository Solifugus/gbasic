#!/usr/bin/env python3
"""The oracle half of run_web_openapi.sh's oracle tier.

THE SPECIFICATION CANNOT LIE (docs/web_openapi_console_design.md §3.1): the
document a server publishes is made from the same headers that check its
requests, so a request the published schema admits must be answered, and one
it refuses must be refused with a 400 problem. This reads /openapi.json from a
live server, holds it to the OpenAPI 3.1 specification (openapi_spec_validator),
generates request bodies for the POST route from the published schema --
valid ones and near misses (a field missing, added, null, of another JSON
type, a date the calendar has not got, a time of day past 23:59, units out of
order, money past its places, forms RFC 3339 allows and the schema does not)
-- judges each with jsonschema (Draft 2020-12 with formats asserted), never
with gBASIC, and sends it. Every answer is then held to the schema the
document gives for its status: a 200 to the route's answer schema, a 400 to
the Problem schema.

    oracle.py BASE_URL COUNT SEED

Prints one summary line; exits 1 with the first disagreements.
"""
import copy
import json
import random
import sys
import urllib.error
import urllib.request

from jsonschema import Draft202012Validator
from openapi_spec_validator import validate as validate_openapi

BASE, COUNT, SEED = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rnd = random.Random(SEED)


def fetch(method, path, body=None):
    data = None if body is None else body.encode()
    req = urllib.request.Request(BASE + path, data=data, method=method)
    if data is not None:
        req.add_header("content-type", "application/json")
    try:
        with urllib.request.urlopen(req, timeout=10) as r:
            return r.status, r.headers.get("content-type", ""), r.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.headers.get("content-type", ""), e.read().decode()


status, ctype, text = fetch("GET", "/openapi.json")
if status != 200 or not ctype.startswith("application/json"):
    sys.exit(f"FAIL /openapi.json answered {status} {ctype}")
doc = json.loads(text)
validate_openapi(doc)


def validator(ref):
    root = {"$ref": ref, "components": doc["components"]}
    return Draft202012Validator(root, format_checker=Draft202012Validator.FORMAT_CHECKER)


def resolve(s):
    while "$ref" in s:
        s = doc["components"]["schemas"][s["$ref"].rsplit("/", 1)[1]]
    return s


def kind(s):
    if s.get("type") != "string":
        return s.get("type", "any")
    if s.get("format") in ("date", "date-time"):
        return s["format"]
    p = s.get("pattern", "")
    if "year" in p:
        return "duration"
    if p.startswith("^([01]"):
        return "time"
    if p.startswith("^-?[0-9]{1,"):
        return "money"
    return "string"


def good(s):
    s = resolve(s)
    k = kind(s)
    if k == "object":
        out = {}
        for name, sub in s["properties"].items():
            if name in s.get("required", []) or rnd.random() < 0.5:
                out[name] = good(sub)
        return out
    if k == "array":
        n = s.get("maxItems", rnd.randint(1, 4))
        return [rnd.choice([rnd.randint(-9, 9), round(rnd.uniform(-1, 1), 4)]) for _ in range(n)]
    if k == "number":
        return rnd.choice([rnd.randint(-10**6, 10**6), round(rnd.uniform(-1e4, 1e4), 3), 0])
    if k == "boolean":
        return rnd.random() < 0.5
    if k == "date":
        return f"{rnd.randint(1900, 2100):04d}-{rnd.randint(1, 12):02d}-{rnd.randint(1, 28):02d}"
    if k == "date-time":
        zone = rnd.choice(["Z", "+05:30", "-08:00", "+00:00"])
        return (f"{rnd.randint(1970, 2099):04d}-{rnd.randint(1, 12):02d}-{rnd.randint(1, 28):02d}"
                f"T{rnd.randint(0, 23):02d}:{rnd.randint(0, 59):02d}:{rnd.randint(0, 59):02d}{zone}")
    if k == "time":
        t = f"{rnd.randint(0, 23):02d}:{rnd.randint(0, 59):02d}"
        return t + (f":{rnd.randint(0, 59):02d}" if rnd.random() < 0.5 else "")
    if k == "duration":
        units = ["year", "month", "week", "day", "hour", "minute", "second"]
        chosen = sorted(rnd.sample(range(7), rnd.randint(1, 3)))
        parts = []
        for i in chosen:
            n = rnd.randint(1, 40)
            parts.append(f"{n} {units[i]}" + ("" if n == 1 else "s"))
        return " ".join(parts)
    if k == "money":
        return f"{rnd.randint(0, 99999)}.{rnd.randint(0, 99):02d}"
    if k == "string":
        return rnd.choice(["", "a-1", "ünïcode", "x" * rnd.randint(1, 40), "line\nbreak", "q\"uote"])
    return rnd.choice([1, "x", None, [1, 2], {"a": 1}])


NEAR = {
    "date": ["2026-02-30", "2026-1-05", "2026-13-01", "2026-12-01T00:00:00Z", "26-12-01", "2026/12/01"],
    "date-time": ["2026-12-01t10:00:00Z", "2026-12-01T10:00:00.5Z", "2026-12-01T10:00:00",
                  "2026-12-01 10:00:00Z", "2026-02-30T10:00:00Z", "2026-12-01T24:00:00Z"],
    "time": ["24:00", "9:30", "12:60", "12:00:00Z", "noon", "09"],
    "duration": ["2 hours 1 day", "PT1H", "1 hour 1 hour", "1hour", "one day", "1 days 2", "1  hour", "+1 hour"],
    "money": ["1.1234567", "1e3", "12.", ".5", "+12", " 12", "1,000.00", "$12.00", "12.00 USD", "12.5"],
    "number": ["12", "1e3", True, None],
    "boolean": ["true", 1, 0],
    "string": [12, True, ["a"], {"a": 1}],
    "array": [[1, 2], [1, 2, 3, 4], [], ["1", 2, 3], "1,2,3", [1, None, 3]],
}


def paths(v, s, at=()):
    """Every (path, schema) of fields present in v."""
    s = resolve(s)
    out = []
    if isinstance(v, dict) and kind(s) == "object":
        for name, sub in v.items():
            if name in s["properties"]:
                out.append((at + (name,), s["properties"][name]))
                out.extend(paths(sub, s["properties"][name], at + (name,)))
    return out


def objects(v, s, at=()):
    s = resolve(s)
    out = [(at, s)] if isinstance(v, dict) and kind(s) == "object" else []
    if isinstance(v, dict) and kind(s) == "object":
        for name, sub in v.items():
            if name in s["properties"]:
                out.extend(objects(sub, s["properties"][name], at + (name,)))
    return out


def at_path(v, path):
    for p in path[:-1]:
        v = v[p]
    return v


def near_miss(v, s):
    v = copy.deepcopy(v)
    how = rnd.choice(["drop", "add", "null", "type", "form", "form", "form"])
    objs = objects(v, s)
    if how == "drop":
        at, o = rnd.choice(objs)
        req = [r for r in o.get("required", [])]
        if req:
            target = at_path(v, at + ("x",)) if at else v
            target.pop(rnd.choice(req), None)
            return v
    if how == "add":
        at, o = rnd.choice(objs)
        target = at_path(v, at + ("x",)) if at else v
        target[rnd.choice(["extra", "Customer", "due ", "id"])] = 1
        return v
    fields = paths(v, s)
    if not fields:
        return v
    path, sub = rnd.choice(fields)
    k = kind(resolve(sub))
    parent = at_path(v, path)
    if how == "null":
        parent[path[-1]] = None
    elif how == "type" or k not in NEAR:
        parent[path[-1]] = rnd.choice([7, "seven", True, [7], {"seven": 7}])
    else:
        parent[path[-1]] = rnd.choice(NEAR[k])
    return v


routes = []
for path, ops in doc["paths"].items():
    for verb, op in ops.items():
        if "requestBody" in op:
            body_ref = op["requestBody"]["content"]["application/json"]["schema"]["$ref"]
            answer_schema = op["responses"]["200"]["content"]["application/json"]["schema"]
            routes.append((verb.upper(), path, {"$ref": body_ref}, validator(body_ref),
                           Draft202012Validator({**answer_schema, "components": doc["components"]},
                                                format_checker=Draft202012Validator.FORMAT_CHECKER)))
if not routes:
    sys.exit("FAIL no route with a body in the document")
problem_v = validator("#/components/schemas/Problem")

admitted = refused = 0
bad = []
for i in range(COUNT):
    verb, path, body_schema, body_v, answer_v = routes[(i // 2) % len(routes)]
    v = good(body_schema)
    if i % 2:
        v = near_miss(v, body_schema)
    ok = body_v.is_valid(v)
    st, ct, text = fetch(verb, path, json.dumps(v))
    answer = json.loads(text) if text else None
    if ok:
        admitted += 1
        if st != 200:
            bad.append(f"admitted by the schema, answered {st}: {json.dumps(v)} -> {text}")
        elif not answer_v.is_valid(answer):
            bad.append(f"a 200 its own schema refuses: {text} "
                       f"({next(answer_v.iter_errors(answer)).message})")
    else:
        refused += 1
        if st != 400:
            why = next(body_v.iter_errors(v)).message
            bad.append(f"refused by the schema ({why}), answered {st}: {json.dumps(v)} -> {text}")
        elif not ct.startswith("application/problem+json") or not problem_v.is_valid(answer):
            bad.append(f"a 400 that is not a problem: {ct} {text}")
    if len(bad) >= 5:
        break

if bad:
    print("FAIL oracle:")
    for b in bad:
        print("   ", b[:400])
    sys.exit(1)
print(f"admitted {admitted} refused {refused}")
