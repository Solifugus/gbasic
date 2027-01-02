#!/usr/bin/env bash
# THE ONE DEFINITION of "this change is only libraries, tests, docs and
# examples" -- the condition under which the narrow gate
# (`tests/run_all.sh --library`) is allowed to authorize a push.
#
# Reads paths on stdin, prints the ones that are NOT within it. Empty output
# means the change qualifies. Two readers share it, and they must agree or the
# gate would authorize what the push check forbids (or the reverse):
#   tests/run_all.sh     refuses to run --library at all for a wider change
#   tools/push_ready.sh  refuses to ACCEPT a narrow stamp for a wider history
#
# Two rules, both by path:
#   1. it must live under stdlib/, tests/, docs/ or examples/, or be a
#      top-level .md
#   2. it must not be one of the SHARED HARNESSES, which live under tests/ and
#      are substrate: every suite sources them, so a change there has every
#      suite as a dependent. This is the same list tests/run_all.sh's
#      --changed substrate rule carries, for the same reason.
set -u
paths="$(cat)"
{
    printf '%s\n' "$paths" | grep -vE '^(stdlib/|tests/|docs/|examples/|[A-Za-z0-9_]+\.md$)' || true
    printf '%s\n' "$paths" | grep -E '^tests/(run_all|portable|premise|build_has|valgrind_tier|cookbook_harness)\.sh$' || true
} | sed '/^$/d' | sort -u
