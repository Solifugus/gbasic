#!/usr/bin/env bash
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -uo pipefail

# The `odbc` module: one driver-manager connection string, one set of verbs,
# every backend unixODBC can reach.
#
# WHY THE FIXTURES ARE SELF-CHECKING RATHER THAN GOLDEN. The failure this
# module is built to prevent is not a crash: it is an ordinary-looking number
# that is wrong in the last digits. A DECIMAL(19,4) narrowed to a double, or a
# BIGINT past 2^53, comes back as a value nobody would look at twice -- and a
# golden would record the damaged value AS the expected output and defend it
# from then on. So `odbc_test.bas` states the answer it expects for every
# check and prints `ok` or a MISMATCH naming both sides; this script asserts
# that it ran a floor number of checks and declared zero mismatches, which a
# fixture that dies halfway cannot fake.
#
# The exactness tier is the point of the whole module: it inserts 2^53+1,
# reads it back as a string, and asserts BOTH that the digits survived AND
# that routing the same value through a double would have changed it. The
# second half is what makes the first half more than a tautology.
#
# THE INJECTION TIER EXECUTES ITS CLAIM AND PROVES ITSELF NON-VACUOUS. The
# obvious version -- bind `'); drop table x;--` and check the table survives
# -- passes on a module that pastes every parameter, because the SQLite3 ODBC
# driver refuses multiple statements anyway ("only one SQL statement
# allowed"); that was measured, not assumed. The tier's load-bearing payload
# is therefore a TAUTOLOGY, which subverts a SINGLE statement on any engine,
# and the fixture runs it BOTH ways: pasted it matches every row, bound it
# matches only the row whose value really is that text. The pasted half is
# what keeps the bound half honest.
#
# CONNECTION. The fixtures take their connection string from
# GBASIC_ODBC_CONNECTION, so the SAME fixtures run against a real SQL Server
# or MySQL by setting it -- the hermetic default is the SQLite3 ODBC driver
# over a scratch file, which is a genuine driver-manager round trip (unixODBC
# loads a real .so and speaks the real protocol) rather than a stub. It skips
# cleanly when the build has no ODBC or no driver is installed.
#
# Headless, no network in the default configuration.

cd "$(dirname "$0")/.."
. "$(dirname "$0")/valgrind_tier.sh"
make >/dev/null || exit 1

probe="$(mktemp)"
printf 'load odbc\n' >"$probe"
./gbasic "$probe" >/dev/null 2>"$probe.err"
if command grep -q 'not available in this build' "$probe.err"; then
    rm -f "$probe" "$probe.err"
    printf 'SKIP tests/run_odbc.sh (this build has no ODBC support)\n'
    exit 0
fi
rm -f "$probe" "$probe.err"

driver="${GBASIC_ODBC_DRIVER:-SQLite3}"
if [[ -z "${GBASIC_ODBC_CONNECTION:-}" ]]; then
    if ! command -v odbcinst >/dev/null 2>&1; then
        printf 'SKIP tests/run_odbc.sh (odbcinst not available to find a driver)\n'
        exit 0
    fi
    if ! odbcinst -q -d 2>/dev/null | command grep -qx "\[$driver\]"; then
        printf 'SKIP tests/run_odbc.sh (no %s ODBC driver installed)\n' "$driver"
        exit 0
    fi
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

export GBASIC_ODBC_CONNECTION="${GBASIC_ODBC_CONNECTION:-Driver=$driver;Database=$work/odbc_test.db}"

# TWO COLUMN TYPES HAVE NO PORTABLE SPELLING. `datetime` is what SQL Server,
# MariaDB and SQLite want -- on SQL Server `timestamp` is a ROWVERSION and not
# a time at all, which is why the fixture never used it -- while PostgreSQL has
# no `datetime` and wants `timestamp`. PostgreSQL's `bit` is likewise a BIT
# STRING rather than a boolean. Supplied here rather than guessed in the
# fixture; the defaults leave every existing invocation byte-identical.
case "$driver" in
    PostgreSQL*)
        export GBASIC_ODBC_TS_TYPE=timestamp
        export GBASIC_ODBC_BOOL_TYPE=boolean
        # And configure the driver the way its own warning tells you to -- see
        # the psqlODBC boolean tier below for what happens without it. The
        # suite runs as a correctly configured deployment would; the tier
        # deliberately connects without it.
        case "$GBASIC_ODBC_CONNECTION" in
            *BoolsAsChar*) ;;
            *) export GBASIC_ODBC_CONNECTION="$GBASIC_ODBC_CONNECTION;BoolsAsChar=0" ;;
        esac
        ;;
esac

failures=0
checks=0
pass() { checks=$((checks + 1)); printf '  ok   %s\n' "$1"; }
fail() { checks=$((checks + 1)); failures=$((failures + 1)); printf '  FAIL %s\n' "$1"; }

run_fixture() {
    local fixture="$1" floor="$2" label="$3"
    ./gbasic "$fixture" >"$work/out" 2>"$work/err"
    local status=$?

    if [[ $status -eq 0 ]]; then
        pass "$label exits 0"
    else
        fail "$label exits 0 (exit $status)"
        head -5 "$work/err"
    fi

    if [[ -s "$work/err" ]]; then
        fail "$label writes nothing to stderr"
        head -5 "$work/err"
    else
        pass "$label writes nothing to stderr"
    fi

    if command grep -q MISMATCH "$work/out"; then
        fail "$label reports no mismatch"
        command grep MISMATCH "$work/out" | head -10
    else
        pass "$label reports no mismatch"
    fi

    # The fixture's OWN summary line, not the absence of MISMATCH: a fixture
    # that dies on line 20 also prints no mismatches.
    if command grep -qx 'mismatches: 0' "$work/out"; then
        pass "$label finished and declared zero mismatches"
    else
        fail "$label finished and declared zero mismatches"
        tail -5 "$work/out"
    fi

    local ran
    ran="$(command grep '^checks: ' "$work/out" | sed 's/^checks: //')"
    if [[ -n "$ran" ]] && [[ "$ran" -ge "$floor" ]]; then
        pass "$label ran at least $floor checks (ran $ran)"
    else
        fail "$label ran at least $floor checks (ran '${ran:-none}')"
    fi
}

printf 'TIER semantics\n'
run_fixture tests/odbc_test.bas 57 'odbc_test'

# Named individually so deleting one shrinks the suite loudly rather than
# quietly. These are the claims that make this more than a smoke test.
#
# ONE OF THEM WAS REPLACED RATHER THAN REMOVED, 2026-10-12, and this list is
# what forced the replacement to be deliberate. 'through a double it would not
# have' asserted that `number(a_bigint_string)` LOST the last digit -- the
# control proving the text return was not vacuous. `number("...")` became a
# source of exactness that day, so the claim became false, and deleting it would
# have left the text return asserted by nothing. The pair that replaces it says
# what is now true: the bigint converts exactly, and a FRACTIONAL decimal still
# cannot, which is where the loss that forces text actually lives.
for label in \
    'bigint beyond 2\^53 survives exactly' \
    'and converting it is exact now' \
    'an exact decimal survives to the last digit' \
    'and converting it is exact now too' \
    'a decimal past an int64 of digits still cannot convert' \
    'and is byte-identical, not merely the right length' \
    'money keeps its cents through a bound parameter' \
    'pasted, the payload matches every row' \
    'bound, it matches only the row that holds it' \
    'the payload is genuinely hostile' \
    'a hostile value stores and reads back unchanged' \
    'the table the injection targeted still stands' \
    'SQL NULL becomes nothing' \
    'rollback discards it' \
    'commit keeps it' \
    'a write after commit is durable without an explicit commit'
do
    if command grep -Eq "^ok   $label\$" "$work/out"; then
        pass "asserted: $label"
    else
        fail "asserted: $label"
    fi
done

printf 'TIER insert: many rows through parameter arrays\n'
# odbc.insert (docs/bulk_insert_design.md §4): parameter arrays, all or
# nothing, the refused row named exactly even past a batch of 1000. Its speed
# against a loop of exec is PRINTED, not asserted: it is the driver's to
# give (2x with SQLite3, which is in-process; 8x with psqlODBC on a socket,
# measured 2026-11-18), and the claim the reference makes is only that.
run_fixture tests/odbc_insert_test.bas 36 'odbc_insert_test'
speed="$(sed -n 's/^speed: insert \([0-9.e-]*\) s, exec loop \([0-9.e-]*\) s$/\1 \2/p' "$work/out")"
[ -n "$speed" ] && printf '  (insert against a loop of exec on this driver: %s)\n' \
    "$(printf '%s\n' "$speed" | awk '{ if ($1 > 0) printf "%.1fx", $2 / $1 }')"

printf 'TIER bytes and fractions (book gaps G49, G47)\n'
# A binary column comes back as its BYTES, where the whole query was refused
# (a rowversion made `select *` fail); and a timestamp's fraction, cut to the
# whole second, is warned (2123), where it was cut in silence. The control is a
# timestamp with no fraction, which must say nothing.
cat >"$work/bytes.bas" <<'BYTES'
load odbc
db = odbc.connect(env("GBASIC_ODBC_CONNECTION"))
odbc.exec(db, "create table g49 (b blob, ts timestamp, whole timestamp)")
odbc.exec(db, "insert into g49 values (x'00ff10', '2027-03-15 10:00:00.75', '2027-03-15 10:00:01')")
r = odbc.query(db, "select b, ts from g49")
print string(byte_count(r[0].b)) + " " + string(byte_at(r[0].b, 0)) + " " + string(byte_at(r[0].b, 1)) + " " + string(byte_at(r[0].b, 2))
print r[0].ts
w = odbc.query(db, "select whole from g49")
odbc.exec(db, "drop table g49")
odbc.close(db)
BYTES
if [[ "$GBASIC_ODBC_CONNECTION" == *"Driver=SQLite3"* ]]; then
    ./gbasic "$work/bytes.bas" >"$work/bytes.out" 2>"$work/bytes.err"; rc=$?
    if [ "$rc" = 0 ] && [ "$(sed -n 1p "$work/bytes.out")" = "3 0 255 16" ] &&
       [ "$(sed -n 2p "$work/bytes.out")" = "2027-03-15 10:00:00" ] &&
       [ "$(command grep -c '\[2123\]' "$work/bytes.err")" = 1 ] &&
       command grep -q 'column `ts` has fractional seconds' "$work/bytes.err"; then
        pass "a blob is its bytes (a NUL among them); a cut fraction is warned once, a whole second not at all"
    else
        cat "$work/bytes.out" "$work/bytes.err" | sed 's/^/       /'
        fail "binary bytes and fraction warning (rc $rc)"
    fi
else
    printf 'SKIP bytes and fractions (the fixture is written for the SQLite3 ODBC driver)\n'
fi

printf 'TIER refusals (live connection)\n'
run_fixture tests/odbc_refusal_test.bas 13 'odbc_refusal_test'

printf 'TIER refusals (pinned messages)\n'
# These need no connection, so their exact wording is pinned as a golden.
# They live here rather than in run_negative.sh because `load odbc` itself
# raises in a build without ODBC, which would fail the whole negative suite
# on a machine that simply lacks unixODBC.
negative_cases=(
    negative_odbc_connect_type
    negative_odbc_connect_arity
    negative_odbc_close_type
    negative_odbc_query_arity
    negative_odbc_exec_arity
    negative_odbc_query_connection
    negative_odbc_unknown_verb
)
for name in "${negative_cases[@]}"; do
    ./gbasic "tests/$name.bas" >"$work/out" 2>"$work/err"
    if [[ $? -eq 0 ]]; then
        fail "$name exits nonzero"
        continue
    fi
    if diff -u "tests/$name.err" "$work/err" >/dev/null; then
        pass "$name matches its pinned message"
    else
        fail "$name matches its pinned message"
        diff -u "tests/$name.err" "$work/err" | head -10
    fi
    if [[ -s "$work/out" ]]; then
        fail "$name writes nothing to stdout"
    fi
done

# A driver that is not installed must be named as such. "Can't open lib" is
# the driver manager's answer and it is a DIFFERENT answer from a server
# refusing a login -- a dashboard has to be able to tell its user which.
./gbasic tests/negative_odbc_connect_failure.bas >"$work/out" 2>"$work/err"
if [[ $? -ne 0 ]] &&
   command grep -q 'odbc connection failed:' "$work/err" &&
   command grep -q 'NoSuchDriverHere' "$work/err"; then
    pass 'an absent driver is refused by name'
else
    fail 'an absent driver is refused by name'
    head -3 "$work/err"
fi

printf 'TIER catalog\n'
# odbc.drivers() has to see the driver this suite is running against, or the
# catalog call is answering from somewhere other than the driver manager the
# connections use.
cat >"$work/catalog.bas" <<'EOF'
load odbc
for each d in odbc.drivers()
    print d.name
next
EOF
if ./gbasic "$work/catalog.bas" 2>/dev/null | command grep -qx "$driver"; then
    pass "odbc.drivers lists $driver"
else
    if [[ -n "${GBASIC_ODBC_DRIVER:-}" ]] || [[ "$GBASIC_ODBC_CONNECTION" == Driver=* ]]; then
        fail "odbc.drivers lists $driver"
    else
        pass "odbc.drivers skipped (connection string names no driver)"
    fi
fi

printf 'TIER schema catalog (tables/columns/primary_keys/foreign_keys)\n'
# WHAT THE DATABASE SAYS ABOUT ITSELF, read through the DRIVER MANAGER rather
# than through a dialect matrix of `information_schema` queries -- which is the
# argument this whole module rests on, and it matters more here than anywhere:
# ONE ORGANISATION OFTEN RUNS SEVERAL DATABASES AT ONCE, so a catalog read that
# only works on one of them cannot describe the estate at all.
#
# THE LOAD-BEARING CHECK IS THE FILTER, asserted as a DIFFERENCE: a supplied
# `table` must NARROW the answer. A filter silently ignored returns every
# column in the database, which still looks exactly like a catalog -- so
# "cat_orders' columns are present" passes on the broken build, and only
# "they are the ONLY ones, and a different table gives different ones" does
# not.
#
# NOTE the standing caution this suite already carries: SQLite is dynamically
# typed and cannot reveal a type error, so the hermetic run is WEAK EVIDENCE
# for catalog metadata. GBASIC_ODBC_CONNECTION runs these same fixtures against
# a real server, which is where this tier earns its keep.
run_fixture tests/odbc_catalog_test.bas 23 'odbc_catalog_test'

printf 'TIER the psqlODBC boolean trap (PostgreSQL only)\n'
# MEASURED 2026-09-08 against PostgreSQL 17 / psqlODBC 17.00, and it is the
# same shape as the FreeTDS charset trap below: left to itself the driver
# reports a `boolean` column as SQL_VARCHAR rather than SQL_BIT, so it arrives
# as the STRING "1" or "0".
#
# THAT IS A WRONG ANSWER IN THE PERMISSIVE DIRECTION, not merely a type
# surprise: "0" is a non-empty string and gBASIC makes any non-empty string
# TRUE, so `if row.is_active` is taken for a row the database says is inactive,
# and nothing raises. MariaDB and SQL Server both report `bit` as SQL_BIT and
# are unaffected -- which is exactly why a suite that never met PostgreSQL
# could not see it.
#
# Asserted as a DIFFERENCE with its control, because "it warns" alone passes on
# a build that warns about every connection.
case "$driver" in
    PostgreSQL*)
        bare="${GBASIC_ODBC_CONNECTION//;BoolsAsChar=0/}"
        cat >"$work/pgbool.bas" <<'EOF'
load odbc
c = odbc.connect(env("PGBOOL_CS"))
z = odbc.close(c)
EOF
        if PGBOOL_CS="$bare" ./gbasic "$work/pgbool.bas" 2>&1 | command grep -q "BoolsAsChar=0"; then
            pass "an unconfigured psqlODBC connection warns about booleans"
        else
            fail "psqlODBC was not warned about; a false row would read as true"
        fi
        if [ -z "$(PGBOOL_CS="$bare;BoolsAsChar=0" ./gbasic "$work/pgbool.bas" 2>&1)" ]; then
            pass "CONTROL: with BoolsAsChar=0 it is silent"
        else
            fail "warned even though the connection is configured correctly"
        fi
        ;;
    *)
        # THE OTHER CONTROL, and it is why this is not a blanket warning: the
        # drivers that report SQL_BIT correctly must say nothing.
        cat >"$work/nobool.bas" <<'EOF'
load odbc
c = odbc.connect(env("GBASIC_ODBC_CONNECTION"))
z = odbc.close(c)
EOF
        if ./gbasic "$work/nobool.bas" 2>&1 | command grep -q "BoolsAsChar"; then
            fail "$driver was warned about a psqlODBC-only trap"
        else
            pass "CONTROL: $driver reports SQL_BIT and is not warned"
        fi
        ;;
esac

printf 'TIER binary-safe parameters\n'
# gBASIC strings hold interior NULs. Bound with SQL_NTS -- the obvious
# spelling, and what this module did until it was measured -- the driver gets
# strlen() and SILENTLY SENDS THE PREFIX: "a\0b" arrived as "a", no error, no
# short write, nothing to see. The parameter now carries its real byte length.
#
# THE ASSERTION IS MADE FROM THE DATABASE'S SIDE, not ours: hex() is computed
# by SQLite over the bytes it actually stored, so it cannot be satisfied by a
# reader that guesses. Note the round trip still does NOT recover the value --
# the SQLite3 ODBC driver hands text back strlen-truncated, which the same
# query shows (length() reports 1 over three stored bytes). The write is ours
# to get right and now is; the read is the driver's, and this tier records
# which is which rather than pretending both are solved.
# Gated on the CONNECTION actually in use, not on the default driver name:
# the probe SQL is SQLite's `hex()`, so it must not run against another engine.
if [[ "$GBASIC_ODBC_CONNECTION" == *"Driver=SQLite3"* ]]; then
    cat >"$work/nul.bas" <<'EOF'
load odbc
db = odbc.connect(env("GBASIC_ODBC_CONNECTION"))
odbc.exec(db, "drop table if exists gb_odbc_nul")
odbc.exec(db, "create table gb_odbc_nul (v varchar(40))")
odbc.exec(db, "insert into gb_odbc_nul values (?)", ["a" + from_bytes([0]) + "b"])
for each r in odbc.query(db, "select hex(v) as h from gb_odbc_nul")
    print r.h
next
odbc.exec(db, "drop table gb_odbc_nul")
odbc.close(db)
EOF
    if [[ "$(./gbasic "$work/nul.bas" 2>/dev/null)" == "610062" ]]; then
        pass 'a parameter with an interior NUL is sent whole'
    else
        fail 'a parameter with an interior NUL is sent whole'
        ./gbasic "$work/nul.bas" 2>&1 | head -3
    fi
fi

printf 'TIER the character-set trap (FreeTDS only)\n'
# The worst failure this module has had was SILENT: gBASIC strings are UTF-8,
# and FreeTDS told nothing converts parameters through a single-byte charset.
# Non-ASCII text reached SQL Server as UTF-8 bytes stored one per character --
# `len()` on the server said 13 where the text was 5 -- and it ROUND-TRIPPED
# through gBASIC, because our reader reverses the same mangling. Correct to
# us, mojibake to every other client, and nothing raised.
#
# Nothing raises, so there is no error to hang a hint on; the warning is
# emitted at CONNECT time instead, after asking the driver its own name.
if [[ "$GBASIC_ODBC_CONNECTION" == *"tdsodbc"* ]] ||
   [[ "$GBASIC_ODBC_CONNECTION" == *"FreeTDS"* ]]; then
    bare="${GBASIC_ODBC_CONNECTION//;ClientCharset=UTF-8/}"
    cat >"$work/cs.bas" <<'CSEOF'
load odbc
db = odbc.connect(env("GBASIC_ODBC_CONNECTION"))
odbc.close(db)
CSEOF
    if GBASIC_ODBC_CONNECTION="$bare" ./gbasic "$work/cs.bas" 2>&1 >/dev/null |
            command grep -q "ClientCharset=UTF-8"; then
        pass 'a driver that needs ClientCharset is warned about, by name'
    else
        fail 'a driver that needs ClientCharset is warned about, by name'
    fi
    # The control: the warning must go away when the option IS supplied, or it
    # is noise that authors will learn to ignore.
    if GBASIC_ODBC_CONNECTION="$bare;ClientCharset=UTF-8" ./gbasic "$work/cs.bas" 2>&1 >/dev/null |
            command grep -q "ClientCharset"; then
        fail 'and is silent once the option is supplied'
    else
        pass 'and is silent once the option is supplied'
    fi
fi

printf 'TIER valgrind\n'
if vg_available; then
    for fixture in tests/odbc_test.bas tests/odbc_refusal_test.bas tests/odbc_insert_test.bas; do
        # The driver manager and the driver itself leak by design (dlopen'd
        # libraries, one-time catalogs), so this tier asserts NO INVALID
        # ACCESS rather than no leak: every real defect in this module so far
        # was a use-after-free or a walk over an array that was never
        # allocated, and neither produced a wrong value.
        # tests/odbc.supp carries DRIVER-INTERNAL defects only, each isolated
        # first by reproducing it from plain C with no gBASIC in the stack.
        # The entries are narrow (a named object and entry point) rather than
        # "anything inside a driver", because a blanket rule would also hide
        # uninitialised data WE passed in -- the very thing this tier is for.
        if VG_EXTRA=--suppressions=tests/odbc.supp \
                GB_INSERT_QUICK=1 vg_run_access_only ./gbasic "$fixture" >/dev/null 2>"$work/vg"; then
            pass "valgrind clean: $fixture"
        else
            fail "valgrind clean: $fixture"
            head -20 "$work/vg"
        fi
    done
else
    printf '  SKIP valgrind (not installed)\n'
fi

# THE SUPPRESSIONS THEMSELVES, which nothing checked until 2026-09-09.
#
# A suppression file has two ways to rot and the tier above sees neither. It
# can stop MATCHING -- a driver upgrade moves the frames, and every suite
# sharing the file goes red for a reason that is not a gBASIC defect. And it
# can start matching TOO MUCH -- the entries name a driver object and an entry
# point, so the standing worry, written into odbc.supp's own header, is that
# they would also hide uninitialised data WE passed in.
#
# tests/odbc_driver_probe.c settles both by measurement. It performs the same
# six ODBC calls from plain C with nothing below the driver manager but `main`,
# passing string literals throughout, and `--dirty` hands SQLTables an unwritten
# stack buffer -- a caller's defect, deliberately.
printf '\nTIER the suppression file itself\n'
if ! vg_available; then
    printf '  SKIP (valgrind not installed)\n'
elif ! command -v cc >/dev/null 2>&1; then
    printf '  SKIP (no C compiler)\n'
elif ! cc -O0 -g -o "$work/probe" tests/odbc_driver_probe.c -lodbc 2>"$work/cc.err"; then
    head -5 "$work/cc.err"; fail "the driver probe did not build"
else
    # Through the SHARED POLICY, not hand-typed flags: access-only is exactly
    # the claim here (a driver leaks by design), and the first draft of this
    # tier typed the flags itself -- which is the state run_valgrind_policy.sh
    # exists to prevent, and whose tripwire did not catch it because the call
    # sat inside a shell function. Both were fixed together.
    vgp() { VG_EXTRA=--suppressions=tests/odbc.supp vg_run_access_only "$@"; }
    # DOES THE PROBE ITSELF WORK, asked before anything is concluded from its
    # exit code. Every check below reads a nonzero exit as "valgrind found
    # something", and the first draft had no way to tell that from "the probe
    # could not create its fixture tables" -- so an ordinary SQL problem was
    # reported as "the suppressions no longer match this driver", which is a
    # confident answer to a question nobody asked.
    if ! "$work/probe" "$GBASIC_ODBC_CONNECTION" >/dev/null 2>"$work/pbase"; then
        head -5 "$work/pbase"
        fail "the driver probe could not run against this connection"
        probe_ok=0
    else
        probe_ok=1
    fi

    # WHETHER THIS DRIVER HAS ANYTHING TO SUPPRESS AT ALL, asked first,
    # because on a clean driver the next check passes without asserting
    # anything and a green line that ran no assertion is how a gate shrinks.
    if [ "$probe_ok" -eq 0 ]; then
        dirty_driver=0
    elif vg_run_access_only "$work/probe" "$GBASIC_ODBC_CONNECTION" >/dev/null 2>"$work/p0"; then
        dirty_driver=0
    else
        dirty_driver=1
    fi
    if [ "$probe_ok" -eq 0 ]; then
        : # already reported; the checks below would only repeat it
    elif vgp "$work/probe" "$GBASIC_ODBC_CONNECTION" >/dev/null 2>"$work/p1"; then
        if [ "$dirty_driver" -eq 1 ]; then
            pass "the driver's own defects are matched (plain C, literal arguments)"
        else
            pass "SKIP (this driver reports none, so there is nothing to match)"
        fi
    else
        head -12 "$work/p1"
        fail "the suppressions no longer match this driver -- they were written for another version"
    fi
    # THE LOAD-BEARING HALF. Without it the file is indistinguishable from one
    # that suppresses everything, which is exactly what its header says it must
    # not become.
    if [ "$probe_ok" -eq 0 ]; then
        : # already reported
    elif vgp "$work/probe" "$GBASIC_ODBC_CONNECTION" --dirty >/dev/null 2>"$work/p2"; then
        fail "a CALLER passing uninitialised data was suppressed; the entries are too broad"
    elif grep -q "uninitialised" "$work/p2"; then
        pass "CONTROL: a caller's own uninitialised data is still reported"
    else
        head -12 "$work/p2"
        fail "the dirty probe failed for some reason other than the defect it plants"
    fi
fi

printf 'TIER max_rows (gdash GDASH-16 B2)\n'
# A cap that RAISES past itself, with the details a program decides on, and
# the memory it saves measured by the kernel (process.start's peak_memory):
# a capped million-row query against the same query uncapped. Measured on the
# SQLite3 ODBC driver 111 MB against 582: what is left is the DRIVER, which
# buffers its whole result, and no fetch-side cap reaches below it.
if [[ "$GBASIC_ODBC_CONNECTION" == *"Driver=SQLite3"* ]]; then
    mr="$(timeout 120 ./gbasic tests/max_rows/max_rows_test.bas odbc "$GBASIC_ODBC_CONNECTION" 2>&1)"
    if grep -q '^MISMATCH' <<<"$mr" || [ "$(printf '%s\n' "$mr" | grep -c '^ok ')" -lt 9 ]; then
        printf '%s\n' "$mr" | sed 's/^/       /'
        fail "max_rows semantics"
    else
        pass "max_rows: the cap answered, one past it raised MAX_ROWS, options refused by name"
    fi
    q='with recursive c(x) as (select 1 union all select x + 1 from c where x < 1000000) select x, printf('"'"'%050d'"'"', x) as pad from c'
    printf 'load odbc\ndb = odbc.connect(env("GBASIC_ODBC_CONNECTION"))\nr = try odbc.query(db, "%s", [], { max_rows: 1000 })\nprint error.details.code\n' "$q" > "$work/mrc.bas"
    printf 'load odbc\ndb = odbc.connect(env("GBASIC_ODBC_CONNECTION"))\nr = odbc.query(db, "%s")\nprint len(r)\n' "$q" > "$work/mru.bas"
    printf 'for each f in ["mrc", "mru"]\n    h = process.start({ command: "./gbasic", args: ["%s/" + f + ".bas"], limits: { memory: 8000000000 } })\n    s = process.wait(h)\n    print f + " " + trim(process.read(h).stdout) + " " + string(s.peak_memory)\nend for\n' "$work" > "$work/mrm.bas"
    mm="$(timeout 120 ./gbasic "$work/mrm.bas" 2>&1)"
    capped="$(printf '%s\n' "$mm" | sed -n 's/^mrc MAX_ROWS //p')"
    whole="$(printf '%s\n' "$mm" | sed -n 's/^mru 1000000 //p')"
    if [ -n "$capped" ] && [ -n "$whole" ] && [ $((capped * 2)) -lt "$whole" ]; then
        pass "max_rows: a capped million-row query peaked at $((capped / 1000000)) MB, the whole one at $((whole / 1000000)) MB"
    else
        printf '       %s\n' "$mm"
        fail "max_rows did not keep the rows past the cap out of memory"
    fi
else
    printf '  SKIP max_rows (written for the SQLite3 ODBC driver)\n'
fi

printf '\n%d checks, %d failed\n' "$checks" "$failures"
[[ $failures -eq 0 ]]
