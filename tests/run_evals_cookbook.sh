#!/usr/bin/env bash
# The evals cookbook (docs/evals_cookbook.md) on the shared cookbook harness:
# RUN, CODE, OUTPUT and COVER over examples/evals_cookbook/*.bas. No model is
# called: recipe 3 records the judge's replies as llm.replay fixtures in a
# scratch directory and scores through them. Skips when the build has no
# webclient, which llm loads and evals loads llm.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
COOKBOOK=evals
RECIPE_GLOB='examples/evals_cookbook/*.bas'

cookbook_precheck() {
    . tests/build_has.sh
    if ! build_has webclient; then
        printf 'SKIP run_evals_cookbook (this build has no webclient, which llm loads and evals loads llm -- the cookbook was NOT run)\n'
        exit 0
    fi
}

. "$(dirname "$0")/cookbook_harness.sh"
