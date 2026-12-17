# Memory safety: what is checked, where, and what is not

**Status: Shipped.** Every mechanism named here runs today. Written because §50.4 of
`docs/windows_port_status.md` requires it: *"Document precisely what is and is
not checked on each platform."* The aim Matthew set is **comparable confidence
across platforms, not identical tools** — so this page says what each platform's
tools actually establish, and is deliberately explicit about the gaps.

Nothing here is a claim that gBASIC is free of memory defects. It is a statement
of what the gate would catch.

## The three mechanisms, and what each one can see

gBASIC uses three, because they see different things and none subsumes another.

### 1. Valgrind (memcheck) — invalid accesses and leaks, in the interpreter

194 suites carry a valgrind tier through the shared policy in
`tests/valgrind_tier.sh` (`tests/run_valgrind_policy.sh` checks that policy
itself against small C programs with a known leak and a known invalid read, so
the tier cannot pass by doing nothing). It runs the real `gbasic` over real
fixtures, so it covers the interpreter, the modules and the libraries together.

It sees: reads and writes outside an allocation, use after free, uninitialised
values that affect a decision, invalid frees, and memory still reachable or lost
at exit. It also tracks file descriptors (`--track-fds`) in the suites that ask.

It does not see: anything in a code path a fixture never runs, and anything the
compiler has already folded away. It is also slow enough that the regex JIT is
switched off under it (`RUNNING_ON_VALGRIND`), so the JIT's own code is
*not* what valgrind inspects.

### 2. AddressSanitizer and UndefinedBehaviorSanitizer — the C tiers

Five suites compile C directly and run it under sanitizers:
`run_gsql_owner`, `run_gsql_sql`, `run_gsql_store`, `run_gsql_table` and
`run_term`. These are the layers with their own C surface — the storage engine,
the table layer, the owner protocol, the SQL layer and the terminal — where a
model test can drive the code far harder than a gBASIC fixture can.

**The two are not interchangeable, which was measured rather than assumed.** On
win11, 2026-12-16, with each used as the other's control:

| Planted fault | `-fsanitize=address` | `-fsanitize=undefined` | both |
| --- | --- | --- | --- |
| heap buffer overflow | **detected** | not detected | **detected** |
| left shift of 1 by 31 places | not detected | **detected** | **detected** |

So a suite that uses only one of them has a blind spot, and the blind spot is
not small.

### 3. The sustained workload — retention a leak checker cannot see

`tests/run_web_sustained.sh`. A server whose handlers build and drop strings,
arrays, records and request contexts answers 2200 requests while its resident
memory is sampled **from outside the process**, and the growth across the window
must stay under 10%.

This exists because the other two cannot see the defect it looks for: memory
that is *held* rather than leaked is, to an allocator, perfectly in order. Its
negative control is the point — `tests/web_sustained/leak.bas` is the same
server keeping every request, and the same sampling and bound must report it, or
the green result above it means nothing.

## Per platform

| | Linux | Windows | riscv64 (Orange Pi) |
| --- | --- | --- | --- |
| valgrind: invalid access | **yes**, 194 suites | **no** — valgrind does not run there; every such tier skips, saying so | yes |
| valgrind: leaks | **yes** — a release requirement | **no** | yes |
| ASan: invalid access in the C tiers | yes | **yes** — builds, runs, and detects a planted fault | yes |
| UBSan: undefined behaviour in the C tiers | yes | **yes** — builds, runs, and detects a planted fault | yes |
| LeakSanitizer | yes | **no — not supported on Windows at all** | off at `GATE_TIME_SCALE=2`, because its scan at every exit is too slow there (ASan's other checks stay on) |
| sustained workload | **yes** | **yes** | yes |

### What is NOT checked on Windows, stated plainly

- **Leaks are not checked on Windows at all.** Neither valgrind nor
  LeakSanitizer is available, and no other mechanism in the gate looks for a
  leak there. A leak introduced in platform-specific Windows code — anything
  under `#ifdef _WIN32` — would be caught only by the Linux gate if the same
  code path exists there, and not at all if it does not.
- **The interpreter's own invalid accesses are not checked on Windows.** ASan
  covers the five C tiers, which are not the interpreter. `gbasic.exe` itself is
  not built under ASan for the suites.
- A GUI tier's valgrind pass is access-only even on Linux (Qt's own allocations
  are not ours to account for), and the regex JIT is off under valgrind
  everywhere.

This is the honest replacement for §46's earlier and wronger line that "no
memory claim is checked on Windows": invalid accesses **are** checked where the
tier is C, and leaks are not checked there at all.

## Why this is accepted for 1.0

Matthew's criterion is comparable confidence, not identical tooling. The
argument that it is met:

- Nearly all of gBASIC's C is platform-independent, and the Linux gate runs
  valgrind over 194 suites of it, leaks included.
- The platform-specific code is small and concentrated in `src/platform_win32.c`
  and the `#ifdef _WIN32` arms, and the Windows gate exercises those paths for
  behaviour even where it cannot inspect their allocations.
- The three mechanisms cover three distinct failure modes, and each has a
  control proving it would notice.

The gap that remains — leaks in Windows-only code — is documented rather than
closed, and §50.8 lists "Windows leak-detection parity" as acceptable to defer.
