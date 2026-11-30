#!/usr/bin/env python3
"""How the VS Code grammar colours real gBASIC, asserted (tests/run_editor_grammar.sh).

A grammar's failure is a WRONG COLOUR, which nothing else in the tree can see:
the old one coloured `r.count` as a builtin and `resume` as a keyword, and did
not know `do`/`until` existed. This applies the generated grammar the way a
TextMate engine does -- at each position the EARLIEST match wins, ties go to
the pattern listed first, a begin/end rule (a string) consumes to its end -- and
asserts the scope of named tokens in lines written the way gBASIC is written.

Python's `re` stands in for Oniguruma; every construct the grammar uses
(lookbehind, lookahead, alternation) means the same in both.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GRAMMAR = json.loads((ROOT / "editors/vscode/gbasic/syntaxes/gbasic.tmLanguage.json").read_text(encoding="utf-8"))
CONFIG = json.loads((ROOT / "editors/vscode/gbasic/language-configuration.json").read_text(encoding="utf-8"))


def flatten(patterns):
    """Top-level patterns with includes resolved, in order."""
    out = []
    for p in patterns:
        if "include" in p:
            rule = GRAMMAR["repository"][p["include"][1:]]
            out.extend(flatten(rule["patterns"]) if "patterns" in rule and "begin" not in rule else [rule])
        else:
            out.append(p)
    return out


RULES = flatten(GRAMMAR["patterns"])

# the server block's verbs from the generator's own reading of src/frontend.c,
# so a verb added there must open an indent here too
sys.dont_write_bytecode = True   # importing the generator must leave nothing in the tree
sys.path.insert(0, str(ROOT / "tools"))
import sync_editor_grammars  # noqa: E402
SERVER_VERBS = sync_editor_grammars.server_words()[0]


OPEN = []   # the block a line is inside, as an editor carries it between lines


def tokenize(line):
    """[(text, scope)] for every matched token; unmatched text is skipped."""
    tokens, pos = [], 0
    if OPEN:
        rule = OPEN[-1]
        m = re.compile(rule["end"]).search(line)
        if not m:
            return [(line.strip(), rule["contentName"])]
        OPEN.pop()
        for idx, cap in rule.get("endCaptures", {}).items():
            if m.group(int(idx)):
                tokens.append((m.group(int(idx)), cap["name"]))
        return tokens
    while pos < len(line):
        best = None
        for rule in RULES:
            rx = rule.get("match") or rule.get("begin")
            m = re.compile(rx).search(line, pos)
            if m and (best is None or m.start() < best[1].start()):
                best = (rule, m)
        if best is None:
            break
        rule, m = best
        if "begin" in rule and "contentName" in rule:
            # a block across lines (an sql block): the opener's captures, and
            # the lines after it are the block's until `end` matches
            for idx, cap in rule.get("beginCaptures", {}).items():
                if m.group(int(idx)):
                    tokens.append((m.group(int(idx)), cap["name"]))
            OPEN.append(rule)
            return tokens
        if "begin" in rule:
            end = re.compile(rule["end"]).search(line, m.end())
            stop = end.end() if end else len(line)
            tokens.append((line[m.start():stop], rule["name"]))
            # escapes inside the string, scoped by the string's own patterns
            for inner in rule.get("patterns", []):
                for im in re.finditer(inner["match"], line[m.end():stop]):
                    tokens.append((im.group(0), inner["name"]))
            pos = stop
            continue
        caps = rule.get("captures")
        if caps:
            for idx, cap in caps.items():
                if m.group(int(idx)):
                    tokens.append((m.group(int(idx)), cap["name"]))
        else:
            tokens.append((m.group(0), rule["name"]))
        pos = max(m.end(), pos + 1)
    return tokens


checks = 0
bad = 0


def scope_of(line, text):
    OPEN.clear()    # each single line on its own, as a line nothing opened before
    for t, s in tokenize(line):
        if t == text:
            return s
    return None


def expect(line, text, want):
    """`text` in `line` has scope `want` (None: it is not coloured at all)."""
    global checks, bad
    checks += 1
    got = scope_of(line, text)
    ok = (got is None) if want is None else (got is not None and got.startswith(want))
    if ok:
        print(f"ok   {text!r} in {line!r} -> {got}")
    else:
        bad += 1
        print(f"MISMATCH {text!r} in {line!r}: got {got}, want {want}")


# keywords the old grammar did not know, and one it should never have had
expect("do", "do", "keyword.control")
expect("until attempts !< 3", "until", "keyword.control")
expect("unwatch(inbox.messages)", "unwatch", "keyword.control")
expect("resume = 3", "resume", None)
# a keyword or builtin after a dot is a FIELD (keyword fields, rule.as, r.count)
expect("x = rule.as", "as", None)
expect("n = r.count + 1", "count", None)
expect("n = count(items)", "count", "support.function.builtin")
# a builtin name not being called is a variable
expect("count = 0", "count", None)
# constants, word operators, definitions, the receiver
expect("if x = nothing or y then", "nothing", "constant.language")
expect("if x = nothing or y then", "or", "keyword.operator.word")
expect("function bump(n)", "bump", "entity.name.function")
expect("server shop( port: 8080 )", "shop", "entity.name.type")
expect("    this.balance = this.balance + amount", "this", "variable.language")
# modifiers, inline and as a clause -- and a record literal is NOT one
expect('print {file}"/etc/hostname"', '{file}', "storage.modifier")
expect('when {date}= "2026-10-06"', '{date}', "storage.modifier")
expect('parts {split ","}= line', '{split ","}', "storage.modifier")
expect('r = { a: 1 }', '{ a: 1 }', None)
# numbers: scientific notation and hex; `1e` is the number 1 beside a name
expect("x = 6.02e23", "6.02e23", "constant.numeric")
expect("x = 0xFF", "0xFF", "constant.numeric")
expect("x = 1e", "1e", None)
# strings and escapes; an unknown escape is marked
expect('s = "a\\tb"', '\\t', "constant.character.escape")
expect('s = "a\\qb"', '\\q', "invalid.illegal")
expect('s = "it\'s"', "'s\"", None)          # an apostrophe in a string is not a comment
expect("x = 1 ' a comment", "' a comment", "comment.line")

# words the lexer reads by POSITION (2026-11-29): constructs where they stand
# there, names everywhere else -- each beside its neighbour
expect("shape account", "shape", "keyword.control")
expect("shape account", "account", "entity.name.type")
expect("end shape", "shape", "keyword.control")
expect("shape = 3", "shape", None)
expect("if shape(t) != fam.shape then", "shape", None)
expect("sql add on shop", "sql", "keyword.control")
expect("sql add on shop", "add", "entity.name.type")
expect("end sql", "sql", "keyword.control")
expect('sql = "select 1"', "sql", None)
expect('database shop( file: "shop.gsql" )', "database", "keyword.control")
expect('database shop( file: "shop.gsql" )', "shop", "entity.name.type")
expect("x = r.database", "database", None)
expect("    wait until done", "wait", "keyword.control")
expect("    wait until done", "until", "keyword.control")
expect("wait = 5", "wait", None)
expect('    get "/invoices/{id}"( req, id )', "get", "keyword.control")
expect('    stream "/events"( req )', "stream", "keyword.control")
expect("    end get", "get", "keyword.control")
expect("get = 1", "get", None)
expect('    root "public"', "root", "keyword.control")
expect("root = 2", "root", None)
expect('    web admin( host: "admin.example" )', "web", "keyword.control")
expect("end web", "web", "keyword.control")
expect("h = web.serve(cfg)", "web", None)
expect("    on drain", "drain", "keyword.control")
expect("drain = 0", "drain", None)

# an sql block's body is SQL (2026-11-29, Studio's ask): the opener's words,
# then each line the embedded scope, and `count` there is not gBASIC's builtin
def lines_scope(lines, at, text):
    """scope of `text` on line `at` of `lines`, tokenized in order"""
    OPEN.clear()
    found = None
    for i, line in enumerate(lines):
        toks = tokenize(line)
        if i == at:
            found = next((sc for t, sc in toks if t == text), None)
    OPEN.clear()
    return found


def expect_lines(lines, at, text, want):
    global checks, bad
    checks += 1
    got = lines_scope(lines, at, text)
    ok = (got is None) if want is None else (got is not None and got.startswith(want))
    print(("ok   " if ok else "MISMATCH ") + f"{text!r} on line {at} of an sql block -> {got}, want {want}")
    bad += not ok


block = ["sql add on shop", "    select count(*) from t where id = :id", "end sql", "n = count(xs)"]
expect_lines(block, 0, "sql", "keyword.control")
expect_lines(block, 0, "add", "entity.name.type")
expect_lines(block, 0, "on", "keyword.control")
expect_lines(block, 1, "select count(*) from t where id = :id", "meta.embedded.block.sql")
expect_lines(block, 2, "sql", "keyword.control")
expect_lines(block, 3, "count", "support.function.builtin")
expect_lines(["sql = 1", "n = count(xs)"], 1, "count", "support.function.builtin")

# indentation: what opens a block and what closes one
inc = re.compile(CONFIG["indentationRules"]["increaseIndentPattern"])
dec = re.compile(CONFIG["indentationRules"]["decreaseIndentPattern"])
for line, want_inc in [("if x > 1 then", True), ("if x > 1 then y = 2", False),
                       ("do", True), ("with lock(f)", True), ("else", True),
                       ("for each r in rows", True), ("function f() return 1 end function", False),
                       ("shape account", True), ("sql add on shop", True), ("window app( title: \"x\" )", True),
                       ("watch recalc(a, b)", True), ("web admin( host: \"a\" )", True), ("on drain", True),
                       ("    on save.pressed", True), ("on error goto next", False), ("on error stop", False),
                       ('database shop( file: "s.gsql" )', False), ("shape = 3", False),
                       ('get "/x"( req ) ' + "' the root", True)] + [
                       (f'{verb} "/x"( req )', True) for verb in sorted(SERVER_VERBS)]:
    checks += 1
    if bool(inc.match(line)) == want_inc:
        print(f"ok   indent after {line!r}: {want_inc}")
    else:
        bad += 1
        print(f"MISMATCH indent after {line!r}: want {want_inc}")
for line in ["end if", "next", "until done", "else"]:
    checks += 1
    if dec.match(line):
        print(f"ok   dedent at {line!r}")
    else:
        bad += 1
        print(f"MISMATCH dedent at {line!r}")

if checks < 30:
    print(f"BROKEN: only {checks} checks ran")
    sys.exit(1)
print(f"mismatches: {bad}")
sys.exit(1 if bad else 0)
