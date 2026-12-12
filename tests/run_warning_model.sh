#!/usr/bin/env bash
# PLAT-WARN — the warning channel (docs/warning_model_design.md).
#
# The point of this feature is not any single warning: it is that SUPPRESSION
# makes an aggressive warning affordable and ESCALATION makes it enforceable.
# Every warning gBASIC shipped before this had to be near-zero-false-positive,
# because a program had no way to say "I meant that here" -- which is exactly
# why the worst traps (a discarded return, a literal regex pattern, a blind
# shadow) stayed silent.
#
# Two tiers carry the design's load-bearing claims:
#
#   no_rule2      PLAT-ERR's rule 2 (a pending error re-raises at frame exit)
#                 must NOT leak to warnings, or every unchecked warning becomes
#                 an error -- the one thing a warning must never do.
#   soft_name     `warning` is resolved AFTER the environment walk, so a
#                 variable shadows it and `r.warning` still parses. That single
#                 placement is what lets the feature exist with ZERO reserved
#                 words added.
#
# Written from the design before the implementation existed.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null

scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }

positive=(
    modes
    read_claims
    snapshot
    no_rule2
    independent
    escalate
    dynamic_scope
    soft_name
    raise_warning
    unused_result
    builtin_shadow_value
)

for name in "${positive[@]}"; do
    ./gbasic "tests/warning_model/$name.bas" >"$scratch/got" 2>"$scratch/err" \
        || fail "$name (exited nonzero: $(cat "$scratch/err"))"
    diff -u "tests/warning_model/$name.out" "$scratch/got" \
        || fail "$name (stdout diverged)"
    printf 'PASS %s\n' "$name"
done

# --- `print` is the default and actually reaches stderr --------------------
# Asserted separately from stdout because the whole point of the default mode
# is the side channel, and a golden on stdout cannot see it.
./gbasic tests/warning_model/modes.bas >/dev/null 2>"$scratch/err" \
    || fail "modes (stderr tier: exited nonzero)"
grep -q "warning:" "$scratch/err" \
    || fail "modes (the default mode printed nothing to stderr)"
[ "$(grep -c 'warning:' "$scratch/err")" = "1" ] \
    || fail "modes (expected exactly ONE warning on stderr -- ignore and goto-next must not print; got $(grep -c 'warning:' "$scratch/err"))"
printf 'PASS modes_stderr (print reaches stderr; ignore and goto-next do not)\n'

# --- A PRINTED WARNING CARRIES ITS CODE (DOGFOOD 28, second half) ----------
#
# The channel has a numbered table in docs/ai/ERRORS.md and a printed warning
# carried nothing to look up in it: `warning.code` is reachable only from
# inside a handler, which is not where a reader meets one. So the only route
# from a message to the table was its wording.
#
# THE CODE GOES AT THE END, after the location, and that placement is the
# whole reason the change was free: `warning: ` and the message text stay the
# prefix, so the two suites that grep for a warning's text (run_inbox.sh,
# run_http.sh) are untouched. Measured before choosing it -- 0 goldens contain
# a printed warning and exactly 2 shell checks match on one.
./gbasic tests/warning_model/modes.bas >/dev/null 2>"$scratch/err"
grep -qE '^warning: .* at .*:[0-9]+:[0-9]+ \[2[0-9]{3}\]$' "$scratch/err" \
    || fail "code_printed (no code on the printed warning: $(cat "$scratch/err"))"
printf 'PASS code_printed (the code is at the end, where it can be looked up)\n'
# THE CONTROL: the message and its `warning: ` prefix are unchanged, which is
# what the two grepping suites depend on and what makes this cheap.
grep -q '^warning: [a-z]' "$scratch/err" \
    || fail "code_printed (the message no longer follows 'warning: ' directly)"
printf 'PASS code_prefix (the message still follows `warning: ` directly)\n'

# --- the negatives ---------------------------------------------------------
neg() { # file expected-fragment
    if ./gbasic "tests/warning_model/$1" >/dev/null 2>"$scratch/err"; then
        fail "$1 (expected nonzero exit)"
    fi
    grep -qF "$2" "$scratch/err" \
        || fail "$1 (missing: $2; got: $(cat "$scratch/err"))"
    printf 'PASS %s\n' "${1%.bas}"
}

# A warning fires from a statement that SUCCEEDED, so jumping to a label would
# mean leaving successful code on an advisory signal.
neg neg_label.bas "on warning has no goto-label form"
neg neg_typo.bas "wanring"
neg neg_no_message.bas "warning record requires a message field"

# --- collision coverage: the warning must know EVERY reachable builtin -------
#
# The `override` warning is the ONLY thing standing between a library author
# and a silent shadow: an unqualified call to a library function whose name
# matches a builtin reaches the BUILTIN, and the failure that follows carries
# the builtin's own message, naming neither the library nor the collision.
# A real session hit this with `audit.record` and was saved by the warning.
#
# It was consulting the WRONG LIST. builtins.c holds two -- the 166 registered
# names, and `dispatch_only` for the file/directory families (`exists`, `read`,
# `write`, `bytes`, `lines`, `chars`, `lock`, `unlock`, `list`, `files`,
# `folders`) that eval.c dispatches at top level without registering. Those
# eleven are every bit as reachable, and shadowing one warned NOTHING.
#
# So this tier does not check a list; it asks the interpreter which names it
# considers builtins (`has_builtin`) and requires each to be un-shadowable in
# silence. A twelfth entry added to either list is covered the day it lands,
# which is the property the two-list arrangement could not offer.
probe_dir="$scratch/collide"
mkdir -p "$probe_dir"
silent=0
checked=0
for name in $(grep -o '"[a-z_][a-z0-9_]*"' src/builtins.c | tr -d '"' | sort -u); do
    printf 'print(has_builtin("%s"))\n' "$name" > "$probe_dir/probe.bas"
    probe_says="$(./gbasic "$probe_dir/probe.bas" 2>/dev/null)" || true
    [ "$probe_says" = "true" ] || continue
    checked=$((checked + 1))
    printf 'library shadow\n    function %s(a)\n        return 1\n    end function\nend library\n' \
        "$name" > "$probe_dir/shadow.bas"
    printf 'load shadow\nprint "loaded"\n' > "$probe_dir/use.bas"
    # `|| true`: several of these deliberately exit nonzero (a keyword name is
    # a parse error), and under errexit the capture alone would end the suite.
    out="$(./gbasic "$probe_dir/use.bas" 2>&1)" || true
    # Either outcome is safe: a warning, or a parse refusal because the name is
    # a KEYWORD and cannot be a function name at all (`watchers`). What must
    # never happen is a clean load, which means a silent shadow.
    case "$out" in
        *"same name as a built-in"*) ;;
        *"syntax error"*|*"could not parse library file"*) ;;
        *) printf "  SILENT SHADOW: %s\n" "$name"; silent=$((silent + 1)) ;;
    esac
done
if [ "$silent" -ne 0 ]; then
    fail "collision coverage ($silent of $checked builtin names shadow silently)"
fi
printf 'PASS collision_coverage (%d builtin names, none shadows silently)\n' "$checked"

printf 'run_warning_model: %d cases passed\n' "$(( ${#positive[@]} + 5 ))"

# --- local shadows a LIBRARY function (Transward report, item 5) ------------
#
# Two defects in one scenario, and the first is a BEHAVIOUR bug rather than a
# missing warning: importing a library function whose name matched an existing
# local RETURNED WITHOUT REGISTERING IT, so `lib.name(...)` failed with
# "invalid function call". The qualifier is precisely what one reaches for when
# a name collides, and it did not escape the collision -- while the diagnostic
# pointed at the CALL, sending the reader to look inside a library for a
# function that was there all along.
#
# The second is the missing warning: library-versus-builtin has warned for a
# long time; local-versus-library is the same shape one level over.
out="$(GBASIC_PATH=stdlib ./gbasic tests/warning_model/local_shadows_library.bas 2>&1)"

# THE BEHAVIOUR, which matters more than the warning: unqualified reaches the
# LOCAL (unchanged precedence) and qualified reaches the LIBRARY (the fix).
grep -qx 'local:1' <<<"$out" \
    || { printf 'FAIL local_shadows_library (unqualified must reach the local)\n'; exit 1; }
grep -qx 'library:2' <<<"$out" \
    || { printf 'FAIL local_shadows_library (QUALIFIED must reach the library)\n'; exit 1; }
grep -q "shadows 'start_server' from library 'shadowlib'" <<<"$out" \
    || { printf 'FAIL local_shadows_library (no shadow warning)\n'; exit 1; }
# AT THE LOCAL, the one to rename (DOGFOOD 2026-09-22): it pointed into the
# library, at code the reader did not write. The library's place is named.
grep -q "(tests/warning_model/shadowlib.bas:7);.* at tests/warning_model/local_shadows_library.bas:20:1 \[2102\]" <<<"$out" \
    || { printf 'FAIL local_shadows_library (the warning must be at the local, line 20, naming shadowlib.bas:7)\n'; exit 1; }
printf 'PASS local_shadows_library (qualified call escapes the collision, and it warns)\n'

# --- a top-level `load` RUNS, and the warning about it is gone --------------
#
# STRUCK 2026-09-05. This tier used to assert the warning "this `load` is
# outside the program block, so it never runs". It is now a NEGATIVE CONTROL on
# the other side of that change, in the shape run_limitations.sh uses: it goes
# red if the warning comes back or if the import stops working.
#
# Why the warning went rather than being reworded: it was true about the parent
# and blind to the ACTOR CHILD. A spawned actor is fork+exec -- it re-parses the
# source and runs the entry function, never entering the program block -- so the
# top-level position was the only one that worked for it, while the block
# position was the only one that worked for the parent. Following the warning's
# advice broke the child, and the symptom was a hang rather than an error.
# `load` is a declaration now, hoisted by one pass both processes share
# (tests/run_pre_registration.sh pins that they share it).
# `|| true`: the fixture EXITS NONZERO when this regresses (the import is dead,
# so the qualified call raises), and under `set -e` the bare command substitution
# would abort the suite with no message at all -- red, but silent about which
# tier. Measured while red-proofing this change.
out="$(GBASIC_PATH=stdlib ./gbasic tests/warning_model/top_level_load.bas 2>&1 || true)"
if grep -q 'never runs' <<<"$out"; then
    printf 'FAIL top_level_load (the retired warning is back)\n'
    exit 1
fi
grep -qx 'library:7' <<<"$out" \
    || { printf 'FAIL top_level_load (a top-level load did not run)\n'; exit 1; }
printf 'PASS top_level_load (a load outside the program block runs, silently)\n'

# THE CONTROL, unchanged in purpose: a load INSIDE the block still works and is
# still silent. Without it, "no warning and the import works" is also satisfied
# by a build that only ever honours the top-level position.
out="$(GBASIC_PATH=stdlib ./gbasic tests/warning_model/local_shadows_library.bas 2>&1 || true)"
if grep -q 'never runs' <<<"$out"; then
    printf 'FAIL top_level_load control (a load INSIDE the block must not warn)\n'
    exit 1
fi
grep -qx 'library:2' <<<"$out" \
    || { printf 'FAIL top_level_load control (a load inside the block did not run)\n'; exit 1; }
printf 'PASS top_level_load control (a load inside the block runs, silently)\n'

# A LIBRARY MAY NOT SOFTEN THE PROGRAM'S WARNING POLICY (2026-09-30).
#
# The lookup's own comment said "a library's advice is the caller's noise to
# budget" and did the opposite: it stopped at the NEAREST declaration, so a
# library declaring a mode WAS the nearest and the callee got the budget.
# Reported by the gbasic-books session. A program declaring `on warning stop`
# and calling a library that declares `on warning print` got the warning printed
# and exited 0 -- it asked for fatal and got advisory.
#
# That is half this channel's justification: suppression makes an aggressive
# warning affordable and ESCALATION MAKES ONE ENFORCEABLE. A dependency able to
# switch escalation off leaves the second half false.
#
# THE BOUNDARY IS THE LIBRARY, NOT THE FRAME, which is why the intra-program
# case below is a tier and not a footnote: a helper in the author's OWN file
# declaring `ignore` inside a program that declared `stop` must still be
# honoured, so "outermost wins" is the wrong rule and is what this tier rejects.
wm_dir="$(mktemp -d)"
gb="$(pwd)/gbasic"
cp tests/warning_model/dep_noisy.bas tests/warning_model/dep_quiet.bas \
   tests/warning_model/dep_hushed.bas "$wm_dir/"
# NOT called in a command substitution: it sets three variables, and $( ) runs a
# SUBSHELL whose assignments never reach the caller -- which under `set -u` shows
# up as "wm_out: unbound variable" rather than as a wrong answer. Found by
# running it.
wm_rc=""; wm_out=""; wm_stderr=""
wm_run() {
    printf '%s\n' "$1" >"$wm_dir/m.bas"
    wm_rc=0
    ( cd "$wm_dir" && "$gb" m.bas >"$wm_dir/o" 2>"$wm_dir/e" ) || wm_rc=$?
    wm_out="$(head -1 "$wm_dir/o" 2>/dev/null || true)"
    wm_stderr="$(cat "$wm_dir/e" 2>/dev/null || true)"
}

wm_run 'load dep_noisy
program main(args)
  on warning stop
  v = dep_noisy.work()
  print("main continued")
end program'
[ "$wm_rc" = "1" ] || fail "library softened on warning stop (exit $wm_rc, expected 1)"
[ -z "$wm_out" ] || fail "library softened on warning stop (main continued: $wm_out)"
printf 'PASS warn_library_boundary (a library may not soften `on warning stop`)\n'

# CONTROL 1: with the program SILENT, the library's own preference still applies
# -- without this, the fix is indistinguishable from ignoring library modes.
#
# IT USES A LIBRARY DECLARING `ignore`, NOT `print`, AND THAT IS THE WHOLE TIER.
# The first version used `print`, which is ALSO THE DEFAULT, so a build that
# never honoured a library's mode produced identical output and this control
# passed on it -- proven by the perturbation that skips library frames entirely.
# Declaring the one mode the default is not is what makes the check a DIFFERENCE.
wm_run 'load dep_hushed
program main(args)
  v = dep_hushed.work()
  print("main continued")
end program'
[ "$wm_rc" = "0" ] || fail "library mode ignored when the program declared nothing (exit $wm_rc)"
[ -z "$wm_stderr" ] \
    || fail "a library's own `on warning ignore` was not honoured when the program declared nothing: $wm_stderr"
printf 'PASS warn_library_boundary control 1 (a library sets its own budget when the program has not)\n'

# CONTROL 2: a user must still be able to QUIET a noisy dependency. Asserted as
# a DIFFERENCE against control 1 -- the same library, the same call, silent here
# and printing there -- because "exit 0" alone is satisfied by both.
wm_run 'load dep_noisy
program main(args)
  on warning ignore
  v = dep_noisy.work()
  print("main continued")
end program'
[ "$wm_rc" = "0" ] || fail "on warning ignore did not quiet a dependency (exit $wm_rc)"
[ -z "$wm_stderr" ] || fail "on warning ignore did not quiet a dependency: $wm_stderr"
printf 'PASS warn_library_boundary control 2 (a program can still quiet a dependency)\n'

# CONTROL 3: a library with NO declaration was always governed by the program,
# and must still be -- or the tier above could pass on a build that stopped
# honouring library frames entirely.
wm_run 'load dep_quiet
program main(args)
  on warning stop
  v = dep_quiet.work()
  print("main continued")
end program'
[ "$wm_rc" = "1" ] || fail "an undeclaring library stopped honouring the program's stop (exit $wm_rc)"
printf 'PASS warn_library_boundary control 3 (an undeclaring library still escalates)\n'

# CONTROL 4: THE ONE THAT REJECTS "OUTERMOST WINS". Both frames are the author's
# own code in their own file, so nearest-wins must survive inside a program.
wm_run 'program main(args)
  on warning stop
  helper()
  print("main continued")
end program
function helper()
  on warning ignore
  warning("my own code warns here")
end function'
[ "$wm_rc" = "0" ] || fail "an intra-program helper could not soften the program's mode (exit $wm_rc) -- the rule became outermost-wins"
[ -n "$wm_out" ] || fail "an intra-program helper could not soften the program's mode (main did not continue)"
printf 'PASS warn_library_boundary control 4 (intra-program nearest-wins is unchanged)\n'
rm -rf "$wm_dir"

# --- 2125: a field write to a record parameter never handed back ---------
# DOGFOOD 2026-11-06, from Transward: a helper given a record as an argument
# changed a COPY, and its sequence-number updates vanished with no word. The
# warning must fire on that shape and stay silent on the right ones, so it is
# asserted as a DIFFERENCE and the controls outnumber the positive cases.
# Widened 2026-11-29 (DOGFOOD 13, Matthew): it was "nothing reads it
# afterwards", so a field READ BACK in the function kept it silent, which is
# the shape that stalled a generator (state.seed written, then returned as
# state.seed); now it is "never handed back", where only a use of the
# parameter AS A WHOLE (returned, passed on, assigned, a method's receiver)
# counts. Measured before it shipped: a routine gate over the tree found it
# in no library or example, only two test fixtures that write a parameter on
# purpose, which now say so with `on warning ignore`.
w25() {
    printf '%s\n' "$1" > "$scratch/w25.bas"
    ./gbasic "$scratch/w25.bas" 2>&1 >/dev/null </dev/null | grep -c '\[2125\]' || true
}
[ "$(w25 'function bump(r)
    r.n = r.n + 1
end function
x = { n: 1 }
bump(x)
bump(x)')" = 1 ] || fail "2125: a field write to a record parameter nothing reads was not reported once"
[ "$(w25 'function advance(state)
    state.seed = state.seed + 1
    return state.seed
end function
print advance({ seed: 7 })')" = 1 ] || fail "2125: a field written and READ BACK (DOGFOOD 13) was not reported"
[ "$(w25 'function count_up(r)
    while r.n < 3
        r.n = r.n + 1
    end while
    return r.n
end function
print count_up({ n: 1 })')" = 1 ] || fail "2125: writes inside a loop, never handed back, were not reported"
[ "$(w25 'function first(xs)
    xs[0] = 99
    return xs[0]
end function
print first([1, 2])')" = 1 ] || fail "2125: an element written and read back was not reported"
[ "$(w25 'function late(r, out)
    append(out, r)
    r.n = 5
    return len(out)
end function
print late({ n: 1 }, [])')" = 1 ] || fail "2125: a write after the last hand-off was not reported"
[ "$(w25 'function bump(r)
    r.n = r.n + 1
    return r
end function
x = { n: 1 }
x = bump(x)')" = 0 ] || fail "2125 control: a parameter returned after the write was reported"
[ "$(w25 'function keep(r, out)
    r.n = r.n + 1
    append(out, r)
    return len(out)
end function
print keep({ n: 1 }, [])')" = 0 ] || fail "2125 control: a parameter passed on after the write was reported"
[ "$(w25 'function count_up(r)
    while r.n < 3
        r.n = r.n + 1
    end while
    return r
end function
print count_up({ n: 1 }).n')" = 0 ] || fail "2125 control: a parameter returned after a loop of writes was reported"
[ "$(w25 'function rebind(r)
    r = { n: 0 }
    r.n = 5
end function
rebind({ n: 1 })')" = 0 ] || fail "2125 control: a rebound parameter was judged"
[ "$(w25 'function scratch(r)
    w = r
    w.n = 5
    return w.n
end function
print scratch({ n: 1 })')" = 0 ] || fail "2125 control: a local copy of the parameter was judged"
[ "$(w25 'function bump(r)
    r.n = r.n + 1
end function
bump(7)')" = 0 ] || fail "2125 control: a value that is not a record (no copy to lose) was reported"
# a `link` field is one cell shared through the copy, so the write IS seen
# (DOGFOOD finding 40: 2125 said it was lost while the caller printed it)
[ "$(w25 'function touch(x)
    x.shared = "TOUCHED"
end function
p = { shared (link): "orig" }
touch(p)
print p.shared')" = 0 ] || fail "2125 control: a write to a link field, which the caller sees, was reported"
printf 'PASS warn_param_copy (2125 reports a lost write to a record parameter five ways, read back included, and not seven legitimate shapes)\n'
# a HANDLE is not a copy: setting a G-SQL connection's attribute in a function
# changes the caller's connection, so it must stay silent (skipped without G-SQL)
if ./gbasic --modules 2>/dev/null | grep -q '^gsql	built'; then
    [ "$(w25 "load gsql
function tune(db)
    db.max_recursion = 10
end function
shop = gsql.connect(\"$scratch/w25db\", { create: true, linger: 0 })
tune(shop)
print shop.max_recursion")" = 0 ] || fail "2125 control: a handle's attribute set in a function was reported"
    printf 'PASS warn_param_copy handle (a G-SQL connection set in a function is not a lost copy)\n'
fi
