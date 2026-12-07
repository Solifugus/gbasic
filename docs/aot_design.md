# Building a program ahead of time: `gbasic --build`

**Status: shipped** (2026-12-05). Rulings by Matthew the same day, after a
prototype ran (§2). The last step before 1.0 is the compiler's fixes and this
(docs/codegen_report.md §3); the JIT it builds on is docs/llvm_backend_design.md.

```sh
gbasic --build app.bas            # writes ./app
gbasic --build app.bas -o bin/app
./app any arguments               # every argument is the program's
```

## 1. What it is

`gbasic --build FILE [-o OUT]` writes one executable holding:

- **the program's text and the text of every library it loads**, and each
  library's data directory: `X/` beside a loaded `X.bas`, whole (`web/` beside
  `web.bas`: Swagger UI). A library finds its data with `here()`, the
  directory of the file a call is written in (§5.1);
- **each function the program can reach, compiled to machine code** at build
  time by the same emitter the JIT uses (src/jit.c);
- **this gbasic's runtime**, `libgbasic.a`, linked in whole.

At start the executable parses its own copy of the text exactly as `gbasic
FILE` would, then runs it; each function's first call takes the machine code
built for it instead of compiling or interpreting it. LLVM is used only while
building: a built program neither links nor loads it, so it starts as the
interpreter does (0.01 s, 31 MB for a one-line program, against 0.04 s and
98 MB under the JIT).

Anything that only exists at run time stays interpreted, through the same
interpreter linked in: G-SQL's SQL operators (gBASIC templates), rules
evaluated as data, text parsed while the program runs. A body the build could
not compile, or one it left out (§4.4), is interpreted too -- never a
different answer, only a slower one.

## 2. Rulings (Matthew, 2026-12-05)

| | |
|---|---|
| Command | `gbasic --build FILE [-o OUT]` |
| Building needs | LLVM (18 or later), and the system's C compiler to link (`$CC`, else `cc`) |
| CPU | the architecture's generic baseline: a program built on one x86-64 runs on any; on riscv64, rv64gc with the lp64d ABI, every distribution's baseline |
| Arguments | every argument is the program's; runtime settings by environment variables (§5) |
| Source | carried, and **it can be read out of the executable** (§7) |
| Platforms in 1.0 | Linux x86-64 and Linux riscv64 (run_aot.sh passed natively on a HiFive P550, 2026-12-06, dd741c22) |
| Licences | `gbasic --licenses` prints what ships with a built program, checked against the built executable (§8) |
| Module trimming | in 1.x; for 1.0 a lean build (`make LEAN=1`) is documented and tested on a clean headless Linux (§6) |
| The gate | fails when a built program would run a body interpreted (`GBASIC_AOT_STRICT`), and exercises the top level, callbacks across libraries, calls chosen at run time, G-SQL and rules from compiled callers |

## 3. How a compiled body finds the interpreter's nodes

The JIT's code points at the interpreter's AST nodes by address: a statement
it hands to `gbrt_stmt`, an expression to `gbrt_eval`, a list inside a
statement. Ahead of time those addresses do not exist yet, so each one becomes
a load from **a table of the body's own**, filled on the body's first call.

A node is named across processes by **where the parse that made it put it**:
the node registry (src/ast.c, include/ast.h) numbers every statement and
expression a parse makes, in the order made, one *segment* a parse. Parsing
the same text makes the same nodes in the same order, so (segment, ordinal,
offset) names the same node in the build and in the built program. A segment
is matched by its text's hash and its count of nodes; a mismatch leaves the
body interpreted (and is an error under `GBASIC_AOT_STRICT`).

The other entries of a table are the runtime's own counters (the current line,
the error generation, the watcher count: `GbLayout`'s pointers) and a body's
held names (`gbrt_slot_names`, recomputed and checked by count).

*Why not walk the tree and number it?* A walker over every node kind is a
second description of the AST to keep in step; numbering at allocation needed
two lines in src/ast.c and covers any node kind, present or future.

## 4. The build

1. Parse FILE and run `--check`'s pass, which loads every library and runs
   nothing (`eval_after_check` hands the loaded program to the build before
   the runtime lets it go). An error there means nothing is built.
2. **Which functions**: every function statement a parse made -- not only
   those registered by then, since a method declared inside a function's `if`
   is declared when reached -- cut to those the program can reach (§4.4).
3. One object of every body (`gb_aot_compile`), for the generic CPU,
   position-independent, at `LLVMCodeGenLevelLess` as the JIT.
4. A C file holding the image (include/gb_aot_image.h's tables, its text
   copied in, so building needs no gBASIC headers): each file's bytes, each
   segment's hash, each body's refs, each `load NAME`'s resolution, and
   `main`, which calls `gb_aot_main`.
5. The C compiler compiles it and links it with the object, `libgbasic.a` and
   the link line this gbasic was built with. No shell: a path is passed as it
   is.

### 4.1 Where `libgbasic.a` is found

As the standard library is: a gbasic still in the tree it was built in uses
that tree's (beside the binary); an installed one `$PREFIX/lib/gbasic/`
beside its `bin/`; then the install path compiled in. `make install` puts it
there. It must be this gbasic's: compiled code calls its runtime by layout.

### 4.2 `load`

A library found by searching (beside the file, `libs/`, `GBASIC_PATH`, the
stdlib) is recorded with where it was found; the built program answers the
same `load` from that record and the copy it carries, so the machine it runs
on need not have the file, or may have another one there. `load x from
"path"` resolves to the same path text and is read from the copy too.

### 4.3 Actors and G-SQL owners

`spawn` starts the executable again as the actor, and G-SQL starts it as a
database's owner. Since every argument is the program's, these re-launches are
told apart by `argv[0]` (`gbasic-internal`), which a program never sees.

### 4.4 Only what the program reaches

A library loaded for one function holds dozens more, and a compiled body is
large (up to 100 KB of machine code), so compiling all of `stats` for one call
took 51 s. The build compiles the main file's functions, then any function
whose name a compiled body's text holds, until none is added: 5 bodies and
1.1 s for that program. A function reached some other way -- a handler named
in a text -- runs interpreted, which costs speed and never an answer, and
`GBASIC_AOT_STRICT=1` makes it an error, so the gate sees it.

## 5. Running a built program

Every argument is the program's (`args`). What gbasic's flags set comes from
the environment:

| variable | as |
|---|---|
| `GBASIC_LINE_BUFFERED=1` | `--line-buffered` |
| `GBASIC_FULL_TRACE=1` | `--full-trace` |
| `GBASIC_JSON_DIAGNOSTICS=1` | `--json-diagnostics` |
| `GBASIC_UI=tui` | `--ui=tui` (already a variable) |
| `GBASIC_AOT_STRICT=1` | end (status 70) rather than interpret a body: for tests |
| `GBASIC_AOT_DEBUG=1` | say each body bound or interpreted, on stderr |

### 5.1 A library's data, and `here()`

A library keeps the files it reads in a directory named after it, beside it
(`rates/` beside `rates.bas`), and finds them with `here()`:
`read(join_path(here(), "rates/table.csv"))`. `here()` is the directory of the
file the call is written in, absolute -- the library's, also when another
library calls its function back -- against the working directory, or in a
built program against the directory its build ran in. The build carries every
loaded library's `X/` whole, keyed by that absolute path, and `read` in a
built program answers from it, comparing the file a path names rather than its
spelling (`./`, `..`, relative or absolute). So a built program needs neither
the library nor its data on disk: tests/run_aot.sh's `here` tier runs the same
fixture interpreted and built from another working directory, then the built
copy again with the library and its data deleted.

`program_file()` in a built program is its executable, since what ships beside
a built program is beside it.

`--profile` has no variable: profiling runs every statement interpreted, so a
built program is profiled as `gbasic --profile FILE`.

## 6. Where a built program runs

- **Linux on the architecture it was built on** (x86-64 for 1.0).
- **A C library (glibc) at least as new as the one its runtime
  (libgbasic.a) was compiled against** -- not the one on the machine running
  `--build`. Measured in containers: a runtime compiled on Ubuntu 24.04 gives
  programs needing glibc 2.38, which Debian 12 and Ubuntu 22.04 refuse; a
  runtime compiled on Ubuntu 22.04, linked by `--build` on 24.04, gives a
  program needing 2.34 that runs on 22.04. That held only once the runtime
  stopped calling libm's `fmod` (include/gb_fmod.h): glibc 2.38 versioned it
  anew, and an unversioned reference takes the LINKING machine's newest.
  So: compile gbasic on the oldest system you ship to.
- **The shared libraries the building gbasic links.** A built program links
  the whole runtime, so it needs every library of every module that gbasic was
  built with, whether the program uses the module or not: built by a full
  gbasic (Qt, PostgreSQL, ODBC, LDAP, curl, OpenSSL, libxml2, SQLite, zlib), a
  two-line program needed 86 shared libraries and was 19 MB. `gbasic
  --modules` lists them.
- **A lean build** is a gbasic made with `make LEAN=1`: every optional module
  left out, so its programs need only the C library, libm and PCRE2 -- which a
  fresh Ubuntu has. Measured (2026-12-05): `ldd` of such a program names
  libc, libm and libpcre2-8, and nothing else. tests/run_aot_clean.sh builds one in a fresh ubuntu:24.04
  (only a C compiler, make, bison, pkg-config, PCRE2's and LLVM's packages
  installed) and runs its programs in a second fresh container with nothing
  installed, no network and no root. `LEAN=1` and not "do not install the
  libraries": installing LLVM installs libxml2's and libxcrypt's headers, and
  the first run of that suite found both built in.
- Trimming the runtime to the modules a program uses is 1.x work: it only
  makes executables smaller, so nothing that runs now stops running.

## 7. The source is in the executable

A built program carries its text and its libraries' text as they are, because
it parses them when it starts. **Anyone with the executable can read them**
(`strings app` shows them). It is not obfuscated, compressed or encrypted, and
a build is not a way to keep source private. The standard libraries it carries
are Apache-2.0 (§8).

## 8. Licences

A built program contains gBASIC's runtime and standard libraries
(Apache-2.0), and, depending on the build, code that is not gBASIC's:

- the Unicode Character Database's data, in `upper`/`lower`/`{caseless}` and
  the terminal's widths (Unicode License v3) -- always;
- OpenSSH's `bcrypt_pbkdf` and Blowfish (ISC, BSD-3-Clause) -- with libcrypto;
- KDE's syntax-highlighting themes (MIT) -- with libxml2;
- the vendored yescrypt (BSD-2-Clause) -- without libxcrypt;
- a release tarball's statically linked libraries (its
  `THIRD-PARTY-NOTICES.txt`).

`gbasic --licenses` prints exactly those this gbasic compiled in, to ship with
a built program. tests/run_aot.sh checks it against a built executable's
symbol table: a third-party library whose code is DEFINED there (compiled in)
must be named, as tools/build-release-tarball.sh checks the tarballs. A
library the program loads from the system at run time is not redistributed
and not listed.

## 9. Tests

- **tests/run_aot.sh** (the gate): fixtures interpreted and built, run under
  `GBASIC_AOT_STRICT=1`, stdout, stderr and status identical -- the top level
  (tests/aot/top.bas), callbacks across two libraries (callbacks.bas),
  targets chosen at run time (selected.bas), the JIT's own fixtures, rules
  (tests/rules_test.bas), an actor, G-SQL blocks; a body left out on purpose
  must end a strict run (the control); a program built from a copy that is
  then deleted; web's Swagger UI served from the executable; every argument
  the program's; `--licenses` against the symbol table; an installed gbasic
  building; valgrind.
- **tests/run_aot_clean.sh** (opt-in, `AOT_CONTAINER_TEST=1`; downloads):
  §6's lean build on clean systems.

## 10. Not yet

- The compiler's fixes are done (docs/codegen_report.md §3a): a built program
  is never measurably slower than the interpreter, up to 3.6x faster on loops.
- Trimming the runtime to the modules used (1.x).
