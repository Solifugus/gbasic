#!/usr/bin/env bash
# The AI cookbook (docs/ai_cookbook.md) on the shared cookbook harness: RUN,
# CODE, OUTPUT and COVER over examples/ai_cookbook/*.bas -- the stack fitting
# together: chunk, embed and store in G-SQL, search with the permission
# filter, an agent with tools, the toolset over MCP, the run traced, the
# answers evaluated, two versions compared. NO MODEL IS CALLED: the embedder
# and the chat model are stand-ins in examples/ai_cookbook/lib/stack.bas,
# handed to llm through llm.with_transport, the seam a live provider takes.
# Skips when the build has no webclient (llm loads it) or no G-SQL (the
# store).
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
COOKBOOK=ai
RECIPE_GLOB='examples/ai_cookbook/*.bas'

cookbook_precheck() {
    . tests/build_has.sh
    if ! build_has webclient; then
        printf 'SKIP run_ai_cookbook (this build has no webclient, which llm loads -- the cookbook was NOT run)\n'
        exit 0
    fi
    local probe out
    probe="$(mktemp)"
    printf 'load gsql\nprint "loaded"\n' > "$probe.bas"
    out=$(./gbasic "$probe.bas" 2>&1)
    rm -f "$probe" "$probe.bas"
    if [ "$out" != loaded ]; then
        printf 'SKIP run_ai_cookbook (this build has no G-SQL, the store: %s -- the cookbook was NOT run)\n' "$out"
        exit 0
    fi
}

. "$(dirname "$0")/cookbook_harness.sh"
