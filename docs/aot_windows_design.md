# `gbasic --build` on Windows

**Status:** Proposal, 2026-12-08. Nothing here is built. Matthew ruled the same
day that `--build` is in the Windows 1.0 release: "on Windows one .exe is what
people expect to be handed". The rule for listing a platform stands: a native
build-and-run test passes there first (docs/aot_design.md §2).

## 1. What a built program is, on Windows

`gbasic --build app.bas -o app.exe` makes **one file that runs on any Windows
10 or 11 with nothing installed**: no gBASIC, no DLL beside it, no installer.
It is linked statically (the C runtime included, UCRT being part of Windows
10 and later), as 0.7.0's `gbasic.exe` already is. What it needs on the
machine that RUNS it is Windows; what it needs on the machine that BUILDS it
is §3, all of it inside gBASIC's own installer.

## 2. What already ports

`--build` (src/main.c, src/aot.c, docs/aot_design.md) is three steps, none of
them tied to ELF:

1. LLVM emits ONE object holding every body reached by name
   (`gb_aot_compile`, src/jit.c) for the target LLVM's default triple. Object
   emission only: **`--build` never runs ORC**, so the JIT's Windows
   questions (registering unwind tables for code made in memory) are not
   `--build`'s. On an LLVM built for `x86_64-w64-windows-gnu` the object is
   COFF with the right unwind tables, which the linker handles.
2. A small C file, the program's image (source text, segments, bodies,
   resolutions), compiled with `cc -O1 -c`.
3. `cc -o OUT image.o bodies.o libgbasic.a` plus `GBASIC_AOT_LDLIBS`.

What is POSIX in it:

| where | what | Windows |
|---|---|---|
| `build_run` (main.c) | `fork` + `execvp` + `waitpid` to run the compiler | `_spawnvp(_P_WAIT, ...)` (or `CreateProcessW`), which MSYS2's and llvm-mingw's CRT both have |
| `jit_load` (jit.c) | `dlopen(GBASIC_LLVM_LIB)`, `dlsym` | `LoadLibraryW` and `GetProcAddress` behind the same two names |
| `build_cc` | `$CC`, else `cc` | the bundled clang's path, found beside `gbasic.exe` (§3); `$CC` still wins |
| `GBASIC_AOT_LDLIBS` | `-lm -lpcre2-8 ...` from the Makefile | Windows' list: `-static`, PCRE2 and the modules' static libraries, `-lws2_32 -lbcrypt -lcrypt32 ...`, as the static `gbasic.exe` link already names them |
| `--actor` | a built program re-executes itself for `spawn` | already the Windows actor path's shape (windows_port_status §22): it spawns its own executable |

## 3. What the installer carries: llvm-mingw

Windows has no system C compiler, so gBASIC brings the build tools, from
**llvm-mingw** (Martin Storsjö's distribution: clang, lld and the mingw-w64
headers and runtime libraries, under Apache-2.0 with LLVM's exception, the
mingw-w64 runtime's permissive licences). Taken for x86_64 only:

- `clang` (the C compiler and the link driver), `ld.lld`;
- the mingw-w64 headers and the x86_64 UCRT runtime libraries;
- LLVM's C library as a DLL, which `jit_load` opens.

**gBASIC itself is built with the same llvm-mingw**, so `libgbasic.a`, the
image's object and the bodies' object come from one toolchain and one C
runtime; mixing MSYS2's gcc-built archive with clang's link is the
mismatch to avoid (it is what failed on riscv64 on 2026-12-06: two ABIs,
refused by the linker). The static libraries the runtime links (PCRE2,
libxml2, zlib, SQLite, libcurl over Schannel, OpenSSL's libcrypto) are built
with it too, as tools/build-curl-windows.sh does for curl today.

**Size:** to be measured. llvm-mingw's x86_64 subset is in the low hundreds of
megabytes unpacked; LLVM's DLL alone is around 100 MB. That is the
cost Matthew weighed when he ruled.

## 4. Decided here

1. Object emission only; no ORC on Windows for `--build`.
2. llvm-mingw, x86_64, UCRT, built programs static.
3. gBASIC, its static libraries and `libgbasic.a` built with that same
   toolchain.
4. The compiler found beside `gbasic.exe`; `$CC` overrides, as on Linux.

## 5. For Matthew

**Where the build tools go** (a distribution choice, so his):
(a) in the one MSIX, so `--build` works after any install (the installer is
then a few hundred MB); or (b) an MSIX *optional package*, "gBASIC build
tools", installed beside the main one, with `--build` saying how to get it
when it is missing, as a Linux download says today. Recommendation: (b), so
someone who only runs programs downloads the small installer; with a link in
the main installer's description.

**RULED (b), Matthew, 2026-12-08:** the build tools are an MSIX optional
package beside gBASIC's; `--build` without them says how to get them.

## 6. How it is held

- `run_aot.sh` on Windows, natively, every tier but valgrind: the fixtures
  built strictly and compared with the interpreter byte for byte, carried
  (sources deleted), data, args, licences, installed;
- a built `.exe` copied to a **clean Windows VM with nothing installed** and
  run there (the Windows half of `run_aot_clean.sh`'s claim), its imports
  read with `llvm-objdump -p`: Windows system DLLs only;
- `--licenses` naming llvm-mingw's runtime notices that a built program
  carries (the mingw-w64 CRT startup code is linked into every executable).
