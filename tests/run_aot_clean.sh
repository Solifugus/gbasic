#!/usr/bin/env bash
# A built program on a clean headless Linux (Matthew, 2026-12-05: "document
# and test a lean CLI build on clean headless Linux"; docs/aot_design.md §6).
#
# Opt-in, AOT_CONTAINER_TEST=1, since it downloads images and packages:
#   build    a fresh ubuntu:24.04 (the oldest Ubuntu with LLVM 18) installs
#            only a C compiler, make, bison, pkg-config, PCRE2's headers and
#            LLVM, builds gbasic from a copy of this tree with `make LEAN=1`
#            -- every optional module left out: LLVM's packages bring
#            libxml2's and libxcrypt's headers, which a first run found built
#            in, so every program needed libxml2 -- and
#            `--build`s tests/aot's fixtures and a program using the core
#            (text, numbers, a regex, a file, JSON, dates, an actor).
#   run      each executable in a SECOND fresh ubuntu:24.04, nothing
#            installed, no network, as a user that is not root, from a
#            directory holding nothing else: its output must be the
#            interpreter's in the build container, and `ldd` must name only
#            the C library, libm and PCRE2.
#   older    the same executables in debian:12 and ubuntu:22.04, whose C
#            libraries are older than the build's: reported, not required --
#            a built program needs the build machine's glibc or newer, which
#            is what docs/aot_design.md tells a builder (build on the oldest
#            system you ship to).
#
# GATE-LANE: serial -- container builds use most of the machine's cores
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
set -u
cd "$(dirname "$0")/.." || exit 1
status=0
pass() { printf '  ok   %s\n' "$1"; }
fail() { printf '  FAIL %s\n' "$1"; status=1; }

if [ "${AOT_CONTAINER_TEST:-}" != 1 ]; then
    printf 'SKIP (AOT_CONTAINER_TEST=1 runs it; it downloads images and packages) -- a built program on a clean system was NOT measured\n'
    echo "PASS tests/run_aot_clean.sh"
    exit 0
fi
engine=$(command -v podman || command -v docker || true)
[ -n "$engine" ] || { echo "FAIL AOT_CONTAINER_TEST=1 but no podman or docker"; exit 1; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git ls-files -co --exclude-standard | tar -cf "$work/tree.tar" -T - 2>/dev/null
mkdir -p "$work/out"
cat >"$work/core.bas" <<'EOF'
' the core a CLI program uses, built ahead of time on a clean system
function worker(back)
    send(back, "the actor answered")
    return nothing
end function

program main(args)
    words = split("one two three", " ")
    print "words " + string(len(words)) + " " + upper(words[2])
    print "regex " + string(contains("order 1234", regex("[0-9]+")))
    f = temp_file()
    write(f, "line one\nline two\n")
    print "file " + string(len(read_lines(f)))
    delete(f)
    print "json " + json_encode({ a: 1, b: [true, "x"] })
    d = {date}"2026-12-05"
    print "date " + string(d + 30 days)
    price {USD}= "10.10"
    print "money " + string(price * 3)
    w = spawn worker(self())
    print receive()
    print "args " + string(args)
end program
EOF

echo "--- TIER build ---"
cat >"$work/build.sh" <<'EOF'
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null || exit 1
apt-get install -y -qq --no-install-recommends gcc make bison pkg-config libpcre2-dev llvm-18-dev libc6-dev >/dev/null || exit 1
mkdir -p /src && cd /src && tar -xf /work/tree.tar || exit 1
make -j"$(nproc)" LEAN=1 >/work/make.log 2>&1 || exit 1
./gbasic --modules >/work/out/modules.txt || exit 1
cp /work/core.bas /src/core.bas
for f in core.bas tests/aot/top.bas tests/aot/callbacks.bas tests/aot/selected.bas; do
    b=$(basename "$f" .bas)
    GBASIC_PATH=stdlib ./gbasic --build "$f" -o "/work/out/$b" 2>"/work/out/$b.build"
    # by the path the build was given, as the built program names its files
    (cd /src && GBASIC_PATH=/src/stdlib /src/gbasic "$f" a b >"/work/out/$b.want" 2>&1; echo "status $?" >>"/work/out/$b.want")
done
EOF
if "$engine" run --rm -v "$work:/work:Z" ubuntu:24.04 bash /work/build.sh >"$work/build.out" 2>&1; then
    left=$(awk -F'\t' '$2 == "left out" { n++ } END { print n + 0 }' "$work/out/modules.txt")
    pass "gbasic built from this tree in a fresh ubuntu:24.04 with make LEAN=1 ($left modules left out), and four programs built"
else
    fail "the build container: $(tail -5 "$work/build.out") $(tail -5 "$work/make.log" 2>/dev/null)"
    echo "FAIL tests/run_aot_clean.sh"; exit 1
fi

# the run containers' user is not the build's: let it write its answers
chmod a+rx "$work"
chmod -R a+rwX "$work/out"

echo "--- TIER run ---"
cat >"$work/run.sh" <<'EOF'
cd /work/out
for b in core top callbacks selected; do
    mkdir -p "/tmp/run/$b" && cp "$b" "/tmp/run/$b/" && cd "/tmp/run/$b"
    "./$b" a b >"/work/out/$b.got" 2>&1; echo "status $?" >>"/work/out/$b.got"
    cd /work/out
done
ldd /work/out/core >/work/out/ldd.txt 2>&1
EOF
for image in ubuntu:24.04; do
    "$engine" run --rm --network=none --user 1000:1000 -v "$work:/work:Z" "$image" bash /work/run.sh >"$work/run.out" 2>&1
    for b in core top callbacks selected; do
        if cmp -s "$work/out/$b.want" "$work/out/$b.got" && [ -s "$work/out/$b.got" ]; then
            pass "$image, nothing installed, no network, not root: $b answers as the interpreter did"
        else
            fail "$image: $b: $(diff "$work/out/$b.want" "$work/out/$b.got" | head -6)"
        fi
    done
    libs=$(awk '{print $1}' "$work/out/ldd.txt" | grep -v -E '^(linux-vdso|/lib64/ld-linux)' | sed 's/\.so.*//' | sort -u | tr '\n' ' ')
    case "$libs" in
        "libc libm libpcre2-8 ") pass "a lean built program needs only: $libs" ;;
        *) fail "a lean built program needs: $libs" ;;
    esac
done

echo "--- TIER older ---"
for image in debian:12 ubuntu:22.04; do
    "$engine" run --rm --network=none --user 1000:1000 -v "$work:/work:Z" "$image" bash /work/run.sh >"$work/older.out" 2>&1
    if cmp -s "$work/out/core.want" "$work/out/core.got"; then
        printf '  note %s: a program built on ubuntu:24.04 runs\n' "$image"
    else
        printf '  note %s: a program built on ubuntu:24.04 does not run: %s\n' "$image" "$(head -2 "$work/out/core.got" | tr '\n' ' ')"
    fi
done

[ "$status" = 0 ] && echo "PASS tests/run_aot_clean.sh" || echo "FAIL tests/run_aot_clean.sh"
exit $status
