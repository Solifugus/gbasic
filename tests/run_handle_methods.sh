#!/usr/bin/env bash
# METHODS ON HANDLES (docs/handle_methods_design.md, Matthew's ruling): a
# handle's methods are its module's verbs, so `h.verb(args)` is
# `module.verb(h, args)` -- derived from the module, not listed, so a verb a
# module gains is a method at once. Started with G-SQL connections and blocks
# and Qt windows.
#
# Self-checking fixtures, every method asked beside its module form:
#   gsql        a block's exec/query, a connection's begin/rollback/commit/
#               exec/on/close; a receiver in an array, and a CALL receiver
#               evaluated once (passing the receiver's expression on instead
#               of its value would run the call twice); a verb that does not
#               take the handle (`db.connect()`) refused in its own words;
#               a record's own function field and a variable named like the
#               module still winning
#   unused      a block used only as `add.exec()` is a use, so warning 2121
#               stays quiet; and 2121 names the method form when it does fire
#   more        sqlite, an xml reader, a process, an http handle (to a port
#               nothing listens on, so no network) and an xlsx workbook, each
#               method beside its module form
#   nodes       a parsed XML node, a record the xml module MADE, takes its
#               verbs (2026-11-29): each beside its module form, nodes from
#               every builder, every receiver form (a call's index, a chain,
#               a field), a record built by hand with the same fields given
#               none and still `=` to the node, serialize and merge answering
#               plain records, a method on a missed find said
#   conn        an odbc connection over the SQLite3 driver, an ldap one bound
#               to a port nothing listens on (`unreachable`, as a value)
#   qt          a window opened, written, read, set, invoked and closed through
#               methods, offscreen
#   valgrind    the gsql fixture, no invalid access, no definite leak
. "$(dirname "$0")/portable.sh"
. "$(dirname "$0")/valgrind_tier.sh"
set -uo pipefail
cd "$(dirname "$0")/.."

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

if ! make -s gbasic >"$work/make.out" 2>&1; then
    tail -20 "$work/make.out"
    printf 'run_handle_methods: FAILED (./gbasic did not build)\n'
    exit 1
fi
root=$PWD
GSQL_FIX=$root/tests/handle_methods/gsql_methods.bas
QT_FIX=$root/tests/handle_methods/qt_methods.bas
MORE_FIX=$root/tests/handle_methods/more_methods.bas
CONN_FIX=$root/tests/handle_methods/conn_methods.bas

# a fixture's verdict: no MISMATCH, its last line `done`, and a floor
verdict() {
    local name=$1 file=$2 rc=$3 floor=$4
    grep MISMATCH "$file" | head -12
    local n
    n=$(grep -c '^ok ' "$file")
    if [ "$rc" != 0 ]; then
        grep -m3 'runtime error' "$file"
        fail "$name: the fixture exited $rc"
    elif grep -q MISMATCH "$file"; then
        fail "$name: $(grep -c MISMATCH "$file") mismatches"
    elif [ "$n" -lt "$floor" ]; then
        fail "$name: only $n checks ran, under the floor of $floor"
    else
        pass "$name: $n checks"
    fi
}

printf 'load gsql\nprint "loaded"\n' > "$work/probe.bas"
if ! probe=$(./gbasic "$work/probe.bas" 2>&1) || [ "$probe" != loaded ]; then
    printf '  SKIP gsql, unused, valgrind (this build has no G-SQL: %s -- G-SQL methods were NOT measured)\n' "$probe"
else
    printf 'TIER gsql: a connection and a block take gsql verbs as methods\n'
    mkdir -p "$work/g"
    (cd "$work/g" && "$root/gbasic" "$GSQL_FIX") >"$work/g.out" 2>"$work/g.err"
    rc=$?
    cat "$work/g.err" >>"$work/g.out"
    verdict "gsql" "$work/g.out" "$rc" 14
    if [ -s "$work/g.err" ]; then
        head -3 "$work/g.err"
        fail "gsql: the fixture wrote to stderr"
    fi

    printf 'TIER unused: a method on a block is a use\n'
    mkdir -p "$work/u"
    cat >"$work/u/used.bas" <<'GB'
load gsql
database db( file: "u.gsql", create: true, linger: 0 )
sql make on db
    create table t (id integer primary key)
end sql
r = make.exec()
c = db.close()
GB
    cat >"$work/u/unused.bas" <<'GB'
load gsql
database db( file: "v.gsql", create: true, linger: 0 )
sql make on db
    create table t (id integer primary key)
end sql
GB
    err=$(cd "$work/u" && "$root/gbasic" used.bas 2>&1)
    if printf '%s' "$err" | grep -q 2121; then
        fail "unused: make.exec() was not counted as a use: $err"
    else
        pass "unused: make.exec() counts as a use"
    fi
    err=$(cd "$work/u" && "$root/gbasic" unused.bas 2>&1)
    if printf '%s' "$err" | grep -qF "only when make.exec(), make.query() or"; then
        pass "unused: 2121 names the method form"
    else
        fail "unused: $err"
    fi

    printf 'TIER valgrind: the gsql fixture\n'
    if vg_available; then
        mkdir -p "$work/vg"
        (cd "$work/vg" && vg_run "$root/gbasic" "$GSQL_FIX") >"$work/vg.out" 2>"$work/vg.err"
        vgst=$?
        if [ "$vgst" = 0 ] && ! grep -q MISMATCH "$work/vg.out" && tail -1 "$work/vg.out" | grep -q '^done$'; then
            pass "valgrind: clean"
        elif [ "$vgst" = "$VG_EXIT" ]; then
            grep -m8 'Invalid\|definitely lost\|uninitialised' "$work/vg.err"
            fail "valgrind objected"
        else
            tail -3 "$work/vg.out"
            # its own stderr, without valgrind's ==pid== lines: on s390x it
            # exited 1 with nothing on stdout, and so said nothing at all
            grep -v '^==[0-9]*==' "$work/vg.err" | tail -5 | sed 's/^/       stderr: /'
            fail "valgrind: the fixture did not pass under valgrind (exit $vgst)"
        fi
    else
        printf '  SKIP valgrind (unavailable)\n'
    fi
fi

printf 'TIER more: sqlite, an xml reader, a process, an http handle, a workbook\n'
printf 'load sqlite\nload xml\nload http\nprint "loaded"\n' > "$work/mprobe.bas"
if ! mprobe=$(./gbasic "$work/mprobe.bas" 2>&1) || [ "$mprobe" != loaded ]; then
    printf '  SKIP more (this build lacks sqlite, xml or http: %s -- those methods were NOT measured)\n' "$mprobe"
else
    mkdir -p "$work/m"
    # bounded: a reader loop that never ends is a hang, reported as one
    timeout -k 5 60 ./gbasic "$MORE_FIX" "$work/m" >"$work/m.out" 2>&1
    rc=$?
    if [ "$rc" = 124 ] || [ "$rc" = 137 ]; then
        fail "more: did not finish -- a hang, reported as one"
    else
        verdict "more" "$work/m.out" "$rc" 8
    fi
fi

printf 'TIER nodes: a parsed XML node takes the xml verbs\n'
printf 'load xml\nprint "loaded"\n' > "$work/nprobe.bas"
if ! nprobe=$(./gbasic "$work/nprobe.bas" 2>&1) || [ "$nprobe" != loaded ]; then
    printf '  SKIP nodes (this build lacks xml: %s -- node methods were NOT measured)\n' "$nprobe"
else
    mkdir -p "$work/n"
    timeout -k 5 60 ./gbasic tests/handle_methods/node_methods.bas "$work/n" >"$work/n.out" 2>&1
    verdict "nodes" "$work/n.out" "$?" 37
fi

printf 'TIER conn: an odbc and an ldap connection\n'
printf 'load odbc\nload ldap\nprint "loaded"\n' > "$work/cprobe.bas"
if ! cprobe=$(./gbasic "$work/cprobe.bas" 2>&1) || [ "$cprobe" != loaded ]; then
    printf '  SKIP conn (this build lacks odbc or ldap: %s -- those methods were NOT measured)\n' "$cprobe"
elif ! command -v odbcinst >/dev/null 2>&1 || ! odbcinst -q -d 2>/dev/null | grep -qx '\[SQLite3\]'; then
    printf '  SKIP conn (no SQLite3 ODBC driver installed -- odbc and ldap methods were NOT measured)\n'
else
    timeout -k 5 60 ./gbasic "$CONN_FIX" "Driver=SQLite3;Database=$work/o.db" >"$work/c.out" 2>&1
    rc=$?
    if [ "$rc" = 124 ] || [ "$rc" = 137 ]; then
        fail "conn: did not finish -- a hang, reported as one"
    else
        verdict "conn" "$work/c.out" "$rc" 4
    fi
fi

printf 'TIER qt: a window takes qt verbs as methods\n'
printf 'print ui.can_display()\n' > "$work/qtprobe.bas"
probe=$(QT_QPA_PLATFORM=offscreen ./gbasic "$work/qtprobe.bas" 2>/dev/null)
if [ "$probe" != true ]; then
    printf '  SKIP qt (no Qt in this build, or no display: Qt methods were NOT measured)\n'
else
    QT_QPA_PLATFORM=offscreen ./gbasic "$QT_FIX" >"$work/q.out" 2>"$work/q.err"
    verdict "qt" "$work/q.out" "$?" 6
fi

if [ "$status" = 0 ]; then
    printf 'run_handle_methods: PASS\n'
else
    printf 'run_handle_methods: FAILED\n'
fi
exit $status
