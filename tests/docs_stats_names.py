# Every `stats.X` the two statistics cookbooks name must be a function
# stdlib/stats.bas defines. See the `stats names` check in run_docs_gate.sh for
# why these two pages need it and the other cookbooks do not.
import re, sys

defined = set(re.findall(r'^\s*function\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(',
                         open('stdlib/stats.bas', encoding='utf-8').read(), re.M))
pages = ['docs/cookbook_econometrics_finance.md', 'docs/cookbook_social_behavioral.md']
named = {}
for d in pages:
    for n in re.findall(r'stats\.([A-Za-z_][A-Za-z0-9_]*)',
                        open(d, encoding='utf-8').read()):
        if n != 'bas':                      # `stdlib/stats.bas`, the path
            named.setdefault(n, d)

# THE VACUITY GUARD FIRST: both halves are satisfied by extracting nothing, and
# a broken derivation makes EVERY name look undefined -- so it is reported
# before the names, or the caller (which prints the first ten lines) would see
# ten invented documentation defects and not the one real cause. Measured: with
# the `function` pattern broken this printed 73 names and then the truth.
if len(defined) < 150 or len(named) < 60:
    print("derivation broken: %d functions defined, %d names read"
          " -- this check, not the pages" % (len(defined), len(named)))
    sys.exit(1)

bad = sorted(n for n in named if n not in defined)
for n in bad:
    print("%s names stats.%s, which stdlib/stats.bas does not define" % (named[n], n))

print("%d names across %d functions" % (len(named), len(defined)))
sys.exit(1 if bad else 0)
