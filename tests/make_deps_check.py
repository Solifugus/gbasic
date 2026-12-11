#!/usr/bin/env python3
"""Every object's hand-written header list holds the headers its source includes.

run_make_deps.sh. The Makefile lists each object's prerequisites by hand, and
`make` rebuilds an object only when one of them changes. A header its source
includes and its rule leaves out is a header whose change leaves that object
STALE: measured 2026-11-07, adding TOKEN_TRY to include/lexer.h renumbered the
tokens, src/frontend.o (whose rule omitted lexer.h) kept the old numbers, and
its token scan for unused `sql` blocks missed every use -- warning 2121 in two
suites of the gate, until a `make clean` elsewhere in the run rebuilt it.

Usage: make_deps_check.py MAKEFILE -- prints one line per gap, exits 1 if any.
"""
import os
import re
import sys

mk = open(sys.argv[1]).read()
mk = re.sub(r'\\\n', ' ', mk)
rules = {}
for line in mk.split('\n'):
    m = re.match(r'^(src/[\w/]+\.o)\s*:(?!=)(.*)$', line)
    if m and 'CPPFLAGS' not in m.group(2):
        rules[m.group(1)] = rules.get(m.group(1), '') + ' ' + m.group(2)
wildcards = lambda p: [re.compile('^' + re.escape(w).replace(r'\*', '[^/]*') + '$')
                       for w in re.findall(r'\$\(wildcard ([^)]+)\)', p)]
gaps = 0
checked = 0
for obj, prereq in sorted(rules.items()):
    src = next((obj[:-2] + e for e in ('.c', '.cpp') if os.path.exists(obj[:-2] + e)), None)
    if not src:
        continue
    checked += 1
    listed = set(prereq.split())
    pats = wildcards(prereq)
    # the source, and every .c the rule lists beside it (eval.c includes the
    # modules), each resolving its own quoted includes from its own folder
    files = [src] + [c for c in listed if c.endswith('.c') and c != src and os.path.exists(c)]
    incs = set()
    for f in files:
        # READ AS BYTES. A source's own encoding is not this check's question --
        # an include line is ASCII -- and `open(f)` uses the LOCALE's encoding,
        # which on Windows is cp1252: src/eval.c holds a byte cp1252 has no
        # character for, so every run there died with a UnicodeDecodeError and
        # the suite's own control went unreported (measured on the win11 VM,
        # 2026-12-11).
        for h in re.findall(rb'#include "([^"]+)"', open(f, 'rb').read()):
            h = h.decode('ascii', 'replace')
            incs.add((os.path.dirname(f), h))
    for base, h in sorted(incs):
        cands = [os.path.normpath(os.path.join(base, h)), os.path.join('include', h)]
        real = next((c for c in cands if os.path.exists(c)), None)
        if not real:
            continue   # a system header
        if real in listed or any(p.match(real) for p in pats):
            continue
        # AN INCLUDED .c IS A PREREQUISITE TOO (2026-11-27): src/modules/vector.c
        # was left out of eval.o's rule, so a change to it alone rebuilt nothing,
        # and two perturbations of it were measured against the unperturbed
        # binary -- "green" for a change that was never compiled.
        print('%s: %s includes %s, which its rule does not list' % (obj, src, real))
        gaps += 1
print('checked %d object rules, %d gaps' % (checked, gaps))
sys.exit(1 if gaps else 0)
