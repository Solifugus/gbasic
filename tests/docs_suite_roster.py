# Every suite must appear in CLAUDE.md's roster. See the `suite roster` check in
# run_docs_gate.sh for why a missing row is a real defect and not a formality.
import glob, os, re, sys

suites = sorted(os.path.basename(p) for p in glob.glob('tests/run_*.sh')
                if os.path.basename(p) != 'run_all.sh')
roster = open('CLAUDE.md', encoding='utf-8').read()

missing = [s for s in suites if s not in roster]

# THE VACUITY GUARD, FIRST: a glob that stopped matching, or a CLAUDE.md that
# could not be read, satisfies "nothing is missing" perfectly.
if len(suites) < 250 or len(roster) < 10000:
    print("derivation broken: %d suites globbed, CLAUDE.md %d bytes -- this check, not the roster"
          % (len(suites), len(roster)))
    sys.exit(1)

for s in missing:
    print("CLAUDE.md has no row for tests/%s" % s)

print("%d suites, %d on the roster" % (len(suites), len(suites) - len(missing)))
sys.exit(1 if missing else 0)
