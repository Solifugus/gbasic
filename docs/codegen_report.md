# The compiler, measured: increment 3 against the interpreter

Status: **report, 2026-12-01.** Agreed with Matthew on 2026-11-24 as the
basis for deciding when codegen is "looking all good" (his condition for a
release), and on 2026-12-01 as the step before the widgets, the
compatibility sweep and, last, ahead-of-time compiling (1.0).

## 1. How it was measured

`tools/bench_codegen.sh` runs every program in `bench/codegen/` interpreted
(`GBASIC_COMPILE=0`) and compiled (`GBASIC_COMPILE=all`), best of three by
wall time, with peak memory, and holds the two outputs equal (all equal).
Fifteen programs: kernels a compiler should win on (a counted loop, a while
loop, recursion, calls through a value, `for each`, arrays, records,
strings, money) and workloads like real ones, where the time is in the
runtime's own C (sorting, JSON, CSV, regex, a frame summarized by group,
3000 postings through `stdlib/accounting.bas`). One machine (matpad, x86-64,
LLVM 18, O1 as ruled 2026-11-24), quiet, 2026-12-01.

## 2. What it found

| program | interpreted s | compiled s | speedup | interpreted MB | compiled MB |
|---|---|---|---|---|---|
| loop_sum | 3.54 | 0.99 | **3.58x** | 31 | 97 |
| while_count | 2.34 | 1.37 | **1.71x** | 30 | 98 |
| fib | 0.64 | 0.41 | **1.56x** | 31 | 98 |
| calls_value | 0.61 | 0.54 | 1.13x | 31 | 97 |
| for_each | 0.68 | 0.65 | 1.05x | 65 | 131 |
| money | 0.86 | 0.86 | 1.00x | 31 | 97 |
| sort | 0.94 | 0.99 | 0.95x | 183 | 248 |
| records | 0.55 | 0.59 | 0.93x | 325 | 390 |
| frame | 0.45 | 0.50 | 0.90x | 65 | 132 |
| strings | 0.38 | 0.44 | 0.86x | 109 | 170 |
| csv | 0.23 | 0.28 | 0.82x | 44 | 110 |
| json | 0.17 | 0.21 | 0.81x | 134 | 199 |
| regex | 0.17 | 0.21 | 0.81x | 31 | 98 |
| arrays | 0.86 | 1.09 | 0.79x | 66 | 131 |
| accounting | 0.13 | 0.28 | 0.46x | 39 | 107 |

**The program's own arithmetic in a loop is 1.6 to 3.6 times faster.** That
is what increment 3 set out to do: numbers held in slots, exact integers
added and compared inline, calls lowered.

**Ten of the fifteen are slower compiled**, and three causes account for it:

1. **A fixed cost every process pays: about 30 ms and 67 MB**, LLVM mapped and
   started (a program with one function: 0.01 s and 32 MB interpreted, 0.04 s
   and 99 MB compiled).
2. **Compile time, about 10 ms a function body at O1**, paid on its first
   call. A short program through a library pays it for every function it
   touches: accounting compiles 13 bodies, 0.15 s of its 0.28.
3. **Statements not lowered cost more compiled than interpreted.** An indexed
   write (`xs[i] = ...`) and a field write (`r.qty = ...`) run interpreted
   from compiled code, and after every interpreted statement each held
   number is taken back from its variable, since that statement might have
   assigned it. That is why `arrays` and `records` stay slower with the
   compile time taken out.

Where the time is in C already (sort, JSON, CSV, regex, frames, strings,
money), the compiler has nothing to win: the gBASIC around the builtin is
a small part of the run.

## 3. What it means

**Codegen is not "all good" yet, in the sense that matters for a release:**
a program should never run slower compiled than interpreted. Three changes
would get there, and they belong with ahead-of-time compiling, which comes
last:

- **Ahead-of-time compiling removes causes 1 and 2** for a built program:
  LLVM is not in the executable, and the bodies were compiled at build
  time. Such a program starts as the interpreter does and keeps the
  loop gains.
- **Lower indexed and field writes** (`xs[i] = e`, `r.f = e`), the next
  statements after those already lowered, and **take back only the held
  numbers an interpreted statement can assign** (its own targets, read from
  the statement), not all of them. Together these address cause 3.
- **For the compiled mode without a build** (`GBASIC_COMPILE=all`, the gate's
  second lane), compile a body only once it is hot -- after some number of
  calls or loop passes -- so a short program never pays for compiling what
  it runs once. Measured alongside, since the gate's second lane exists to
  compile everything.

**Ruled (Matthew, 2026-12-01):** the last step before 1.0 does the compiler
fixes above first, then full ahead-of-time compiling; the widgets and the
compatibility sweep still come before both.

## 4. Reproducing it

    ./tools/bench_codegen.sh            # REPS=5 for steadier numbers

On a quiet machine only: beside a gate, every number moves.
