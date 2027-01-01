#!/usr/bin/env bash
# The chunk cookbook (docs/chunk_cookbook.md) on the shared cookbook harness:
# RUN (every recipe's stdout equals its committed .out), CODE (every code
# block equals its .bas), OUTPUT (every output block equals its .out) and
# COVER (every recipe documented, every marker backed by a file). The eight
# recipes read examples/chunk_cookbook/report.md and nothing outside the
# tree; chunk is pure gBASIC over the core, so this never skips.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
COOKBOOK=chunk
RECIPE_GLOB='examples/chunk_cookbook/*.bas'

. "$(dirname "$0")/cookbook_harness.sh"
