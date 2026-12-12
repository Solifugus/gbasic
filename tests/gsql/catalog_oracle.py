#!/usr/bin/env python3
"""The G-SQL catalog held to SQLite's (tests/run_gsql_module.sh, tier catalog).

catalog_oracle.py gen SEED COUNT DIR   writes DIR/schema_N.sql, COUNT random schemas
catalog_oracle.py check DIR            reads DIR/gsql_N.json (what gbasic's catalog
                                       answered for schema_N.sql) and judges each
                                       against SQLite, which runs the same DDL

THE ORACLE IS SQLITE'S OWN CATALOG, read by its PRAGMAs (table_info,
foreign_key_list, index_list, index_xinfo), never by gbasic: the tables and
views, each table's columns in order with their defaults' SQL text, the
primary key's columns in key order, every foreign key's column pairs (an
implicit parent column resolved to the parent's key) and its ON DELETE, and
every created index's columns, uniqueness and direction.

One rule is the oracle's, said here: SQLite reports a primary key column as
nullable, which the ODBC page records as wrong; G-SQL's key columns are NOT
NULL, so the expected NULLABLE is "not notnull and not in the key".
"""
import json
import os
import random
import sqlite3
import sys

KINDS = ["integer", "text", "boolean", "number", "date"]


def gen_schema(rng):
    stmts, tables = [], []
    ntab = rng.randint(1, 5)
    for t in range(ntab):
        name = f"t{t}"
        ncol = rng.randint(1, 6)
        cols = []
        for c in range(ncol):
            # the first column an integer, so most tables can be a parent
            kind = "integer" if c == 0 else rng.choice(KINDS)
            parts = [f"c{c}", kind]
            if rng.random() < 0.3:
                parts.append("not null")
            if rng.random() < 0.3:
                if kind == "integer":
                    parts.append(f"default {rng.randint(-5, 99)}")
                elif kind == "text":
                    parts.append(rng.choice(["default 'x'", "default 'it''s'", "default ''"]))
            cols.append((f"c{c}", kind, parts))
        keyed = [c for c in cols if c[1] in ("integer", "text")]
        key = []
        roll = rng.random()
        if roll < 0.6:
            key = ["c0"]
        elif roll < 0.85 and keyed:
            key = [c[0] for c in rng.sample(keyed, rng.randint(1, min(2, len(keyed))))]
        fks = []
        parents = [p for p in tables if len(p["key"]) == 1 and p["keykind"] == "integer"]
        for c in cols:
            if c[1] == "integer" and c[0] not in key and parents and rng.random() < 0.6:
                p = rng.choice(parents)
                fks.append((c[0], p["name"], rng.random() < 0.5, rng.random() < 0.5))
        defs = [" ".join(c[2]) for c in cols]
        if key:
            defs.append("primary key (" + ", ".join(key) + ")")
        for col, parent, explicit, cascade in fks:
            ref = f"references {parent}" + (f" ({tables_by(tables, parent)['key'][0]})" if explicit else "")
            defs.append(f"foreign key ({col}) {ref}" + (" on delete cascade" if cascade else ""))
        stmts.append(f"create table {name} ({', '.join(defs)})")
        keykind = next((c[1] for c in cols if key and c[0] == key[0]), None)
        tables.append({"name": name, "key": key, "keykind": keykind, "cols": cols})
        for i in range(rng.randint(0, 2)):
            nonkey = [c for c in cols if c[1] in ("integer", "text", "date", "number")]
            if not nonkey:
                break
            pick = rng.sample(nonkey, rng.randint(1, min(2, len(nonkey))))
            parts = [c[0] + (" desc" if rng.random() < 0.4 else "") for c in pick]
            uniq = "unique " if rng.random() < 0.3 else ""
            stmts.append(f"create {uniq}index ix_{name}_{i} on {name} ({', '.join(parts)})")
    if tables and rng.random() < 0.5:
        stmts.append(f"create view v0 as select * from {tables[0]['name']}")
    return stmts


def tables_by(tables, name):
    return next(t for t in tables if t["name"] == name)


def sqlite_catalog(stmts):
    db = sqlite3.connect(":memory:")
    for s in stmts:
        db.execute(s)
    out = {"tables": [], "columns": [], "pkeys": [], "fkeys": [], "indexes": []}
    names = [r[0] for r in db.execute("select name from sqlite_master where type = 'table' order by name")]
    views = [r[0] for r in db.execute("select name from sqlite_master where type = 'view' order by name")]
    out["tables"] = [[n, "TABLE"] for n in names] + [[n, "VIEW"] for n in views]
    keys = {}
    for t in names:
        info = list(db.execute(f"pragma table_info({t})"))
        key = sorted([r for r in info if r[5] > 0], key=lambda r: r[5])
        keys[t] = [r[1] for r in key]
        for cid, name, typ, notnull, dflt, pk in info:
            nullable = 0 if (notnull or pk) else 1
            out["columns"].append([t, name, cid + 1, nullable, dflt])
        for i, r in enumerate(key):
            out["pkeys"].append([t, r[1], i + 1])
    for t in names:
        rows = list(db.execute(f"pragma foreign_key_list({t})"))
        for fid in sorted({r[0] for r in rows}):
            pairs = sorted([r for r in rows if r[0] == fid], key=lambda r: r[1])
            for seq, r in enumerate(pairs):
                parent, frm, to, on_delete = r[2], r[3], r[4], r[6]
                if to is None:
                    to = keys[parent][seq]
                out["fkeys"].append([parent, to, t, frm, seq + 1, 0 if on_delete == "CASCADE" else 3])
    for t in names:
        for seq, name, unique, origin, partial in db.execute(f"pragma index_list({t})"):
            if origin != "c":
                continue
            cols = [r for r in db.execute(f"pragma index_xinfo({name})") if r[5]]
            for i, r in enumerate(cols):
                out["indexes"].append([t, name, 0 if unique else 1, i + 1, r[2], "D" if r[3] else "A"])
    return out


def gsql_catalog(answer):
    out = {
        "tables": [[r["TABLE_NAME"], r["TABLE_TYPE"]] for r in answer["tables"]],
        "columns": [[r["TABLE_NAME"], r["COLUMN_NAME"], r["ORDINAL_POSITION"], r["NULLABLE"], r["COLUMN_DEF"]]
                    for r in answer["columns"]],
        "pkeys": [[r["TABLE_NAME"], r["COLUMN_NAME"], r["KEY_SEQ"]] for r in answer["pkeys"]],
        "fkeys": [[r["PKTABLE_NAME"], r["PKCOLUMN_NAME"], r["FKTABLE_NAME"], r["FKCOLUMN_NAME"], r["KEY_SEQ"],
                   r["DELETE_RULE"]] for r in answer["fkeys"]],
        "indexes": [[r["TABLE_NAME"], r["INDEX_NAME"], r["NON_UNIQUE"], r["ORDINAL_POSITION"], r["COLUMN_NAME"],
                     r["ASC_OR_DESC"]] for r in answer["indexes"]],
    }
    return out


def main():
    if sys.argv[1] == "gen":
        seed, count, d = int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
        rng = random.Random(seed)
        for n in range(count):
            with open(os.path.join(d, f"schema_{n}.sql"), "w", newline="\n") as f:
                f.write("\n".join(gen_schema(rng)) + "\n")
        return 0
    d = sys.argv[2]
    n = 0
    bad = 0
    census = {"tables": 0, "columns": 0, "pkeys": 0, "fkeys": 0, "indexes": 0, "views": 0, "defaults": 0,
              "cascades": 0, "desc": 0}
    while os.path.exists(os.path.join(d, f"schema_{n}.sql")):
        stmts = [s for s in open(os.path.join(d, f"schema_{n}.sql")).read().split("\n") if s]
        want = sqlite_catalog(stmts)
        answer = os.path.join(d, f"gsql_{n}.json")
        if not os.path.exists(answer):
            print(f"MISMATCH schema_{n}: gbasic wrote no answer (its catalog_dump stopped)")
            bad += 1
            n += 1
            continue
        got = gsql_catalog(json.load(open(answer)))
        for part in want:
            # every table's rows, in the catalog's own order: sort both by their fields
            w, g = sorted(map(json.dumps, want[part])), sorted(map(json.dumps, got[part]))
            if w != g and bad < 8:
                print(f"MISMATCH schema_{n} {part}:\n  sqlite {w}\n  gsql   {g}\n  ddl {stmts}")
            bad += w != g
        census["tables"] += len(want["tables"])
        census["views"] += sum(1 for t in want["tables"] if t[1] == "VIEW")
        census["columns"] += len(want["columns"])
        census["defaults"] += sum(1 for c in want["columns"] if c[4] is not None)
        census["pkeys"] += len(want["pkeys"])
        census["fkeys"] += len(want["fkeys"])
        census["cascades"] += sum(1 for k in want["fkeys"] if k[5] == 0)
        census["indexes"] += len(want["indexes"])
        census["desc"] += sum(1 for i in want["indexes"] if i[5] == "D")
        n += 1
    print(f"schemas: {n}")
    print("census: " + json.dumps(census))
    print(f"mismatches: {bad}")
    floors = {"views": 10, "defaults": 20, "fkeys": 30, "cascades": 10, "indexes": 30, "desc": 10}
    low = [k for k, v in floors.items() if census[k] < v]
    if low:
        print(f"BROKEN: the generator made too few {low}")
        return 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
