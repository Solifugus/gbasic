#!/usr/bin/env bash
# GATE-LANE: serial -- its journal-versus-rewrite cost ratio (5x required, 8.5-9x alone) fell to 3.8x and 4.3x in two parallel gates on 2026-11-07/08: under load it measured the machine, not the journal
# `intake` increment 1 -- what arrived, what was taken (docs/intake_design.md).
#
# The half of the ETL cycle that needs STATE. Everything else that brief asked
# for became a primitive, because it was a thing the language could not do;
# "have I already imported this?" is different in kind -- a program could always
# answer it, and had to write the answer itself, every time, differently.
#
# SELF-CHECKING NOT GOLDEN, AND FORCED: every defect this library can have
# produces AN ORDINARY-LOOKING SUCCESSFUL RUN. A ledger that records nothing, an
# identity that always matches, a readiness rule that always says yes -- each
# prints the transcript of a working import. A golden would record one as
# expected and defend it, and the thing being got wrong is precisely the thing
# nobody can see: whether a file was imported twice or not at all.
#
# Tiers, and which of them the fixture CANNOT hold:
#   SEMANTICS    tests/intake_test.bas -- 44 checks: the round trip, per-file
#                durability, the dotted ledger inside the directory it scans,
#                sentinel readiness, and 12 refusals each beside the call that
#                must still work.
#   IDENTITY     THE LOAD-BEARING TIER, and a THREE-WAY DIFFERENCE. The same
#                filename re-dropped: with new contents AND a new size, "path"
#                must skip while "stamp" and "content" take; with the SAME size
#                and the SAME mtime, "stamp" must skip while "content" still
#                takes. Either case alone passes on a ledger that always answers
#                one way, and the second needs `touch -r`, which is why it is
#                here and not in the fixture.
#   STABLE_FOR   the window, without a clock: a backdated file is ready and a
#                fresh one is not, asserted as a DIFFERENCE in one run. The
#                design's own measurement is that the window is a RACE, so what
#                is testable is the rule, not the safety.
#   VANISHED     a dangling symlink is the vanished file FROZEN -- measured, the
#                listing reports it (type=file, size=unknown) and `exists`
#                answers false, which is why the check is a QUESTION rather than
#                a caught raise. It must warn, skip, and the scan must still
#                take the file beside it.
#   CRASH        SIGKILL mid-import. Durability is a claim about what survives a
#                death, so the tier performs one: a second `open` must report
#                EXACTLY the files that completed -- not fewer (the journal was
#                not durable) and not more (it recorded work that never ran).
#   CONCURRENCY  two runs at once. Measured, `lock` blocks and has no
#                non-blocking form, so the claim is "one WAITS" and the tier
#                measures the wait rather than asserting a refusal there is no
#                way to make.
#   COMPACTION   a journal folded into the snapshot leaves the same answer, and
#                the snapshot is written BEFORE the journal is removed.
#   REPEATS      tests/intake_repeats_test.bas -- a file whose identity was
#                already taken is reported by `repeats` (never the original,
#                still waiting for its archive) and moved by `set_aside`
#                without touching the ledger (gbasic-books G4).
#   VALGRIND
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -euo pipefail

cd "$(dirname "$0")/.."
source tests/valgrind_tier.sh
make >/dev/null
export GBASIC_PATH=stdlib
export TZ=UTC

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

# One scanner used by most tiers: open with a declared identity and readiness,
# take everything that arrived, print the count.
# NOTE the ledger's NAME and the identity RULE are separate arguments. The
# first draft derived one from the other, which cost two tiers: the compaction
# tier asked for a ledger called "split" and was refused as an unknown identity,
# and the concurrency tier -- which discarded the scanner's output with
# `|| true` -- read that same refusal as "the lock does not block", reporting a
# missing lock over a lock that works. The reports-the-wrong-cause class, from
# inside a tier written to measure something else.
cat > "$work/scan.bas" <<'BAS'
load intake
program main(args)
    root = args[0]
    name = args[1]
    ident = args[2]
    ready = args[3]
    led = intake.open({file}(root + "/." + name + ".json"),
                      { identity: ident, ready: ready })
    n = 0
    for each f in intake.arrived(led, {dir}root, "**/*.csv")
        n = n + 1
        led = intake.taken(led, f, { seq: n })
    end for
    print "took " + string(n)
    intake.close(led)
end program
BAS

printf 'TIER semantics: the round trip, durability, and the refusals\n'
if ! timeout -k 5 120 ./gbasic tests/intake_test.bas "$work/fx" >"$work/out" 2>"$work/err"; then
    cat "$work/err"; fail "the fixture did not run"
elif grep -q MISMATCH "$work/out"; then
    grep MISMATCH "$work/out"; fail "the fixture disagreed with itself"
elif ! grep -qx 'mismatches: 0' "$work/out"; then
    fail "the fixture did not finish"
else
    n=$(sed -n 's/^checks: //p' "$work/out")
    if [ -z "$n" ] || [ "$n" -lt 40 ]; then
        fail "only ${n:-0} checks ran, wanted at least 40"
    else
        pass "$n checks"
    fi
fi

printf 'TIER repeats: a file sent again is reported, and can be set aside\n'
# gbasic-books volume 3, G4: `arrived` rightly leaves out a file whose identity
# was already taken, and nothing else reported it, so a resend sat in the drop
# folder for good. The fixture's load-bearing check is that the ORIGINAL --
# taken, still where it was taken from -- is never reported as a repeat of
# itself, under "content" and under "path".
mkdir -p "$work/rep"
if ! timeout -k 5 120 ./gbasic tests/intake_repeats_test.bas "$work/rep" >"$work/rep.out" 2>"$work/rep.err"; then
    cat "$work/rep.err"; fail "the repeats fixture did not run"
elif grep -q MISMATCH "$work/rep.out"; then
    grep MISMATCH "$work/rep.out"; fail "the repeats fixture disagreed with itself"
elif ! grep -qx 'mismatches: 0' "$work/rep.out"; then
    fail "the repeats fixture did not finish"
else
    n=$(sed -n 's/^checks: //p' "$work/rep.out")
    if [ -z "$n" ] || [ "$n" -lt 24 ]; then
        fail "repeats: only ${n:-0} checks ran, wanted at least 24"
    else
        pass "repeats: $n checks"
    fi
fi

printf 'TIER identity: a three-way difference over the same re-dropped name\n'
# CASE A -- the re-drop changes the SIZE. "path" is the only rule that should
# skip it.
for mode in path stamp content; do
    d="$work/idA_$mode"; mkdir -p "$d"
    printf 'v1\n' > "$d/daily.csv"
    ./gbasic "$work/scan.bas" "$d" led "$mode" renamed >/dev/null
    printf 'v2-and-longer\n' > "$d/daily.csv"
    got=$(./gbasic "$work/scan.bas" "$d" led "$mode" renamed)
    case "$mode:$got" in
        "path:took 0")    pass "A/path skips a re-drop (the path has not changed)" ;;
        "stamp:took 1")   pass "A/stamp takes it (the size has)" ;;
        "content:took 1") pass "A/content takes it (the bytes have)" ;;
        *) fail "A/$mode answered '$got'" ;;
    esac
done
# CASE B -- the re-drop keeps the size AND the mtime, which is a corrected file
# of the same length. Only "content" can see it, and this is the case that
# separates the two cheap rules from the expensive one.
for mode in stamp content; do
    d="$work/idB_$mode"; mkdir -p "$d"
    printf 'AAAA\n' > "$d/fixed.csv"
    touch -d '2026-03-04 05:06:07' "$d/fixed.csv"
    ./gbasic "$work/scan.bas" "$d" led "$mode" renamed >/dev/null
    printf 'BBBB\n' > "$d/fixed.csv"
    touch -d '2026-03-04 05:06:07' "$d/fixed.csv"
    size_now=$(wc -c < "$d/fixed.csv")
    got=$(./gbasic "$work/scan.bas" "$d" led "$mode" renamed)
    case "$mode:$got" in
        "stamp:took 0")   pass "B/stamp skips it -- same path, same $size_now bytes, same mtime" ;;
        "content:took 1") pass "B/content takes it, which is what the hash is FOR" ;;
        *) fail "B/$mode answered '$got' (size $size_now)" ;;
    esac
done

printf 'TIER path+content: a resend and a re-extract told apart\n'
# Book gap G38: extracts named by their period. Under "content" two empty days
# were one file (the control here), under "path" a re-extract with new bytes
# was a plain repeat; "path+content" reports a repeat with `same_content`.
mkdir -p "$work/pc"
if ! timeout -k 5 120 ./gbasic tests/intake_path_content_test.bas "$work/pc" >"$work/pc.out" 2>"$work/pc.err"; then
    cat "$work/pc.err"; fail "the path+content fixture did not run"
elif grep -q MISMATCH "$work/pc.out" || ! grep -qx 'mismatches: 0' "$work/pc.out"; then
    grep MISMATCH "$work/pc.out"; fail "path+content"
else
    pass "path+content: $(sed -n 's/^checks: //p' "$work/pc.out") checks"
fi

printf 'TIER stable_for: the window, asserted without a clock\n'
# A backdated file is past any window; a file written now is not. Both in ONE
# run, so the tier is a difference rather than a fact about how fast the machine
# got to the second assertion.
d="$work/stable"; mkdir -p "$d"
printf 'old\n' > "$d/old.csv"
touch -d '2026-01-01 00:00:00' "$d/old.csv"
printf 'new\n' > "$d/new.csv"
cat > "$work/stable.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/.s.json"),
                      { identity: "path", ready: { stable_for: 1 hour } })
    for each f in intake.arrived(led, {dir}args[0], "**/*.csv")
        print "ready " + f.name
    end for
    intake.close(led)
end program
BAS
out=$(./gbasic "$work/stable.bas" "$d")
if grep -qx 'ready old.csv' <<<"$out"; then
    pass "a file older than the window is ready"
else
    printf '%s\n' "$out"; fail "a backdated file was not ready"
fi
if grep -qx 'ready new.csv' <<<"$out"; then
    printf '%s\n' "$out"; fail "a file written a moment ago was taken as settled"
else
    pass "CONTROL: one written a moment ago is not"
fi

printf 'TIER vanished: a file in the listing that is not there to read\n'
# A dangling symlink is that case FROZEN, which is the only deterministic way
# to write it -- a real mid-scan deletion is a race with another process.
d="$work/vanish"; mkdir -p "$d"
printf 'real\n' > "$d/real.csv"
# MADE BY gBASIC, with the premise asserted. `ln -s` is not a portable way to
# get a symlink: under MSYS2 it FAILS OUTRIGHT for this shape (reported from a
# Windows run 2026-10-17), and where it does not fail it silently makes a COPY
# unless MSYS=winsymlinks:nativestrict -- and a copy of a nonexistent target
# cannot be made at all, so the tier would have no dangling entry and would
# report that one was not announced. `symlink` is a builtin since 0.11.0.
printf 'symlink("/nonexistent/gone.csv", "%s/gone.csv")\nprint is_symlink("%s/gone.csv")\n' \
    "$d" "$d" > "$work/mklink.bas"
if [ "$(./gbasic "$work/mklink.bas" 2>&1 | tail -1)" != "true" ]; then
    # A FAILURE, NOT A SKIP: without a dangling entry this tier asserts that a
    # withdrawn file is announced while never withdrawing one, which is the
    # vacuous pass the whole tier exists to rule out.
    fail "could not create a dangling symlink, so the vanished tier has no premise"
fi
set +e
out=$(./gbasic "$work/scan.bas" "$d" led content renamed 2>&1); rc=$?
set -e
if [ "$rc" != "0" ]; then
    printf '%s\n' "$out"; fail "the scan died on a dangling entry (exit $rc)"
elif ! grep -q "vanished during the scan" <<<"$out"; then
    printf '%s\n' "$out"; fail "it was skipped in SILENCE -- a withdrawn file must be reported"
elif ! grep -qx "took 1" <<<"$out"; then
    printf '%s\n' "$out"; fail "the scan did not continue to the file beside it"
else
    pass "it warns, skips, and still takes the file beside it"
fi
# The premise the tier rests on, asserted rather than assumed: the LISTING
# reports the entry while `exists` denies it, which is why the check is a value
# question and not a caught raise.
cat > "$work/premise.bas" <<'BAS'
program main(args)
    seen = 0
    for each f in files({dir}args[0], "**/*.csv")
        if f.name = "gone.csv" then
            seen = 1
            print "listing reports it: type=" + f.type + " size=" + string(f.size)
            print "exists says: " + string(exists({file}f.path))
        end if
    end for
    if seen = 0 then
        print "PREMISE LOST: the listing did not report the dangling entry"
    end if
end program
BAS
pout=$(./gbasic "$work/premise.bas" "$d")
if grep -q "listing reports it" <<<"$pout" && grep -qx "exists says: false" <<<"$pout"; then
    pass "PREMISE: the listing reports it and exists() denies it"
else
    printf '%s\n' "$pout"; fail "the premise this tier rests on does not hold"
fi

printf 'TIER crash: a SIGKILL mid-import, and what the ledger says afterwards\n'
# DURABILITY IS A CLAIM ABOUT WHAT SURVIVES A DEATH, so the tier performs one.
# The importer publishes a gate file after N files so the kill lands provably
# mid-run, and is killed with -9: a caught error would prove nothing about a
# half-written ledger.
d="$work/crash"; mkdir -p "$d"
for i in 1 2 3 4 5 6; do printf 'row %d\n' "$i" > "$d/f$i.csv"; done
cat > "$work/crasher.bas" <<'BAS'
load intake
program main(args)
    root = args[0]
    stop_after = number(args[1])
    led = intake.open({file}(root + "/.c.json"),
                      { identity: "path", ready: "renamed" })
    n = 0
    for each f in intake.arrived(led, {dir}root, "**/*.csv")
        led = intake.taken(led, f, { seq: n })
        n = n + 1
        if n = stop_after then
            ' Published only once the work is durable, so the kill below cannot
            ' race the append it is meant to land after.
            gate {file}= root + "/gate"
            write(gate, string(n))
            ' Nothing else to do but wait to be killed.
            sleep(30)
        end if
    end for
    print "finished " + string(n)
    intake.close(led)
end program
BAS
rm -f "$d/gate"
./gbasic "$work/crasher.bas" "$d" 3 >"$work/crash.out" 2>&1 &
cpid=$!
for _ in $(seq 1 100); do [ -f "$d/gate" ] && break; sleep 0.1; done
if [ ! -f "$d/gate" ]; then
    kill -9 $cpid 2>/dev/null || true
    fail "the importer never reached its gate -- nothing was measured"
else
    kill -9 $cpid 2>/dev/null || true
    wait $cpid 2>/dev/null || true
    # The lock is released by the KERNEL when the process dies, which is what
    # makes a killed run survivable rather than a wedged directory.
    cat > "$work/after.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/.c.json"),
                      { identity: "path", ready: "renamed" })
    print "recorded " + string(intake.count_taken(led))
    rest = intake.arrived(led, {dir}args[0], "**/*.csv")
    print "remaining " + string(count(rest))
    intake.close(led)
end program
BAS
    set +e
    aout=$(timeout -k 5 30 ./gbasic "$work/after.bas" "$d" 2>&1); arc=$?
    set -e
    if [ "$arc" != "0" ]; then
        printf '%s\n' "$aout"; fail "the ledger could not be opened after the kill (exit $arc)"
    elif grep -qx "recorded 3" <<<"$aout" && grep -qx "remaining 3" <<<"$aout"; then
        pass "exactly the 3 that completed survived, and the other 3 are still to do"
    else
        printf '%s\n' "$aout"
        fail "the ledger did not report exactly what completed"
    fi
fi

printf 'TIER concurrency: the second run waits, because it cannot refuse\n'
# `lock` blocks and has no non-blocking form -- measured at 2.91s against a
# 3.0s holder while designing this -- so "one waits or refuses" is only half
# available, and this tier measures the half that is.
d="$work/conc"; mkdir -p "$d"
printf 'x\n' > "$d/a.csv"
cat > "$work/holder.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/.h.json"),
                      { identity: "path", ready: "renamed" })
    gate {file}= args[0] + "/held"
    write(gate, "1")
    sleep(3.0)
    intake.close(led)
end program
BAS
rm -f "$d/held"
./gbasic "$work/holder.bas" "$d" >/dev/null 2>&1 &
hpid=$!
for _ in $(seq 1 100); do [ -f "$d/held" ] && break; sleep 0.1; done
if [ ! -f "$d/held" ]; then
    kill -9 $hpid 2>/dev/null || true
    fail "the first run never took the lock -- nothing was measured"
else
    start=$(date +%s%N)
    set +e
    cout=$(timeout -k 5 30 ./gbasic "$work/scan.bas" "$d" h path renamed 2>&1); crc=$?
    set -e
    end=$(date +%s%N)
    waited=$(( (end - start) / 100000000 ))   # tenths of a second
    wait $hpid 2>/dev/null || true
    # The output is KEPT and checked first. Discarding it is how the first draft
    # of this tier reported a missing lock over a second run that had merely
    # been refused for an unrelated reason.
    if [ "$crc" != "0" ]; then
        printf '%s\n' "$cout"
        fail "the second run did not complete (exit $crc) -- this tier measured nothing"
    elif [ "$waited" -ge 15 ]; then
        pass "the second run waited $(( waited / 10 )).$(( waited % 10 ))s for the first"
    else
        fail "the second run did not wait (only $(( waited / 10 )).$(( waited % 10 ))s) -- two runs can interleave"
    fi
fi

printf 'TIER compaction: folding the journal changes no answer\n'
d="$work/compact"; mkdir -p "$d"
for i in 1 2 3 4; do printf 'c %d\n' "$i" > "$d/c$i.csv"; done
./gbasic "$work/scan.bas" "$d" path path renamed >/dev/null
if [ -f "$d/.path.json" ] && [ ! -f "$d/.path.json.journal" ]; then
    pass "close left a snapshot and no journal"
else
    ls -la "$d"; fail "the journal was not folded in"
fi
before=$(./gbasic "$work/scan.bas" "$d" path path renamed)
# Now put the SAME four entries back as a journal beside the snapshot and make
# the snapshot stale, which is the state a crashed run leaves: the answer must
# not change.
cat > "$work/split.bas" <<'BAS'
load intake
program main(args)
    ' An empty snapshot plus a journal holding everything -- the worst split
    ' there is, and the one a run killed before its first close produces.
    led = intake.open({file}(args[0] + "/.split.json"),
                      { identity: "path", ready: "renamed" })
    for each f in intake.arrived(led, {dir}args[0], "**/*.csv")
        led = intake.taken(led, f, {})
    end for
    print "took " + string(intake.count_taken(led))
    ' Deliberately NOT closed: no snapshot is written, so everything this run
    ' knows lives in the journal alone.
end program
BAS
./gbasic "$work/split.bas" "$d" >"$work/split.out" 2>&1
again=$(./gbasic "$work/scan.bas" "$d" split path renamed 2>&1 || true)
if [ "$(cat "$work/split.out")" = "took 4" ] && [ "$again" = "took 0" ]; then
    pass "a run that never closed is still recorded: replayed from the journal alone"
else
    printf 'first: %s\nsecond: %s\n' "$(cat "$work/split.out")" "$again"
    fail "a journal-only ledger did not survive"
fi
[ "$before" = "took 0" ] && pass "CONTROL: the compacted ledger still answers 'nothing new'" \
    || fail "the compacted ledger lost its entries ($before)"

printf 'TIER ordering: a failed snapshot write must not lose the journal\n'
# `compact` writes the snapshot and THEN removes the journal, and the comment
# saying why was for two hours the only thing asserting it: a perturbation that
# swapped the two lines left every other tier GREEN. The claim is only testable
# if a durable write can be made to FAIL on purpose, and the way to do that is
# to put a directory where the snapshot has to go -- after `open`, since `open`
# now refuses a ledger it cannot read.
d="$work/ordering"; mkdir -p "$d/data"
for i in 1 2 3; do printf 'x%d\n' "$i" > "$d/data/f$i.csv"; done
cat > "$work/ordering.bas" <<'BAS'
load intake
program main(args)
    root = args[0]
    led = intake.open({file}(root + "/led.json"),
                      { identity: "path", ready: "renamed" })
    for each f in intake.arrived(led, {dir}(root + "/data"), "*.csv")
        led = intake.taken(led, f, {})
    end for
    print "took " + string(intake.count_taken(led))
    make_dir(root + "/led.json")
    on error goto next
    intake.close(led)
    if error then
        print "close raised"
        error.clear()
    else
        print "close SUCCEEDED"
    end if
end program
BAS
oout=$(./gbasic "$work/ordering.bas" "$d" 2>&1 || true)
if ! grep -qx "took 3" <<<"$oout"; then
    printf '%s\n' "$oout"; fail "the ordering tier did not get as far as taking its files"
elif ! grep -qx "close raised" <<<"$oout"; then
    printf '%s\n' "$oout"; fail "close did not fail, so this tier measured nothing"
elif [ -f "$d/led.json.journal" ] && [ "$(wc -l < "$d/led.json.journal")" = "3" ]; then
    pass "the write failed and all 3 entries are still in the journal"
else
    fail "the journal was removed before the snapshot was durable -- 3 entries lost"
fi

printf 'TIER a directory where a file should be\n'
# FOUND BY THIS LIBRARY AND FIXED IN THE RUNTIME: `read` on a directory used to
# ABORT the interpreter (fopen succeeds, ftell answers LONG_MAX, malloc fails,
# abort) -- SIGABRT and a core dump, which takes block-buffered stdout with it,
# so a program tracing its progress printed nothing at all. `persist.read_status`
# then raised out of the one function whose contract is that it never does.
cat > "$work/dirread.bas" <<'BAS'
load persist
program main(args)
    on error goto next
    t = read({file}args[0])
    if error then
        print "read refused: " + error.message
        error.clear()
    else
        print "read ANSWERED " + string(len(t)) + " bytes for a directory"
    end if
    st = persist.read_status(args[0])
    if error then
        print "read_status RAISED, which its contract forbids"
        error.clear()
    else
        print "read_status: " + st.status
    end if
end program
BAS
mkdir -p "$d/adirectory"
dout=$(./gbasic "$work/dirread.bas" "$d/adirectory" 2>&1 || true)
if grep -q "read refused.*Is a directory" <<<"$dout"; then
    pass "read names it rather than aborting the process"
else
    printf '%s\n' "$dout"; fail "read on a directory did not refuse by name"
fi
if grep -qx "read_status: corrupt" <<<"$dout"; then
    pass "persist.read_status keeps its promise and reports it as a value"
else
    printf '%s\n' "$dout"; fail "persist.read_status did not report an unreadable store as a value"
fi
# THE CONTROL: an ordinary file still reads, so neither fix is "refuse things".
printf 'hello\n' > "$d/ordinary.txt"
cout2=$(./gbasic "$work/dirread.bas" "$d/ordinary.txt" 2>&1 || true)
if grep -q "read ANSWERED 6 bytes" <<<"$cout2"; then
    pass "CONTROL: an ordinary file still reads, and its status is still reported"
else
    printf '%s\n' "$cout2"; fail "an ordinary file stopped reading"
fi

printf 'TIER cross-device archive: the path that must not lose the original\n'
# THE CASE THE WHOLE ARCHIVE MECHANISM IS SHAPED BY, and the fixture cannot
# reach it: on one filesystem `atomic_replace` is a single rename and nothing
# can be lost, while ACROSS filesystems it refuses and the library falls back to
# copy, check the byte count, delete. An archive on another mount is the
# ordinary ETL arrangement, so this is not a corner.
#
# /dev/shm is a tmpfs on every Linux, which is why it is the second filesystem
# here; the tier SKIPS WITH A REASON if it is not one, rather than passing while
# measuring a same-filesystem move twice.
#
# THE QUESTION IS WHETHER IT IS A DIFFERENT DEVICE, not whether it is tmpfs --
# which is run_nap_fs's own gate for the same premise, and the stronger of the
# two: `stat -f -c %T` answers the filesystem's NAME, so a /dev/shm bind-mounted
# from the same filesystem would have passed this gate and measured a
# same-filesystem move after all, and on a machine with no tmpfs at all (win11,
# where there is no /dev/shm) the code below said FAIL while the comment above
# it said SKIP -- it failed for a fact about the machine, which is the shape
# tests/premise.sh exists to stop (measured 2026-12-14).
#
# THE FIXTURE IS WRITTEN BEFORE THE GATE because the fast-path tier below
# runs the SAME program within one filesystem. It used to be written inside
# the cross-device branch, so where there is no second filesystem the fast
# path invoked a file that was never created: `set -e` ended the suite one
# line after its TIER header with nothing printed (measured here 2026-12-14
# by forcing the gate shut, which is why the skip path gets forced at all).
cat > "$work/xdev.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/l.json"),
                      { identity: "content", ready: "renamed" })
    for each f in intake.arrived(led, {dir}(args[0] + "/data"), "**/*.csv")
        led = intake.taken(led, f, {})
        led = intake.archive(led, f, { to: {dir}args[1], keep: 1 day })
        print "archived " + f.relative
    end for
    intake.close(led)
end program
BAS

shm=""
work_dev="$(gb_stat_device "$work" 2>/dev/null || printf A)"
if [ -d /dev/shm ] && [ -w /dev/shm ]; then
    shm_dev="$(gb_stat_device /dev/shm 2>/dev/null || printf A)"
    [ "$shm_dev" != "$work_dev" ] && shm="/dev/shm/gbintake.$$"
fi
if [ -z "$shm" ]; then
    pass "SKIP: no second filesystem here (/dev/shm is absent or the same device), so the cross-device path was NOT measured"
else
    mkdir -p "$shm"
    d="$work/xdev"; mkdir -p "$d/data/2026/Q1"
    printf 'across devices\n' > "$d/data/2026/Q1/vendor.csv"
    set +e
    xout=$(./gbasic "$work/xdev.bas" "$d" "$shm" 2>&1); xrc=$?
    set -e
    if [ "$xrc" != "0" ]; then
        printf '%s\n' "$xout"; fail "the cross-device archive failed (exit $xrc)"
    elif [ -f "$shm/2026/Q1/vendor.csv" ] && [ ! -f "$d/data/2026/Q1/vendor.csv" ]; then
        bytes=$(wc -c < "$shm/2026/Q1/vendor.csv")
        want=$(printf 'across devices\n' | wc -c)
        if [ "$bytes" = "$want" ]; then
            pass "copied across filesystems with the tree mirrored, original removed, $bytes bytes intact"
        else
            fail "the archived file is $bytes bytes, wanted $want -- the copy was not checked"
        fi
    else
        ls -R "$shm" "$d/data" 2>&1 | head -10
        fail "the file did not cross the filesystem boundary"
    fi
    rm -rf "$shm"
fi

printf 'TIER fast path: a same-filesystem archive RENAMES, by inode\n'
# AN OPTIMISATION NOTHING MEASURES IS ONE THAT CAN QUIETLY STOP HAPPENING, and
# the first draft of this tier measured the wrong thing: it timed a 64 MB
# archive within one filesystem against the same across two and reported 1.3x,
# because the second filesystem is tmpfs -- copying 64 MB into RAM from page
# cache is barely slower than a rename, so the ratio could not discriminate and
# said so.
#
# THE INODE IS EXACT AND COSTS NOTHING. A rename keeps it; a copy cannot. So the
# claim is asserted as an IDENTITY rather than as a speed, and a 3-byte file
# measures it as well as a large one. The discriminator in the library is a
# MESSAGE match (`atomic_replace` naming "same filesystem"), and if that
# sentence is ever reworded this is the tier that notices -- everything would
# still be correct and merely slower, which is the safe direction and the reason
# the match is acceptable at all.
d="$work/fast"; mkdir -p "$d/data"
printf 'rename me\n' > "$d/data/one.csv"
src_inode=$(stat -c %i "$d/data/one.csv")
./gbasic "$work/xdev.bas" "$d" "$d/arch" >/dev/null 2>&1 || true
if [ ! -f "$d/arch/one.csv" ]; then
    ls -R "$d" 2>&1 | head -5
    fail "the same-filesystem archive did not happen -- this tier measured nothing"
elif [ -f "$d/data/one.csv" ]; then
    fail "the original is still there, so nothing was archived"
else
    dst_inode=$(stat -c %i "$d/arch/one.csv")
    if [ "$src_inode" = "$dst_inode" ]; then
        pass "inode $src_inode is unchanged -- it was renamed, not copied"
    else
        fail "inode $src_inode became $dst_inode -- the file was COPIED within one filesystem, so the rename path is gone (has the atomic_replace message been reworded?)"
    fi
fi
# THE CONTROL, and it is what stops "the inodes matched" from being a fact about
# `stat` rather than about the library: across filesystems the same program must
# produce a DIFFERENT inode, because a rename is impossible there.
if [ -z "$shm" ]; then
    # AND THE INODE CHECK ABOVE IS LEFT WITHOUT ITS CONTROL, which the skip says
    # in as many words: the match it found is still a real measurement of a
    # same-filesystem rename, but nothing here shows it would have DIFFERED
    # across filesystems, so the reading "stat says what the library did" is
    # unsupported on this machine rather than wrong.
    pass "SKIP: no second filesystem here, so the control for the inode check was NOT measured -- the match above stands unsupported"
else
    shm2="/dev/shm/gbintake-ctl.$$"
    mkdir -p "$shm2"
    d2="$work/fastx"; mkdir -p "$d2/data"
    printf 'copy me\n' > "$d2/data/one.csv"
    src2=$(stat -c %i "$d2/data/one.csv")
    ./gbasic "$work/xdev.bas" "$d2" "$shm2" >/dev/null 2>&1 || true
    if [ ! -f "$shm2/one.csv" ]; then
        fail "the cross-filesystem control did not archive anything"
    else
        dst2=$(stat -c %i "$shm2/one.csv")
        if [ "$src2" != "$dst2" ]; then
            pass "CONTROL: across filesystems the inode changes ($src2 -> $dst2), so the check above is about the library"
        else
            fail "the inode survived a cross-filesystem move, which is impossible -- the tier is comparing the wrong files"
        fi
    fi
    rm -rf "$shm2"
fi

printf 'TIER retention has no calendar in it, under a timezone that has DST\n'
# THE BUG THIS TIER EXISTS FOR WAS MINE, and the suite as a whole cannot see it:
# `keep: 180 days` was first turned into seconds as `to_epoch(from_epoch(0) + d)`,
# which is datetime arithmetic in LOCAL time, so adding 180 days across a DST
# boundary answered 15548400 -- an hour short of 15552000, a plausible number
# nobody would question. Every other tier runs under the `TZ=UTC` this file
# exports for determinism, where there is no DST and the wrong arithmetic gives
# the right answer.
#
# So this tier states the timezone itself, and asserts the figure is the SAME in
# both -- which is what "no calendar in it" means.
cat > "$work/retention.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/l.json"),
                      { identity: "path", ready: "renamed" })
    f {file}= args[0] + "/one.csv"
    write(f, "x\n")
    c = intake.arrived(led, {dir}args[0], "*.csv")
    led = intake.taken(led, c[0], {})
    led = intake.archive(led, c[0], { to: {dir}(args[0] + "/a"), keep: 180 days })
    row = intake.entry_for(led, c[0].identity)
    print string(row.keep.total_seconds)
    intake.close(led)
end program
BAS
r_utc=""; r_dst=""
for tz in UTC America/New_York; do
    d="$work/ret-$(printf '%s' "$tz" | tr / -)"; mkdir -p "$d"
    set +e
    got=$(TZ="$tz" ./gbasic "$work/retention.bas" "$d" 2>&1 | tail -1); grc=$?
    set -e
    if [ "$grc" != "0" ]; then
        printf '%s\n' "$got"; fail "the retention probe did not run under TZ=$tz"
        got="failed"
    fi
    if [ "$tz" = "UTC" ]; then r_utc=$got; else r_dst=$got; fi
done
# 180 * 24 * 3600, computed here rather than copied, so the expectation cannot
# drift from its own arithmetic.
want=$(( 180 * 24 * 3600 ))
if [ "$r_utc" = "$want" ] && [ "$r_dst" = "$want" ]; then
    pass "180 days is $want seconds under UTC and under a DST timezone alike"
elif [ "$r_utc" = "$want" ]; then
    fail "180 days is $want under UTC but $r_dst under America/New_York -- the retention is going through local time"
else
    fail "180 days measured $r_utc under UTC, wanted $want"
fi

printf 'TIER tripwire: archive may not reach for `move`\n'
# THE ONE CLAIM NO BEHAVIOURAL TEST IN THIS FILE CAN REACH, and it was proven
# unreachable rather than assumed: a perturbation replacing the whole
# atomic_replace/copy-check-delete dance with a single `move` left EVERY OTHER
# TIER GREEN -- including the inode check, because `move` renames on one
# filesystem too. Of course it did: `move` produces the right outcome whenever
# nothing goes wrong, and what the split buys only shows on a filesystem that
# reports a successful `fclose` without writing the bytes.
#
# So the instrument is the SOURCE, the way run_discovery.sh's no-inference
# tripwire reads the source because its fixture cannot see the difference.
# `move`'s cross-device fallback is copy-then-unlink with NO CHECK BETWEEN, so
# using it here would remove the original before anything had looked at what
# landed -- and the ledger would hold no record, leaving the next run with
# neither the file nor a note of it.
intake_src=stdlib/intake.bas
if grep -nE '^[^'"'"']*\bmove\(' "$intake_src" >/dev/null 2>&1; then
    grep -nE '^[^'"'"']*\bmove\(' "$intake_src"
    fail "intake calls move() -- the archive step must copy, CHECK THE BYTE COUNT, then delete"
else
    pass "no move() anywhere in the library"
fi
# AND THE TWO HALVES THAT REPLACE IT MUST BOTH BE THERE, since "no move" is
# equally satisfied by a copy with no check after it.
if grep -q 'atomic_replace(entry.path, target)' "$intake_src" \
   && grep -q 'if after != before then' "$intake_src"; then
    pass "the rename attempt and the byte-count check are both present"
else
    fail "the archive step is missing either the rename attempt or the size check"
fi
# THE VACUITY CONTROL: "no offenders" is equally satisfied by a scanner that
# read nothing, so the same scan must FLAG a planted call.
planted="$work/planted.bas"
printf 'library x\n    function f(a, b)\n        move(a, b)\n    end function\nend library\n' > "$planted"
if grep -nE '^[^'"'"']*\bmove\(' "$planted" >/dev/null 2>&1; then
    pass "CONTROL: the same scan flags a planted move()"
else
    fail "the scan does not flag a planted move() -- it is measuring nothing"
fi
# AND THAT THE SCAN READS CODE RATHER THAN PROSE: this library's comments
# discuss `move` at length, and a scanner that read them would report the
# ARGUMENT for the rule as a breach of it -- the mistake run_libcurl_floor.sh
# records from its own first draft.
commented="$work/commented.bas"
printf 'library x\n    %s `move` is deliberately not used here.\n    function f()\n        return 1\n    end function\nend library\n' "'" > "$commented"
if grep -nE '^[^'"'"']*\bmove\(' "$commented" >/dev/null 2>&1; then
    fail "the scan reads comments -- it would report the reason for the rule as a breach of it"
else
    pass "CONTROL: a comment mentioning move() is not a call"
fi

printf 'TIER purge survives a kill, and a dropped ledger is not destructive\n'
# Two claims the fixture cannot make. A purge is journaled per entry, so a run
# killed in the middle must come back saying exactly which files are gone --
# and a caller who throws away the ledger `purge` returns (the easiest mistake
# this API offers, and one I made in its own worked example) must lose nothing,
# because `close` replays the journal before it compacts.
d="$work/purgekill"; mkdir -p "$d/data"
for i in 1 2 3 4; do printf 'p %d\n' "$i" > "$d/data/p$i.csv"; done
cat > "$work/setup.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/l.json"),
                      { identity: "path", ready: "renamed" })
    for each f in intake.arrived(led, {dir}(args[0] + "/data"), "*.csv")
        led = intake.taken(led, f, { n: 1 })
        led = intake.archive(led, f, { to: {dir}(args[0] + "/arch"), keep: 1 second })
    end for
    print "archived " + string(intake.count_taken(led))
    intake.close(led)
end program
BAS
cat > "$work/dropped.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/l.json"),
                      { identity: "path", ready: "renamed" })
    ' THE MISTAKE, on purpose: the returned ledger is thrown away.
    rep = intake.purge(led, { as_of: now() + 1 hour, dry_run: false })
    print "purged " + string(rep.purged)
    intake.close(led)
end program
BAS
cat > "$work/after_purge.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/l.json"),
                      { identity: "path", ready: "renamed" })
    marked = 0
    for each id in keys(led.taken)
        if led.taken[id].purged_at != nothing then
            marked = marked + 1
        end if
    next
    print "entries " + string(intake.count_taken(led)) + " marked " + string(marked)
    ' And nothing is due a second time.
    r = intake.purge(led, { as_of: now() + 10 years })
    print "due again " + string(r.due)
    intake.close(led)
end program
BAS
./gbasic "$work/setup.bas" "$d" >/dev/null
dout=$(./gbasic "$work/dropped.bas" "$d" 2>&1)
aout=$(./gbasic "$work/after_purge.bas" "$d" 2>&1)
if [ "$dout" != "purged 4" ]; then
    printf '%s\n' "$dout"; fail "the purge did not run ($dout)"
elif [ "$(ls -1 "$d/arch" 2>/dev/null | wc -l)" != "0" ]; then
    ls -la "$d/arch"; fail "the archived files were not deleted"
elif grep -qx "entries 4 marked 4" <<<"$aout" && grep -qx "due again 0" <<<"$aout"; then
    pass "all 4 purges survived a ledger the caller dropped, and none is due again"
else
    printf '%s\n' "$aout"
    fail "a dropped ledger lost the purge record -- close compacted over the journal"
fi

printf 'TIER purge refuses to touch what was never archived, under a kill\n'
# RULE 1 as a DIFFERENCE, across processes: one file archived, one taken and
# never archived, and a purge of everything older than ten years must take
# exactly one of them. The fixture asserts this in-process; here it is asserted
# through the LEDGER FILE, which is what a later run actually reads.
d="$work/rule1"; mkdir -p "$d/data"
printf 'archived\n' > "$d/data/moved.csv"
printf 'never\n' > "$d/data/kept.csv"
cat > "$work/rule1.bas" <<'BAS'
load intake
program main(args)
    led = intake.open({file}(args[0] + "/l.json"),
                      { identity: "path", ready: "renamed" })
    for each f in intake.arrived(led, {dir}(args[0] + "/data"), "*.csv")
        led = intake.taken(led, f, {})
        if f.name = "moved.csv" then
            led = intake.archive(led, f, { to: {dir}(args[0] + "/arch"), keep: 1 second })
        end if
    end for
    intake.close(led)
end program
BAS
./gbasic "$work/rule1.bas" "$d" >/dev/null
# CAPTURED WITH `set -e` OFF, and that is not caution: under `set -euo pipefail`
# a command substitution whose program exits nonzero ENDS THE SUITE SILENTLY --
# no FAIL line, mid-tier, with a green-looking scrollback. Measured here rather
# than feared: the perturbation that drops the archived-only rule makes this
# program RAISE (it tries to delete an entry whose archived path is `nothing`),
# and the first draft of this tier took the whole run down with it instead of
# reporting. Sixth instance of this trap in this tree.
set +e
rout=$(./gbasic "$work/dropped.bas" "$d" 2>&1); rrc=$?
set -e
if [ "$rrc" != "0" ]; then
    printf '%s\n' "$rout"
    fail "the purge did not complete (exit $rrc) -- an entry that was never archived reached the delete"
elif [ "$rout" = "purged 1" ] && [ -f "$d/data/kept.csv" ]; then
    pass "exactly the archived one was purged; the file never archived is untouched"
else
    printf '%s\n' "$rout"; ls -la "$d/data"
    fail "purge did not respect the archived-only rule across a process boundary"
fi

printf 'TIER shape: the journal against the snapshot rewrite it replaced\n'
# THE MEASUREMENT THAT CHOSE THE DESIGN, asserted as a DIFFERENCE BETWEEN TWO
# IMPLEMENTATIONS rather than as a property of one -- because the first two
# drafts of this tier both asserted something FALSE and the numbers said so.
#
# Draft 1 timed whole runs and reported 4.6x over a 10x ledger, which is true
# and is not the claim: `open` parses the snapshot and `close` writes it, so the
# per-RUN cost is legitimately linear in what the ledger holds.
#
# Draft 2 subtracted that baseline and reported 10.9x -- so the per-FILE cost is
# linear too, and the design doc's "it costs nothing" was WRONG. Isolated with
# no intake involved: 120 record-field assignments THROUGH A FUNCTION cost ~0s
# at 2,000 fields and ~1s at 20,000, because a gBASIC record is a VALUE and
# writing one field of a copy detaches the whole field array. The alternative
# that would make it flat -- keeping the map in library-level state -- DOES NOT
# EXIST IN THE LANGUAGE: a variable assigned in one library function is not
# visible from another (`undefined variable: _state`, measured).
#
# So what the journal actually buys is measured HERE against the design it
# replaced, implemented in the tier as a second implementation: the same files,
# the same ledger, with `persist.write_atomic` of the whole snapshot after each
# one. The gate is 5x, and the measurement is far wider than that.
#
# AND THE RATIO IS OF THE DURABILITY WORK, NOT OF THE RUNS -- a THIRD strategy,
# `none`, walks the same files and takes neither, so what both designs pay
# whatever they do is measured and taken off both sides. Drafts 1-3 divided
# whole runs, which hides a fixed cost in the denominator and so reads as a
# property of the MACHINE: on Windows (2026-12-17) the same two designs gave
# 723ms and 3282ms, 4.5x, and the tier called the journal's reason gone on a
# platform where starting a process and parsing a 20,000-entry snapshot cost
# several times what they cost here.
cat > "$work/grow.bas" <<'BAS'
load intake
program main(args)
    root = args[0]
    seed = number(args[1])
    name = args[2]
    led = intake.open({file}(root + "/" + name + ".json"),
                      { identity: "path", ready: "renamed" })
    i = 0
    while i < seed
        led = intake.taken(led, { path: "/seed/" + string(i) + ".csv",
                                  identity: "path:/seed/" + string(i) + ".csv",
                                  relative: string(i) + ".csv", size: 1,
                                  modified: unknown }, {})
        i = i + 1
    end while
    intake.close(led)
    print "seeded " + string(seed)
end program
BAS
# ONE program, two durability strategies, chosen by an argument -- so the
# comparison cannot drift onto different work.
cat > "$work/strategy.bas" <<'BAS'
load intake
load persist
program main(args)
    root = args[0]
    name = args[1]
    how = args[2]
    led = intake.open({file}(root + "/" + name + ".json"),
                      { identity: "path", ready: "renamed" })
    n = 0
    for each f in intake.arrived(led, {dir}(root + "/files"), "*.csv")
        ' THE SHARED FIXED COST, measured as a third strategy rather than
        ' assumed: starting the interpreter, parsing a 20,000-entry snapshot
        ' and walking the directory are paid in full by BOTH designs, so a
        ' ratio of whole runs is a ratio with that cost on both sides of it.
        if how != "none" then
            led = intake.taken(led, f, {})
        end if
        if how = "rewrite" then
            ' THE DESIGN THE JOURNAL REPLACED: per-file durability by rewriting
            ' the whole snapshot. Same guarantee, and this is what it costs.
            persist.write_atomic(root + "/" + name + ".rewrite.json",
                                 { version: 1, identity: "path",
                                   taken: led.taken })
        end if
        n = n + 1
    end for
    print "took " + string(n)
end program
BAS
d="$work/shape"; mkdir -p "$d/files"
for i in $(seq 1 120); do printf 'r\n' > "$d/files/t$i.csv"; done
./gbasic "$work/grow.bas" "$d" 20000 jnl >/dev/null
cp "$d/jnl.json" "$d/rwr.json"
# ALTERNATED, AND EACH STRATEGY'S FASTEST SAMPLE KEPT. Timed once each in
# sequence, the two halves of the ratio could sit in different load windows,
# and in a parallel gate that skewed it: 3.9x against a gate of 5 on
# 2026-10-22, where alone it measures ~6x. The fix run_set_ops.sh already
# uses: both halves in the same windows, the band unchanged. Every sample
# starts from the same directory, since a run marks its 120 files taken.
cp -a "$d" "$d.base"
t_j=0; t_r=0; t_n=0; took_j=""; took_r=""; took_n=""
for round in 1 2 3; do
    for how in journal rewrite none; do
        name=jnl; [ "$how" = "rewrite" ] && name=rwr
        rm -rf "$d"; cp -a "$d.base" "$d"
        start=$(date +%s%N)
        # INTERPRETED IN EITHER LANE: under GBASIC_COMPILE=all each process
        # loads LLVM and compiles before it runs, ~230 ms once, which is
        # nothing to the 2.5 s rewrite and half the journal's run -- 449 ms
        # against 213 interpreted, the ratio 5.7x against 10.4x, and 4.9x in
        # lane 2 of a gate (2026-12-08). This tier measures the journal's
        # I/O design, not the compiler's start; the rest of the suite runs
        # compiled in lane 2 as before.
        took=$(env -u GBASIC_COMPILE ./gbasic "$work/strategy.bas" "$d" "$name" "$how")
        end=$(date +%s%N)
        ms=$(( (end - start) / 1000000 ))
        case "$how" in
            journal)
                if [ "$t_j" -eq 0 ] || [ "$ms" -lt "$t_j" ]; then t_j=$ms; fi
                [ "$took" = "took 120" ] && [ "$round" = 1 ] && took_j=$took
                [ "$took" != "took 120" ] && took_j=$took ;;
            rewrite)
                if [ "$t_r" -eq 0 ] || [ "$ms" -lt "$t_r" ]; then t_r=$ms; fi
                [ "$took" = "took 120" ] && [ "$round" = 1 ] && took_r=$took
                [ "$took" != "took 120" ] && took_r=$took ;;
            none)
                if [ "$t_n" -eq 0 ] || [ "$ms" -lt "$t_n" ]; then t_n=$ms; fi
                [ "$took" = "took 120" ] && [ "$round" = 1 ] && took_n=$took
                [ "$took" != "took 120" ] && took_n=$took ;;
        esac
    done
done
mj=$(( t_j - t_n )); mr=$(( t_r - t_n ))
if [ "$took_j" != "took 120" ] || [ "$took_r" != "took 120" ] || [ "$took_n" != "took 120" ]; then
    fail "the shape tier did not walk its 120 files ($took_j / $took_r / $took_n) -- it measured nothing"
elif [ "$mj" -lt 10 ]; then
    fail "the journal's own work measured only ${mj}ms above the ${t_n}ms both designs pay anyway -- too short to form a ratio, so this tier measured NOTHING"
else
    ratio10=$(( mr * 10 / mj ))
    printf '  .... 120 files into a 20,000-entry ledger: %sms by journal, %sms by snapshot rewrite, %sms taking neither\n' \
        "$t_j" "$t_r" "$t_n"
    if [ "$ratio10" -ge 50 ]; then
        pass "the durability work itself: ${mj}ms by journal against ${mr}ms by snapshot rewrite -- $(( ratio10 / 10 )).$(( ratio10 % 10 ))x"
    else
        fail "the journal is only $(( ratio10 / 10 )).$(( ratio10 % 10 ))x cheaper than rewriting the snapshot (${mj}ms vs ${mr}ms above a shared ${t_n}ms) -- the reason for the journal has gone"
    fi
fi

printf 'TIER valgrind\n'
if vg_available; then
    rm -rf "$work/vg"; mkdir -p "$work/vg"
    if vg_run ./gbasic tests/intake_test.bas "$work/vg" >/dev/null 2>"$work/vg.err"; then
        pass "no definite leak or invalid access"
    else
        tail -30 "$work/vg.err"; fail "valgrind objected"
    fi
    rm -rf "$work/vgrep"; mkdir -p "$work/vgrep"
    if vg_run ./gbasic tests/intake_repeats_test.bas "$work/vgrep" >/dev/null 2>"$work/vgrep.err"; then
        pass "repeats and set_aside: no definite leak or invalid access"
    else
        tail -30 "$work/vgrep.err"; fail "valgrind objected to repeats"
    fi
else
    pass "SKIP (valgrind unavailable)"
fi

exit $status
