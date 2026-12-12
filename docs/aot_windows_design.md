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

**Revised 2026-12-10: MSYS2's CLANG64, the same toolchain with its libraries
built, for the reason §7 gives.**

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
2. ~~llvm-mingw~~ **MSYS2's CLANG64** (revised 2026-12-10, §7), x86_64, UCRT,
   built programs static.
3. gBASIC, its static libraries and `libgbasic.a` built with that same
   toolchain.
4. The compiler found in the build tools' package (§7); `$CC` overrides, as
   on Linux.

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

## 7. CLANG64, measured (2026-12-10)

**Why not llvm-mingw itself.** Its clang uses LLVM's C++ runtime (libc++),
and the Qt gBASIC links on Windows was MSYS2 UCRT64's, built by gcc against
libstdc++: the Qt backend compiled by one cannot link against the other.
MSYS2's **CLANG64** environment is llvm-mingw's toolchain (clang, lld,
libc++, compiler-rt, libunwind, the mingw-w64 runtime, UCRT) with Qt, LLVM,
PCRE2, libxml2, SQLite, OpenSSL and zlib already built by it. Everything a
build tools' package carries from it is under permissive licences (Apache-2.0
with LLVM's exception; the mingw-w64 runtime's), where MSYS2's gcc would be
GPL with an offer of source to carry.

**gBASIC under CLANG64** (the VM, clang 22.1.8, Qt 6.11): builds with no
warning and every module the UCRT64 build has (`--modules` identical). What it
took: libcurl over Schannel built by tools/build-curl-windows.sh into its own
folder; libc++ for the Qt backend (`CXX_RUNTIME`); `CXX` = c++ (make's built-in
is g++); Qt's headers as system headers (clang warned 72 times inside them);
`-lpthread` (gcc links winpthreads of itself, clang does not); two clang
warnings in vendored code silenced at their site. And a defect for every
platform: `--build`'s link lists are compiled into main.o, which nothing rebuilt
when they changed, so built programs kept linking without `-lpthread`
(`.aotlink-stamp` now). Suites passing natively under CLANG64: run_aot (every
tier but valgrind), run_windows_suite, run_process, run_gsql_module.

**Defender.** The clang-built gbasic.exe was quarantined as
`Trojan:Win32/Bearfoos.B!ml` (a machine-learning verdict) while run_gsql_module
had it start a G-SQL owner, which is the program running itself again,
detached; the gcc-built gbasic.exe never has been, over many runs. The test
folder is excluded on the VM (Matthew, 2026-12-10). The ~20 programs run_aot
then built in an unexcluded folder were not flagged. A release gbasic.exe is
signed, which such verdicts weigh; a program a user builds is not, so this
stays a question to measure (§8).

**What one `--build` reads** (clang's -H and lld's --reproduce):

| program | files | bytes |
|---|---|---|
| plain (`libgbasic-noqt.a`) | 38 | 32 MB |
| a window (`libgbasic.a`) | 43 | 50 MB |

The headers are clang's own `stddef.h` family and nothing else (the image's
C includes only stddef.h), so no mingw-w64 header is needed. The link takes
crt2.o, crtbegin.o, crtend.o, compiler-rt's builtins, libunwind, the mingw-w64
runtime (mingw32, mingwex, moldname, msvcrt, m, pthread), Windows' import
libraries (kernel32, user32, advapi32, bcrypt, crypt32, secur32, ws2_32,
iphlpapi, shell32, odbc32), the static libraries (pcre2-8, xml2, sqlite3,
ssl, crypto, z, curl) and the runtime; a window adds libc++, libunwind's and
Qt's import libraries. The tools: clang.exe (160 KB) and ld.lld.exe (5.8 MB),
which need libclang-cpp.dll (61 MB), **libLLVM-22.dll (149 MB)**, libc++.dll,
libffi, zlib, zstd, libxml2 and libiconv.

**And a gap in the package as it is.** gbasic.exe opens LLVM by the absolute
path it was built against (`GBASIC_LLVM_LIB`, MSYS2's bin): on a machine
without MSYS2 the JIT and `--build` have no LLVM. LLVM's DLL belongs in the
build tools' package, and gbasic.exe must find it there.

## 8. The build tools' package (built 2026-12-10; windows_port_status §42)

- **Contents:** bin\ (clang.exe, ld.lld.exe and their DLLs, LLVM's among
  them), lib\ (the files above, laid out as CLANG64's lib\, so clang finds
  its resource directory and the mingw-w64 runtime beside itself as it does
  in /clang64), and gBASIC's runtime (libgbasic.a, libgbasic-noqt.a,
  gbasic-program.res.o). About 260 MB unpacked, to be measured packed.
- **Found by gbasic.exe** through `GetCurrentPackageInfo` with
  `PACKAGE_FILTER_OPTIONAL`, which names an installed optional package's
  folder: the compiler (`build_cc`), the runtime (`build_runtime`) and LLVM
  (`jit_load`) are looked for there after beside gbasic.exe. Missing, `--build`
  says how to get it, as a Linux package says today.
- **Held by:** run_aot from the installed packages (the desktop: installing
  needs one); a built program run on a Windows with neither installed; and
  Defender's verdict on built programs, counted.


## 9. Installed together, too (Matthew, 2026-12-10)

"Options are good but installing together is a convenience worth having, as
well." So each piece stays its own package, and the download offers them
together as well: an **App Installer file** (`.appinstaller`, hosted on the
site) naming gBASIC.gbasic with gBASIC.BuildTools as an optional package
installs both in one step (and keeps them updated), beside the plain package
for someone who only runs programs. **Studio** (after 1.0) is a third
optional package of gBASIC.gbasic, not a package carrying its own gbasic.exe
(two packages would both claim the `gbasic` alias), offered alone and in an
`.appinstaller` with gBASIC (and the build tools); on Linux a `gbasic-studio`
package depending on `gbasic`.

**Built and tested at the desktop 2026-12-12** (windows_port_status §47):
`tools/build-appinstaller.sh` reads every identity from the packages
themselves, and installing from the file brought in both packages in 13
seconds, after which `--build` made a Qt executable from a folder whose name
holds a space.

**THE DIALOG HAS NO OPT-OUT BOX**, and that is the thing to know about this
choice. Windows announces the optional package -- "The following app(s) will
also be installed: gBASIC build tools" -- and installs it; there is no
checkbox. So the `.appinstaller` is the *everything works* front door, 132 MB,
where `--build` works the moment it finishes.

**Ruled 2026-12-12 (Matthew): keep both.** The lean path is therefore the one
that has to be documented, because it is the only way to get 39 MB: install
`gbasic-<version>-x64.msix` **on its own**, which was measured working, and add
`gbasic-build-tools-<version>-x64.msix` later if you ever want `--build` --
which `--build` itself tells you, naming the package. Both orders work.

One cost is still unmeasured and is recorded as an open item in §47.4: the one
removal route tried (`Remove-AppxPackage` on the optional package) took the
main package with it, and the routes Microsoft documents for removing an
optional package -- Settings > Apps, and `RemoveOptionalPackagesAsync` -- have
not been tried. Until one of them works, the 93 MB that the front door
installs is a one-way door.
