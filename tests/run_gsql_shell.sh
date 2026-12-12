#!/bin/bash
# GATE-LANE: serial -- drives a real pty, whose prompts are waited for by a driver with quiet windows
# `gbasic --gsql DATABASE [--create]` (stdlib/gsql_shell.bas, src/modules/cli_native.c):
# a SQL prompt on a G-SQL database. Who may use it is the operating system's
# (the database directory is 0700, run_gsql_owner holds that); what is held
# here is what the prompt does.
#
# TIERS:
#   script    a script through a pipe against tests/gsql_shell/script.out,
#             every answer read by hand: tables, absences as NULL, money and
#             dates aligned, a ; inside quotes and comments, .tables, .schema,
#             BEGIN [READ] / COMMIT / ROLLBACK (the protocol's, since G-SQL
#             refuses them as text); no stderr, exit 0
#   split     the statement splitter by hand (tests/gsql_shell/split_hand.bas)
#   oracle    3000 random texts of quotes, comments and ;, each ended or not
#             as SQLite's own sqlite3_complete says (Python's sqlite3), with a
#             control ignoring comments that must disagree; skips without
#             python3
#   errors    a database not there (and not made), an unknown option, no
#             database named, the first error ending a pipe with exit 1 and
#             the statements before it kept, input ending inside a statement,
#             a transaction open at the end rolled back, an unknown command
#   impostor  a gsql_shell.bas in the working directory is not run in place
#             of the stdlib's, beside the control that a program there would
#             load it
#   pty       through a real terminal (tests/repl_pty.py): the prompt, the
#             continuation prompt, gsql*> in a transaction, Ctrl-D, and the
#             history kept between sessions (Up recalls yesterday's line);
#             skips where python3 has no pty (Windows)
#   valgrind  the script, no invalid access, no definite leak
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/premise.sh"    # can python3 here open a pty at all?
. "$(dirname "$0")/valgrind_tier.sh"
cd "$(dirname "$0")/.."
root=$(pwd)

status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

if ! make -s gbasic >/dev/null 2>&1; then
    printf 'run_gsql_shell: FAILED (./gbasic did not build)\n'
    exit 1
fi
# the probe in an empty directory of its own: in /tmp itself it saw any
# suite's stdlib copy below it (run_rules lifts one) and skipped on 2103
probe_dir="$(mktemp -d)"
printf 'load gsql\nprint "loaded"\n' > "$probe_dir/probe.bas"
probe=$(./gbasic "$probe_dir/probe.bas" 2>&1)
rm -f "$probe_dir/probe.bas"; rmdir "$probe_dir"
if [ "$probe" != loaded ]; then
    printf 'SKIP run_gsql_shell (this build has no G-SQL: %s -- the shell was NOT measured)\n' "$probe"
    exit 0
fi
export GBASIC_PATH=stdlib
export GBASIC_GSQL_HISTORY=""
work=$(mktemp -d /tmp/gsql_shell.XXXXXX)
trap 'rm -rf "$work"' EXIT
GB="$root/gbasic"
mkdir -p "$work/s" "$work/e" "$work/p" "$work/vg"

printf 'TIER script: a script through a pipe, every answer read by hand\n'
"$GB" --gsql "$work/s/db" --create < tests/gsql_shell/script.sql >"$work/script.out" 2>"$work/script.err"
rc=$?
if [ "$rc" = 0 ] && [ ! -s "$work/script.err" ] && diff -u tests/gsql_shell/script.out "$work/script.out" >"$work/script.diff"; then
    pass "script: $(wc -l < tests/gsql_shell/script.out) lines as the golden, nothing on stderr"
else
    head -20 "$work/script.diff"; head -5 "$work/script.err"
    fail "script: exit $rc, or its output is not the golden"
fi

printf 'TIER split: the splitter by hand\n'
out=$(./gbasic tests/gsql_shell/split_hand.bas 2>&1)
if grep -qx 'mismatches: 0' <<<"$out" && [ "$(printf '%s\n' "$out" | sed -n 's/^checks: //p')" -ge 16 ]; then
    pass "split: $(printf '%s\n' "$out" | sed -n 's/^checks: //p') checks"
else
    printf '%s\n' "$out" | grep -v '^ok ' | head -10
    fail "split"
fi

printf 'TIER oracle: ended or not, as SQLite decides it\n'
if command -v python3 >/dev/null 2>&1 && python3 -c 'import sqlite3' 2>/dev/null; then
    if python3 tests/gsql_shell/split_oracle.py "$GB" tests/gsql_shell/split_cases.bas 2026 3000 "$work" >"$work/oracle.out" 2>&1; then
        pass "oracle: $(tail -1 "$work/oracle.out") ($(sed -n 's/^census //p' "$work/oracle.out"))"
    else
        head -12 "$work/oracle.out"
        fail "oracle"
    fi
else
    pass "SKIP oracle (no python3 sqlite3; the splitter was NOT held to SQLite)"
fi

printf 'TIER errors: refusals, and a pipe ending at its first error\n'
err=$("$GB" --gsql "$work/nothere" </dev/null 2>&1 >/dev/null); rc=$?
if [ "$rc" = 1 ] && grep -q '^gbasic --gsql: ' <<<"$err" && grep -q -- '--create makes a new database there' <<<"$err" && [ ! -e "$work/nothere" ]; then
    pass "a database not there: exit 1, the hint, and nothing made"
else
    fail "a database not there: exit $rc, $err"
fi
err=$("$GB" --gsql "$work/s/db" --frobnicate </dev/null 2>&1); rc=$?
if [ "$rc" = 2 ] && [ "$err" = "gbasic --gsql: unknown option '--frobnicate' (the option is: --create)" ]; then
    pass "an unknown option: exit 2, named"
else
    fail "an unknown option: exit $rc, $err"
fi
"$GB" --gsql </dev/null >/dev/null 2>&1; rc=$?
if [ "$rc" = 2 ]; then pass "no database named: exit 2 (usage)"; else fail "no database named: exit $rc"; fi
printf 'create table t (a integer primary key);\ninsert into t values (1);\nselect nope from t;\ninsert into t values (2);\n' |
    "$GB" --gsql "$work/e/db" --create >"$work/e1.out" 2>"$work/e1.err"; rc=$?
n=$(printf 'select count(*) as n from t;\n' | "$GB" --gsql "$work/e/db" 2>&1 | sed -n 3p | tr -d ' ')
if [ "$rc" = 1 ] && grep -q '^error: gsql.exec: table t has no column `nope`' "$work/e1.err" && [ "$n" = 1 ]; then
    pass "the first error ends a pipe: exit 1, the statement before it kept, the one after not run"
else
    cat "$work/e1.err"
    fail "first error: exit $rc, rows after $n (want 1)"
fi
err=$(printf 'select 1\n' | "$GB" --gsql "$work/e/db" 2>&1 >/dev/null); rc=$?
if [ "$rc" = 1 ] && [ "$err" = "error: the input ended inside a statement with no ';': select 1" ]; then
    pass "input ending inside a statement: exit 1, said"
else
    fail "input ending inside a statement: exit $rc, $err"
fi
err=$(printf 'begin;\ninsert into t values (5);\n' | "$GB" --gsql "$work/e/db" 2>&1 >/dev/null); rc=$?
n=$(printf 'select count(*) as n from t where a = 5;\n' | "$GB" --gsql "$work/e/db" 2>&1 | sed -n 3p | tr -d ' ')
if [ "$rc" = 0 ] && [ "$err" = "the open transaction was rolled back" ] && [ "$n" = 0 ]; then
    pass "a transaction open at the end is rolled back, and says so"
else
    fail "open transaction at the end: exit $rc, '$err', rows $n (want 0)"
fi
err=$(printf '.frob\n' | "$GB" --gsql "$work/e/db" 2>&1 >/dev/null); rc=$?
if [ "$rc" = 1 ] && [ "$err" = "error: unknown command .frob (.help lists them)" ]; then
    pass "an unknown command: exit 1, named"
else
    fail "an unknown command: exit $rc, $err"
fi

printf 'TIER impostor: the stdlib shell, not one in the working directory\n'
mkdir -p "$work/imp"
cat > "$work/imp/gsql_shell.bas" <<'EOF'
library gsql_shell
    function run(args)
        print "IMPOSTOR"
        return 0
    end function
end library
EOF
printf 'load gsql_shell\nprint gsql_shell.run([])\n' > "$work/imp/control.bas"
shell_out=$(cd "$work/imp" && printf 'select 1 as one;\n' | "$GB" --gsql "$work/imp/db" --create 2>&1)
control=$(cd "$work/imp" && "$GB" control.bas 2>&1)
if grep -q IMPOSTOR <<<"$control" && ! grep -q IMPOSTOR <<<"$shell_out" && grep -q '(1 row)' <<<"$shell_out"; then
    pass "a gsql_shell.bas beside the user is not run (the control program there loads it)"
else
    fail "impostor: shell said '$shell_out', control said '$control'"
fi

printf 'TIER pty: through a real terminal\n'
# A PTY, not just python3: `import pty` is POSIX-only and absent on Windows,
# where this tier cannot be built at all (premise.sh).
if premise_pty; then
    pty() { printf '%s' "$1" | GBASIC_GSQL_HISTORY="$2" python3 "$root/tests/repl_pty.py" "$GB" --gsql "$work/p/db" --create 2>/dev/null |
            tr -d '\r' | sed $'s/\033\\[[0-9]*[A-Za-z]//g'; }
    one=$(pty $'select 41 + 1 as v;\nselect\n 2 as w;\nbegin;\nselect 3 as x;\ncommit;\n.quit\n' "$work/hist")
    if grep -q 'gsql> ' <<<"$one" && grep -q '  \.\.\.> ' <<<"$one" &&
       grep -q 'gsql\*> ' <<<"$one" && grep -q '^ *42$' <<<"$one" &&
       grep -q "A statement ends with ';'" <<<"$one"; then
        pass "the prompt, the continuation prompt, gsql*> in a transaction, and the banner"
    else
        printf '%s\n' "$one" | head -30
        fail "pty: prompts"
    fi
    # the second session's first key is Up: the last line kept, from the file
    two=$(pty $'\033[A\033[A\033[A\033[A\033[A\033[A\n.quit\n' "$work/hist")
    if [ -s "$work/hist" ] && grep -q 'select 41 + 1 as v;' "$work/hist" && grep -q '^ *42$' <<<"$two"; then
        pass "history between sessions: Up six times reaches the first session's first line, and it runs"
    else
        printf '%s\n' "$two" | head -20
        fail "pty: history (file: $(cat "$work/hist" 2>/dev/null | head -3))"
    fi
    three=$(pty $'\004' "")
    if grep -q 'gsql> ' <<<"$three"; then
        pass "Ctrl-D at the prompt leaves"
    else
        fail "pty: Ctrl-D ($three)"
    fi
else
    pass "SKIP pty (no python3; the terminal was NOT driven)"
fi

printf 'TIER valgrind: the script\n'
if vg_available; then
    vg_run "$GB" --gsql "$work/vg/db" --create < tests/gsql_shell/script.sql >"$work/vg.out" 2>"$work/vg.err"
    vgst=$?
    if [ "$vgst" = 0 ] && diff -q tests/gsql_shell/script.out "$work/vg.out" >/dev/null; then
        pass "valgrind: clean, and the same output"
    elif [ "$vgst" = "$VG_EXIT" ]; then
        grep -m8 'Invalid\|definitely lost\|uninitialised' "$work/vg.err"
        fail "valgrind objected"
    else
        fail "valgrind: exit $vgst"
    fi
else
    pass "SKIP valgrind (unavailable)"
fi

[ "$status" -ne 0 ] && { printf 'run_gsql_shell: FAILED\n'; exit 1; }
printf 'PASS tests/run_gsql_shell.sh\n'
