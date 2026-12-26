# AGENTS.md

Entry point for Codex (and other coding agents). Thin by design — build, test,
house rules, pointers. The deep architecture guide is `CLAUDE.md`; do not
duplicate language content here.

## What this is

gBASIC (Good BASIC; the "g" is for "Good") is a modern BASIC-family language: a tree-walking interpreter in C11. The single binary `gbasic` lexes, parses, and evaluates `.gbas` files (the default since 2026-12-12; `.bas` and `.gb` are read for good).
See `README.md` for the feature surface, `docs/` for design/reference, and
`CLAUDE.md` for the architecture map (where the weight sits: `src/eval.c` is the
whole runtime).

## Build

```sh
make            # build ./gbasic
make dev        # build every binary: gbasic, libgbasic.a, gbasic-lsp (dev/CI entry)
```

## Test

Golden-file based (a `.bas` plus a sibling `.out` of expected stdout; negatives
pair `.bas` with `.err`). Output is compared byte-for-byte. Run the suites listed
in `CLAUDE.md` (`## Tests`); `make dev` first so `gbasic-lsp` can't rot.

## House rules

These are identical to `CLAUDE.md`'s — follow them exactly:

- **Before writing gBASIC code**, read `docs/ai/START-HERE.md` and follow it
  (`UNLEARN.md` first). gBASIC diverges from QBasic/VB intuition in ways that fail
  silently.
- **When you work around a gBASIC limitation or surprise**, append an entry to
  `/DOGFOOD.md` using its template *before continuing*.
- **Evidence standards:** tests-first where feasible; keep goldens byte-exact (a
  behavioral change that moves a golden is a deliberate, listed rebaseline);
  measure, don't assume; report what you could not verify. Never mark anything
  "verified".
- **Capture the verdict before you shape the output.** Four measurements were
  lost in one day (2026-12-25, the rc4/rc5 sequence) to pipelines and quoting,
  and **every one produced something that looked like success**:
  `tools/build-msix.sh … | tail -12` followed by `RC=$?` captured `tail`'s
  status and reported a failed Windows build as exit 0; `./tests/run_profile.sh
  | grep -E 'innermost|samples'` kept the numbers and dropped the suite's own
  verdict; `rpm -qp --qf` printed empty fields because `rpm` is absent from
  this host, which reads exactly like an empty field in the package; and a
  Windows build sent through `cmd` was split at an unescaped `|`, so the build
  never ran while the previous artifact sat on disk with the same size and the
  same hash. What follows from them:
  - Redirect the whole output to a file, capture `$?` on the next line, THEN
    read the file. Never put a filter between a command and its status.
  - Ask a missing tool's question where the tool exists (a container, the build
    VM). An empty answer from a tool that is not installed cannot be told apart
    from an empty field in the thing being measured.
  - When a command crosses another shell's quoting (`ssh`, `cmd`,
    `bash -lc`), make it prove it ran: delete the artifact first and assert the
    deletion, and compare the new hash against the old. Identical bytes out of
    a rebuild mean the rebuild did not happen.
  - A green line proves the check ran, not that it measured what you think.
    Ask what the check reads, and perturb it: a check that cannot fail against
    the defect it names is not evidence.
- **A destructive suite leaves its build behind.** The suites marked
  `# GATE-LANE: exclusive` rebuild this tree: `run_packaging` does `make clean`
  and a **LEAN** rebuild, `run_platform` switches every optional dependency
  off, `run_examples` does `make clean && make`. `tests/run_all.sh` runs them
  last and restores the tree with `make` afterwards, so a full lane is
  self-contained — but run one BY HAND and the next thing you measure is a
  different binary. On 2026-12-25 that made `run_docs_gate` report
  `has_builtin("password_hash")` false, which reads as a documentation defect
  and is not one. Run `make` before measuring anything else, and treat a result
  taken after a standalone exclusive suite as unverified until repeated.
  `run_all.sh`'s restoring `make` is `|| true`, so a failed restore is silent;
  `./gbasic --modules` is the cheap thing to ask when a result surprises you.
  Giving those suites a build environment of their own is filed as a post-1.0
  engineering improvement (`docs/rc4_qualification.md`).
