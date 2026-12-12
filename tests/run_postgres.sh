#!/usr/bin/env bash
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -euo pipefail

cd "$(dirname "$0")/.."

if [[ "${GBASIC_POSTGRES_TEST:-0}" != "1" ]]; then
    printf 'SKIP tests/postgres_integration.bas (set GBASIC_POSTGRES_TEST=1 and standard PG* connection variables)\n'
    exit 0
fi

make

stdout_file="$(mktemp)"
stderr_file="$(mktemp)"
trap 'rm -f "$stdout_file" "$stderr_file"' EXIT

if ./gbasic tests/postgres_integration.bas >"$stdout_file" 2>"$stderr_file"; then
    if diff -u tests/postgres_integration.out "$stdout_file"; then
        printf 'PASS tests/postgres_integration.bas\n'
    else
        exit 1
    fi
else
    status=$?
    cat "$stderr_file"
    exit "$status"
fi

# INSTANTS AND INTERVALS (docs/compatibility_1_0.md §5.2 question 1, ruled
# 2026-12-02): a timestamptz is the UTC moment whatever zone the session
# writes it in (six zones, a pre-1883 offset with seconds, a round trip, an
# array, a fraction cut with 2123, infinity refused), an interval a duration
# in both IntervalStyles the server reads back (each part's own sign). They
# were text until then. Self-checking: every line must say ok.
# A raise ends the run part way with every printed line ok, so the last line
# must be `done` and the exit 0 (a fixture without them passed a broken ISO
# reader).
inst_rc=0
out="$(GBASIC_PATH=stdlib ./gbasic tests/postgres_instants.bas 2>"$stderr_file")" || inst_rc=$?
if [ "$inst_rc" = 0 ] && [ "$(tail -1 <<<"$out")" = done ] &&
   ! grep -v '^done$' <<<"$out" | grep -qv '^ok' && grep -q '\[2123\]' "$stderr_file"; then
    printf 'PASS tests/postgres_instants.bas (%s checks)\n' "$(grep -c '^ok' <<<"$out")"
else
    printf 'FAIL tests/postgres_instants.bas\n%s\n' "$(grep -v '^ok' <<<"$out")"
    cat "$stderr_file"
    exit 1
fi

# TRANSACTIONS (docs/compatibility_1_0.md §5.2 question 29, ruled 2026-12-05):
# a commit Postgres turned into a rollback (an earlier statement failed and was
# absorbed) raises rather than "succeeding" with nothing saved; a statement
# refused with 25P02 says to roll back; a close, or the program's end, with a
# transaction open rolls it back and says so, 2134, once. The rollback and
# commit closes in the fixture are the control: silent.
tx_rc=0
out="$(GBASIC_PATH=stdlib ./gbasic tests/postgres_transaction/failed.bas 2>"$stderr_file")" || tx_rc=$?
if [ "$tx_rc" = 0 ] && [ "$(tail -1 <<<"$out")" = done ] && [ "$(grep -c '^ok' <<<"$out")" = 6 ] &&
   ! grep -v '^done$' <<<"$out" | grep -qv '^ok' &&
   [ "$(grep -c '\[2134\]' "$stderr_file")" = 1 ] &&
   grep -q 'failed.bas:61:1 \[2134\]' "$stderr_file"; then
    printf 'PASS tests/postgres_transaction/failed.bas (%s checks; 2134 once, at the close)\n' "$(grep -c '^ok' <<<"$out")"
else
    printf 'FAIL tests/postgres_transaction/failed.bas\n%s\n' "$(grep -v '^ok' <<<"$out")"
    cat "$stderr_file"
    exit 1
fi
lg="$(GBASIC_PATH=stdlib ./gbasic tests/postgres_transaction/let_go.bas 2>&1)" || true
if grep -q 'let go without pg.close.*rolled back.* \[2134\]$' <<<"$lg" && ! grep -q '?:0:0' <<<"$lg"; then
    printf 'PASS 2134 at the program'"'"'s end, naming no place\n'
else
    printf 'FAIL 2134 at the program'"'"'s end\n%s\n' "$lg"
    exit 1
fi

# CONNECTING (docs/compatibility_1_0.md §5.2 question 2, ruled 2026-12-02).
# Warning 2131: a connection to another machine with no sslmode chosen says it
# went unverified, once a site; a chosen sslmode, PGSSLMODE, or a local server
# is silent. GBASIC_TEST_PG_REMOTE counts this server as remote (there is no
# second server, and TCP here wants a password, so the socket stands in).
w="$(GBASIC_TEST_PG_REMOTE=1 GBASIC_PATH=stdlib ./gbasic tests/postgres_connect/unverified.bas 2>&1)" || true
n=$(grep -c '\[2131\]' <<<"$w")
q1="$(GBASIC_PATH=stdlib ./gbasic tests/postgres_connect/unverified.bas 2>&1)"
q2="$(PGSSLMODE=disable GBASIC_TEST_PG_REMOTE=1 GBASIC_PATH=stdlib ./gbasic tests/postgres_connect/unverified.bas 2>&1)"
if [ "$n" = 1 ] && grep -q 'unverified.bas:8:9.*\[2131\]' <<<"$w" && grep -q 'IN CLEAR TEXT' <<<"$w" &&
   [ "$q1" = done ] && [ "$q2" = done ]; then
    printf 'PASS 2131: once at the unchosen connect, silent when chosen, local, or PGSSLMODE\n'
else
    printf 'FAIL 2131: %s warnings\n%s\n--- local:\n%s\n--- PGSSLMODE:\n%s\n' "$n" "$w" "$q1" "$q2"
    exit 1
fi
# The default connect timeout, measured: an address that drops packets gives
# up at 30 s (it took ~130 s before); a program's own connect_timeout still
# wins. Skipped where the network refuses at once rather than dropping.
t0=$(date +%s)
own="$(GBASIC_PATH=stdlib timeout 60 ./gbasic tests/postgres_connect/blackhole.bas 2 2>&1)" || true
t1=$(date +%s)
if [ $((t1 - t0)) -lt 2 ]; then
    printf 'SKIP connect timeout (10.255.255.1 refused at once: %s)\n' "$own"
else
    # `|| true`: under set -e a connect killed by timeout ended the suite
    # with no word (found by removing the default)
    def="$(GBASIC_PATH=stdlib timeout 120 ./gbasic tests/postgres_connect/blackhole.bas 2>&1)" || true
    t2=$(date +%s)
    if [ $((t1 - t0)) -le 6 ] && [ $((t2 - t1)) -ge 28 ] && [ $((t2 - t1)) -le 40 ] && grep -q 'timeout expired' <<<"$def"; then
        printf 'PASS connect timeout (own 2 s: %s s; default: %s s)\n' $((t1 - t0)) $((t2 - t1))
    else
        printf 'FAIL connect timeout (own: %s s, default: %s s): %s\n' $((t1 - t0)) $((t2 - t1)) "$def"
        exit 1
    fi
fi

# NATIVE POSTGRES ARRAYS, both directions, with POSTGRES AS THE ORACLE: an
# array parameter is read back through array_length/unnest/array_dims, so
# what is asserted is what the SERVER parsed rather than what our reader
# makes of our writer -- a round trip alone passes on a matched pair of bugs.
# Proven red on the pair that matters: with the backslash unescaped,
# `back\slash` arrives as `backslash`, a plausible string only the oracle
# and the round trip can see. Self-checking rather than golden for the same
# reason. The pgvector tier skips itself when the extension is absent from
# $PGDATABASE; the cost tier gates the prepare+describe round trip at 5x a
# bare query (measured 1.3x).
#
# This file was the NEGATIVE CONTROL for the limitation it now tests the
# removal of: until 2026-09-05 an array result raised and an array parameter
# went out as JSON, both undocumented, found checking the AI reference
# proposal against the tree. The control went red the day arrays landed,
# which is how the reference paragraph got rewritten instead of rotting.
if ./gbasic tests/postgres_arrays.bas >"$stdout_file" 2>"$stderr_file"; then
    if grep -q '^mismatches: 0$' "$stdout_file" \
       && [ "$(sed -n 's/^checks: //p' "$stdout_file")" -ge 45 ]; then
        printf 'PASS tests/postgres_arrays.bas (%s checks%s)\n' \
            "$(sed -n 's/^checks: //p' "$stdout_file")" \
            "$(grep -q '^SKIP pgvector' "$stdout_file" && printf ', pgvector tiers skipped')"
    else
        printf 'FAIL tests/postgres_arrays.bas\n'
        grep -E '^MISMATCH|^checks|^mismatches' "$stdout_file"
        exit 1
    fi
else
    status=$?
    printf 'FAIL tests/postgres_arrays.bas (exit %s)\n' "$status"
    cat "$stderr_file"
    exit "$status"
fi

# --- AN INTERIOR NUL IS REFUSED, NOT TRUNCATED ------------------------------
#
# PLAT-NUL's standing lesson reached the database parameter last: binding
# `"a" + chr(0) + "b"` used to store ONE byte, measured by asking the server
# rather than our own reader. `sqlite` was repaired -- it stores the bytes
# happily -- and `pg` cannot be, because PostgreSQL's `text` cannot hold the
# byte at all: `select octet_length(E'a\000b'::text)` answers
# `invalid byte sequence for encoding "UTF8": 0x00`.
#
# libpq's own `paramLengths` is documented as IGNORED for text-format
# parameters, so there is no wire fix either. When a value cannot arrive
# whole by any route, saying so is the only honest answer -- and it is the
# difference between a caller who knows and a row that is quietly wrong.
cat > "$stdout_file.nul.bas" <<'BAS'
load pg
program main()
    on error goto next
    c = pg.connect({ database: "" })
    pg.exec(c, "select $1::text", ["a" + chr(0) + "b"])
    if error then
        print "refused: " + error.message
    else
        print "ACCEPTED -- the NUL was silently lost"
    end if
end program
BAS
out="$(GBASIC_PATH=stdlib ./gbasic "$stdout_file.nul.bas" 2>&1)"
case "$out" in
    *"cannot hold an interior NUL"*)
        printf 'PASS an interior NUL is refused rather than truncated\n' ;;
    *)
        printf 'FAIL an interior NUL is not refused: %s\n' "$out"; exit 1 ;;
esac
# THE CONTROL: an ordinary string still binds. Without it, "refuses a NUL" is
# satisfied by a build that refuses every text parameter there is.
cat > "$stdout_file.ok.bas" <<'BAS'
load pg
program main()
    c = pg.connect({ database: "" })
    r = pg.query(c, "select $1::text as v", ["plain"])
    print "bound: " + r[0].v
end program
BAS
out="$(GBASIC_PATH=stdlib ./gbasic "$stdout_file.ok.bas" 2>&1)"
case "$out" in
    *"bound: plain"*) printf 'PASS and an ordinary text parameter still binds\n' ;;
    *) printf 'FAIL an ordinary text parameter broke: %s\n' "$out"; exit 1 ;;
esac
rm -f "$stdout_file.nul.bas" "$stdout_file.ok.bas"

# max_rows (gdash's GDASH-16 B2): read in libpq's single-row mode, so past
# the cap the query is cancelled and nothing more is held. The semantics, and
# the memory, a million rows capped against the same uncapped, by the
# kernel's peak (process.start's peak_memory): measured 33.5 MB against 655.
mr="$(timeout 120 ./gbasic tests/max_rows/max_rows_test.bas pg 2>&1 || true)"
if grep -q '^MISMATCH' <<<"$mr" || [ "$(printf '%s\n' "$mr" | grep -c '^ok ')" -lt 9 ]; then
    printf '%s\n' "$mr"; printf 'FAIL max_rows semantics\n'; exit 1
fi
printf 'PASS max_rows (the cap answered, one past it raised MAX_ROWS, a 5,000,000-row query cancelled)\n'
mrd="$(mktemp -d)"
q="select g, repeat('x', 50) as pad from generate_series(1, 1000000) g"
printf 'load pg\ndb = pg.connect({})\nr = try pg.query(db, "%s", [], { max_rows: 1000 })\nprint error.details.code\n' "$q" > "$mrd/mrc.bas"
printf 'load pg\ndb = pg.connect({})\nr = pg.query(db, "%s")\nprint len(r)\n' "$q" > "$mrd/mru.bas"
printf 'for each f in ["mrc", "mru"]\n    h = process.start({ command: "./gbasic", args: ["%s/" + f + ".bas"], limits: { memory: 8000000000 } })\n    s = process.wait(h)\n    print f + " " + trim(process.read(h).stdout) + " " + string(s.peak_memory)\nend for\n' "$mrd" > "$mrd/mrm.bas"
mm="$(timeout 120 ./gbasic "$mrd/mrm.bas" 2>&1 || true)"
rm -rf "$mrd"
capped="$(printf '%s\n' "$mm" | sed -n 's/^mrc MAX_ROWS //p')"
whole="$(printf '%s\n' "$mm" | sed -n 's/^mru 1000000 //p')"
if [ -n "$capped" ] && [ -n "$whole" ] && [ $((capped * 5)) -lt "$whole" ]; then
    printf 'PASS max_rows memory (capped %s MB, uncapped %s MB)\n' "$((capped / 1000000))" "$((whole / 1000000))"
else
    printf '%s\n' "$mm"; printf 'FAIL max_rows memory (the rows past the cap were held)\n'; exit 1
fi

# pg.insert (docs/bulk_insert_design.md): COPY, all or nothing, the refused
# row named; read back by Postgres. THE SPEED IS A RATIO, the same 20,000
# rows through insert and through a loop of exec in one transaction (the
# loop's best case), so a slow machine scales both sides. Measured 14-20x
# here on a local socket (2026-11-18); a network widens it.
if ./gbasic tests/postgres_insert.bas >"$stdout_file" 2>"$stderr_file"; then
    speed="$(sed -n 's/^speed: insert \([0-9.e-]*\) s, exec loop \([0-9.e-]*\) s$/\1 \2/p' "$stdout_file")"
    ratio="$(printf '%s\n' "$speed" | awk '{ if ($1 > 0) printf "%.1f", $2 / $1 }')"
    if grep -q '^mismatches: 0$' "$stdout_file" \
       && [ "$(sed -n 's/^checks: //p' "$stdout_file")" -ge 35 ] \
       && awk -v r="${ratio:-0}" 'BEGIN { exit !(r >= 3) }'; then
        printf 'PASS tests/postgres_insert.bas (%s checks; COPY %sx a loop of exec)\n' \
            "$(sed -n 's/^checks: //p' "$stdout_file")" "$ratio"
    else
        printf 'FAIL tests/postgres_insert.bas (ratio %s, wanted at least 3)\n' "${ratio:-none}"
        grep -E '^MISMATCH|^checks|^mismatches|^speed' "$stdout_file"
        exit 1
    fi
else
    status=$?
    cat "$stderr_file"
    exit "$status"
fi
