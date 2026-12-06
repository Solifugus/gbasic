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

## 3a. The fixes, done (2026-12-05)

Measured by tools/bench_codegen.sh, which gained a `built` column: each
program `gbasic --build` and run with GBASIC_AOT_STRICT=1 (docs/aot_design.md).

| program | interp s | JIT s | built s | built x |
|---|---|---|---|---|
| accounting | 0.11 | 0.27 | 0.12 | 0.92x (fewer instructions: 1.014x) |
| arrays | 0.70 | 0.57 | 0.55 | **1.27x** |
| calls_value | 0.56 | 0.48 | 0.44 | 1.27x |
| csv | 0.16 | 0.21 | 0.16 | 1.00x |
| fib | 0.58 | 0.35 | 0.30 | **1.93x** |
| for_each | 0.41 | 0.41 | 0.38 | 1.08x |
| frame | 0.24 | 0.29 | 0.23 | 1.04x |
| json | 0.14 | 0.17 | 0.14 | 1.00x |
| loop_sum | 3.15 | 0.87 | 0.88 | **3.58x** |
| money | 0.65 | 0.61 | 0.52 | 1.25x |
| records | 0.41 | 0.43 | 0.39 | 1.05x |
| regex | 0.10 | 0.14 | 0.10 | 1.00x |
| sort | 0.67 | 0.71 | 0.71 | 0.94x (instructions: 0.997x) |
| strings | 0.23 | 0.26 | 0.23 | 1.00x |
| while_count | 1.48 | 0.78 | 0.73 | **2.03x** |

**A built program is never measurably slower than the interpreter**: where
wall time said so (accounting, sort, earlier frame and regex), callgrind's
instruction counts put the two within 0.3%, or the built one ahead. It uses the
interpreter's memory (31-325 MB), not the JIT's (+65 MB).

- **Fix 2, retake only what a statement can assign** (gbrt_stmt_assigns):
  arrays under the JIT 0.79x to 1.00x.
- **Fix 1, element and field writes lowered** (gbrt_assign_element):
  arrays 0.96x to 1.27x built. Its first fixture missed the spill a held
  index needs; tests/jit/held.bas's element_index now catches it.
- **An interpreter fix found measuring**: `call_name_id`, the test in
  eval_call_rest's chain of builtins, was not inlined -- 18% of frame.bas's
  instructions. Forced inline: every mode faster (frame 0.37 to 0.23 s,
  strings 0.34 to 0.24, while_count 2.05 to 1.48 interpreted).
- **Fix 3, compile only hot bodies, measured and NOT kept.** A
  `GBASIC_COMPILE=hot` compiling a function on its 10th, 50th or 500th call
  left accounting at 0.20 s against 0.11 interpreted at every threshold (any
  body compiled pays LLVM's fixed start-up), lost loop_sum's and
  while_count's gains (their loops are in the top level, which runs once), and
  matched the interpreter elsewhere. Compiling without a build cannot be never
  slower; `--build` is. GBASIC_COMPILE stays a switch for the gate's second
  lane and for measuring, undocumented for users.

## 4. Reproducing it

    ./tools/bench_codegen.sh            # REPS=5 for steadier numbers

On a quiet machine only: beside a gate, every number moves.
