#!/usr/bin/env bash
# The trace cookbook (docs/trace_cookbook.md) on the shared cookbook harness:
# RUN, CODE, OUTPUT and COVER over examples/trace_cookbook/*.bas. Every
# recipe gives its clock readings as `at:`, so the page's figures are the
# contract's arithmetic and not the machine's; ids are random, so a recipe
# prints what is true of them (length, equality), never an id. trace is pure
# gBASIC over unconditional builtins, so this never skips.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
COOKBOOK=trace
RECIPE_GLOB='examples/trace_cookbook/*.bas'

. "$(dirname "$0")/cookbook_harness.sh"
