#!/usr/bin/env bash
# `llm`: the canonical part-based transcript and keyed replay.
# Step 4 of docs/gbasic_ai_reference_and_primitives.md (its Part 2, items 3-4).
#
# WHY BOTH HALVES. A message is not `{role, content:string}`: after a tool call
# the assistant turn carries text AND tool-call parts, and providers shape
# those differently, so a transcript re-sent in the wrong shape is rejected.
# And `llm.offline` returns ONE fixed file for EVERY request, so it can test a
# single turn and cannot replay a conversation at all -- which is what an agent
# loop needs before it can be tested.
#
# Tiers:
#   TRANSCRIPT one canonical transcript translated for BOTH providers, and the
#              two must DIFFER -- a translator emitting one shape for both
#              satisfies every check that names a single provider, and one of
#              the two providers would reject it. Plus `raw` fidelity, legacy
#              pass-through, the fingerprint's order-independence, and the
#              refusals.
#   REPLAY     the two failures the design names, each as a difference: a
#              volatile system prompt still matches (control: a change outside
#              it does NOT), and a retry replays the SECOND recording. Plus
#              THE CONTROL THAT MAKES THIS A DIFFERENT THING FROM `offline`:
#              the same two turns through `offline` get the same answer.
#   COLLISION  a 32-bit key can collide and a collision would silently serve
#              another request's answer, so the fixture records the canonical
#              text and replay refuses when it does not match.
#   VECTORS    the hash is checked against FNV-1a's OWN published vectors. It
#              lives in the library rather than in `crypto` so that
#              `llm.replay` -- the seam that makes an agent testable -- works
#              in every build, which was measured: with libcrypto compiled out
#              crypto.sha256_hex raises and replay still passes. That is only
#              defensible if the arithmetic is right, and a WRONG hash still
#              works, being deterministic, so nothing else here would notice.
#   EMBED      batch embeddings, with the shuffled-response tier: reading the
#              provider's rows positionally pairs every chunk with another
#              chunk's vector, and nothing raises.
#   PINNED     the canonical rendering is asserted by value, because the
#              committed fixtures are NAMED by it -- otherwise changing the
#              rendering fails every fixture with "no recorded response",
#              which is true and points at the wrong thing.
#   COST       usage, cost and count_tokens (docs/llm_design.md §11): both
#              providers' counts in one shape (OpenAI's cached tokens taken
#              out of input), unknown for a missing count or a missing price,
#              a run priced once from its summed usage told apart from its
#              calls' costs summed (each rounded), the count endpoint keyed
#              apart from a chat; then ORACLE: 3000 random usages and prices
#              priced by Python's decimal from their text, with a control
#              rounding each kind's part alone that must disagree. The oracle
#              skips without python3.
#   VALGRIND
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -euo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
. tests/build_has.sh
if ! build_has webclient; then
    printf 'SKIP tests/run_llm_transcript.sh (this build has no webclient, which llm loads)\n'
    exit 0
fi
export GBASIC_PATH=stdlib

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

run_fixture() { # file minimum-checks label
    local f="$1" min="$2" label="$3"
    if timeout -k 5 120 ./gbasic "$f" >"$work/out" 2>"$work/err"; then
        local checks
        checks="$(sed -n 's/^checks: //p' "$work/out")"
        if ! grep -q '^mismatches: 0$' "$work/out"; then
            grep '^MISMATCH' "$work/out" || true
            fail "$label: the fixture disagreed with itself"
        elif [ -z "$checks" ] || [ "$checks" -lt "$min" ]; then
            fail "$label: only ${checks:-0} checks ran, wanted at least $min"
        else
            pass "$label ($checks checks)"
        fi
        if [ -s "$work/err" ]; then
            cat "$work/err"; fail "$label: unexpected stderr"
        fi
    else
        cat "$work/err"; fail "$label: did not run to completion"
    fi
}

printf 'TIER the canonical transcript, both providers, and the fingerprint\n'
run_fixture tests/llm_transcript_test.bas 37 "transcript"

printf 'TIER keyed replay, its controls, and the collision guard\n'
run_fixture tests/llm_replay_test.bas 10 "replay"

printf 'TIER batch embeddings, placed by index\n'
# THE ORDER IS WHAT GOES SILENTLY WRONG. The API returns rows carrying an
# `index` and does not promise they arrive sorted; read positionally, every
# chunk is paired with another chunk's vector and NOTHING RAISES -- the store
# fills, retrieval answers, and the documents are wrong forever. The fixture
# feeds a deliberately shuffled response, which is the only way to tell a
# placement by index from a placement by arrival.
run_fixture tests/llm_embed_test.bas 15 "embed"

printf 'TIER usage, cost and count_tokens, worked by hand\n'
run_fixture tests/llm_cost_test.bas 37 "cost"

printf 'TIER the request and the answer apart from the send (llm.request, llm.answer)\n'
run_fixture tests/llm_split_test.bas 24 "split"

printf 'TIER the cost oracle: random usages and prices against Python decimal\n'
if command -v python3 >/dev/null 2>&1; then
    if timeout -k 5 120 ./gbasic tests/llm/cost_cases.bas 2026 3000 >"$work/cases" 2>"$work/cases.err" &&
       [ ! -s "$work/cases.err" ] &&
       python3 tests/llm/cost_oracle.py "$work/cases" 2000 >"$work/oracle" 2>&1; then
        pass "cost oracle: $(tail -1 "$work/oracle") ($(sed -n 's/^census //p' "$work/oracle"))"
    else
        cat "$work/cases.err" 2>/dev/null || true
        cat "$work/oracle" 2>/dev/null || true
        fail "cost oracle"
    fi
else
    pass "SKIP cost oracle (no python3; the cost was NOT held to an outside reckoning)"
fi

printf 'TIER every committed fixture is reachable\n'
# A fixture nobody replays is a fixture that rots. Each recorded file must be
# named by the key its own recorded request hashes to -- checked by the library
# refusing a mismatch, so what is asserted here is only that none is orphaned.
missing=0
for f in tests/llm/replay/*.json tests/llm/retry/*.json; do
    [ -e "$f" ] || continue
    if ! grep -q '"request"' "$f"; then
        printf '    %s has no recorded request; a collision could not be caught\n' "$f"
        missing=1
    fi
done
if [ "$missing" != "0" ]; then
    fail "a fixture carries no canonical request"
else
    pass "$(ls tests/llm/replay/*.json tests/llm/retry/*.json 2>/dev/null | wc -l) fixtures, each carrying the request it was recorded for"
fi

# ---------------------------------------------------------------- tracing
# §2.9's call sites, and the half of privacy a library cannot enforce for
# itself. `trace` bounds a status message to 256 codepoints as a BACKSTOP; the
# bound is not the wall, because nothing can tell a payload from a sentence by
# reading it. llm's own `error.message` embeds `reason`, which
# `_provider_reason` extracts FROM THE REFUSED BODY and which falls back to "the
# start of the body as it came" -- so a provider that quotes the prompt in its
# refusal puts the prompt in the message, and a span built from that message
# would carry it. The call site therefore builds the span's message from the
# status alone.
printf 'TIER tracing at the call sites, and what must not reach a span\n'
run_fixture tests/llm_trace_test.bas 20 "trace"

# THE CONTROL, and it runs the OTHER WAY from trace's own: there is nothing to
# plant in a constructed message, so what is asserted is an ABSENCE -- and the
# perturbation is the "improvement" somebody would make, passing the provider's
# own message through to the span. The fixture must then fail ON THE CHECK THAT
# READS THE SPAN'S MESSAGE, not merely fail.
plant="$work/passthrough"
mkdir -p "$plant"
# `webclient` is a native MODULE, not a library file, so there is nothing to
# copy for it -- and copying a path that does not exist aborts a `set -e` suite
# in silence when its stderr is redirected, which is how this block first
# vanished mid-run.
cp stdlib/llm.bas stdlib/trace.bas "$plant/"
sed -i 's|ended = trace.abandon(s, _span_failure(got.details))|ended = trace.abandon(s, got.message)|' "$plant/llm.bas"
if cmp -s stdlib/llm.bas "$plant/llm.bas"; then
    fail "trace control: the perturbation changed nothing -- the call site it plants into has moved"
else
    # `|| true` because a NON-ZERO EXIT IS THE EXPECTED OUTCOME here: the
    # perturbed fixture must fail. Without it `set -e` ends the suite at this
    # line, silently, after the tier above has already printed ok -- which is
    # exactly how this block vanished mid-run twice.
    GBASIC_PATH="$plant" timeout -k 5 120 ./gbasic tests/llm_trace_test.bas \
        >"$work/passthrough.out" 2>&1 || true
    if grep -qE "^ *FAIL +BUT THE SPAN'S MESSAGE DOES NOT" "$work/passthrough.out"; then
        pass "  and with the provider's message passed through, the span carries the prompt and the check fails"
    else
        grep -E "^ *FAIL|checks:|failed:" "$work/passthrough.out" | sed 's/^/    /' | head -4
        fail "trace control: passing the provider's message through did NOT fail the span-message check, so that check is not reading what it claims"
    fi
fi

printf 'TIER valgrind\n'
if vg_available; then
    if vg_run ./gbasic tests/llm_transcript_test.bas >/dev/null 2>"$work/vg1.err" &&
       vg_run ./gbasic tests/llm_replay_test.bas >/dev/null 2>"$work/vg2.err" &&
       vg_run ./gbasic tests/llm_cost_test.bas >/dev/null 2>"$work/vg3.err"; then
        pass "no definite leak or invalid access"
    else
        cat "$work/vg1.err" "$work/vg2.err" "$work/vg3.err" 2>/dev/null || true
        fail "valgrind"
    fi
else
    pass "SKIP (valgrind unavailable)"
fi

[ "$status" -ne 0 ] && exit 1
printf 'PASS tests/run_llm_transcript.sh\n'
