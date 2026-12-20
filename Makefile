CC := cc
# OPTIMISED BY DEFAULT, since 0.12.0. Until then nothing set a level, so the tree
# and every release tarball were built -O0. Measured 2026-11-17, -O2 against
# -O0 on six workloads, output identical: G-SQL insert and query 2.18x, a
# recursive function 1.93x, an arithmetic loop 1.50x, records 1.45x, JSON 1.39x,
# strings 1.32x. `make OPT=-O0` for a debugger that follows every line; -g is
# kept either way. OPT is in .buildswitch-stamp's signature, so changing it
# rebuilds every object.
OPT ?= -O2
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Iinclude -g $(OPT)

# Install layout. Override PREFIX to install elsewhere, e.g. `make install PREFIX=$HOME/.local`.
PREFIX ?= /usr/local
BINDIR := $(PREFIX)/bin
DATADIR := $(PREFIX)/share/gbasic
STDLIBDIR := $(DATADIR)/stdlib
# Apache-2.0 requires the licence to travel with the work, so an install that
# drops it is not a compliant distribution.
DOCDIR := $(PREFIX)/share/doc/gbasic
# Baked-in fallback the loader searches when GBASIC_PATH does not resolve a library,
# so an installed `gbasic` finds its stdlib without any environment setup.
CFLAGS += -DGBASIC_DEFAULT_STDLIB='"$(STDLIBDIR)"'
# WHERE A HIGHLIGHTING DEFINITION COMES FROM, the same arrangement one line up
# and for the same reason. KSyntaxHighlighting searches `<dir>/syntax/*.xml`, so
# what is baked in is the PARENT of a `syntax` directory -- and it is baked in
# rather than looked for because MEASURED 2026-10-18 the alternative is the
# worst kind of green: this machine answers `gBASIC` with no path set at all,
# from a copy hand-installed into ~/.local/share/org.kde.syntax-highlighting in
# June, while a FRESH machine answers nothing -- and an absent definition still
# applies the theme's normal-text format to every line, so the editor looks
# perfectly ordinary and is not highlighting anything.
SYNTAXDIR := $(DATADIR)/syntax-highlighting
CFLAGS += -DGBASIC_DEFAULT_SYNTAX='"$(SYNTAXDIR)"'
# THE TREE THIS BINARY WAS BUILT IN. A binary still in that directory (./gbasic
# at the repo root) loads that tree's stdlib before an installed one, which may
# be older: a source-tree binary run without GBASIC_PATH silently mixed a new
# interpreter with an old web.bas, and a TLS security fix half in each did not
# take (Matthew's ruling 2026-11-07, "prefer its own"). Copied anywhere else --
# `make install`, a release -- the binary is not in this directory, so it never
# applies there.
SOURCEDIR := $(CURDIR)
CFLAGS += -DGBASIC_SOURCE_DIR='"$(SOURCEDIR)"'

# Because that path is COMPILED IN, changing PREFIX has to invalidate the objects
# that carry it -- and make cannot see a changed -D on its own. Without this, the
# sequence the comment above actually recommends is silently broken:
#
#     make                              # bakes /usr/local/share/gbasic/stdlib
#     make install PREFIX=$HOME/.local  # installs there, binary still looks in /usr/local
#
# make sees `gbasic` already built and up to date, so it installs the OLD binary
# under the new prefix. Nothing errors; `load frame` just fails later, or worse
# silently resolves against a different gBASIC's stdlib in /usr/local. The stamp
# records the STDLIBDIR each object was built with; only main.o and eval.o read
# the macro, so only they rebuild when it changes. The rule itself lives further
# down, below `all` -- a target defined up here would become the DEFAULT GOAL and
# a bare `make` would build nothing but the stamp.
LIBPQ_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libpq && printf 1 || printf 0)
LIBPQ_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags libpq 2>/dev/null)
LIBPQ_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs libpq 2>/dev/null)
SQLITE3_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists sqlite3 && printf 1 || printf 0)
SQLITE3_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags sqlite3 2>/dev/null)
SQLITE3_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs sqlite3 2>/dev/null)
ODBC_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists odbc && printf 1 || printf 0)
ODBC_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags odbc 2>/dev/null)
ODBC_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs odbc 2>/dev/null)
LDAP_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists ldap && printf 1 || printf 0)
LDAP_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags ldap 2>/dev/null)
LDAP_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs ldap lber 2>/dev/null)
LIBCURL_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libcurl && printf 1 || printf 0)
LIBCURL_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags libcurl 2>/dev/null)
LIBCURL_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs libcurl 2>/dev/null)
LIBXCRYPT_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libxcrypt && printf 1 || printf 0)
LIBXCRYPT_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags libxcrypt 2>/dev/null)
LIBXCRYPT_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs libxcrypt 2>/dev/null)

LIBCRYPTO_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libcrypto && printf 1 || printf 0)
LIBCRYPTO_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags libcrypto 2>/dev/null)
LIBCRYPTO_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs libcrypto 2>/dev/null)
# libssl (TLS for the webserver, PLAT-WEB-3) is detected separately from
# libcrypto: the crypto builtins need only -lcrypto, and a machine can carry
# one without the other. Compiled out, webserver.listen with a tls: option
# raises the usual clean "not available in this build" error.
LIBSSL_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libssl && printf 1 || printf 0)
LIBSSL_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags libssl 2>/dev/null)
# libcrypto too: net's TLS reads certificates (X509_digest, ASN1_TIME_to_tm)
# with libcrypto's own calls, and libssl's .pc names only -lssl, so a build
# with LIBCRYPTO_AVAILABLE=0 failed to link (run_platform.sh).
LIBSSL_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs libssl libcrypto 2>/dev/null)

LIBXML2_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libxml-2.0 && printf 1 || printf 0)
LIBXML2_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags libxml-2.0 2>/dev/null)
LIBXML2_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs libxml-2.0 2>/dev/null)

# zlib, for the xlsx module's ZIP container (docs/xlsx_design.md §13.B). An
# .xlsx is a ZIP of XML parts; zlib supplies inflate/deflate and the container
# itself -- central directory, local headers, CRCs -- is ours. Chosen over
# libzip/minizip because zlib is effectively universal and those are not
# installed on the development or RISC-V targets, so requiring them would gate
# every build and test behind a dependency install.
ZLIB_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists zlib && printf 1 || printf 0)
ZLIB_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags zlib 2>/dev/null)
ZLIB_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs zlib 2>/dev/null)


# QT 6 (the `qt` module, docs/qt_gui_design.md). TWO THINGS MUST BE PRESENT and
# the second is easy to forget: the LIBRARIES, and `moc`. Qt's signal/slot
# syntax is not C++ -- a QObject subclass needs a generated translation unit --
# and Qt6 can be installed WITHOUT its tools, which run_ksyntax.sh already
# learned the direct way. So detection asks for both, and a machine with the
# libraries and no moc builds without Qt rather than failing to compile.
#
# AND THIS IS THE FIRST C++ IN THE TREE. Every other optional module is a `.c`
# file `#include`d into src/eval.c; this one cannot be, so it is a separate
# object behind the C seam in include/qt_backend.h. -lstdc++ joins the link
# only when Qt is in, so a build without it links exactly what it did before.
#
# NOT STATICALLY LINKABLE, unlike libxml2, sqlite and zlib: Qt is LGPL-3, and
# what follows from LGPL-3 is that the toolkit must be dynamically linked
# unless the relink obligation is met (docs/qt_gui_design.md §0). A gBASIC GUI
# application therefore depends on an installed Qt -- acceptable for a desktop
# application, since a desktop has a toolkit, and a genuine divergence from the
# direction the Linux releases took.
QT_LIBEXEC := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --variable=libexecdir Qt6Core 2>/dev/null)
QT_MOC := $(firstword $(wildcard $(QT_LIBEXEC)/moc $(QT_LIBEXEC)/moc.exe) $(shell command -v moc 2>/dev/null))
QT_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists Qt6Widgets && printf 1 || printf 0)
ifeq ($(QT_MOC),)
QT_AVAILABLE := 0
endif
QT_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags Qt6Widgets 2>/dev/null)
QT_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs Qt6Widgets 2>/dev/null)
CXX ?= c++
# THE C++ RUNTIME the Qt backend links: GNU's, except on Windows under MSYS2's
# CLANG64, whose clang, Qt and every C++ library use LLVM's libc++ (the
# toolchain the build tools' package carries, docs/aot_windows_design.md §3);
# a gcc-only flag joins GNU's on Windows (below)
CXX_RUNTIME := -lstdc++
ifeq ($(MSYSTEM),CLANG64)
CXX_RUNTIME := -lc++
# make's built-in CXX is g++, which CLANG64 has none of (`CXX ?=` above
# cannot replace a built-in default)
ifeq ($(origin CXX),default)
CXX := c++
endif
endif
QT_CXXFLAGS := -std=c++17 -fPIC -Wall -Wextra -Iinclude -Isrc/modules -g $(OPT)


# WINDOWS: NO OPTIONAL MODULE IS AUTO-DETECTED. An MSYS2 install carries
# libcurl, OpenSSL, libxml2, sqlite3 and zlib as other packages' dependencies,
# so detection finds them -- and the build then fails to LINK, because the
# Windows binary is static (gbasic.exe must need nothing beside it) and what
# pkg-config describes is the DLL form. Each module arrives deliberately, as its
# milestone does (docs/windows_port_plan.md §6: M2 ODBC, M3 xlsx, M4 sqlite,
# M5 libcurl), with its static link worked out and measured. A command-line
# override (make LIBXML2_AVAILABLE=1) still wins over these, as it does on Linux.
ifeq ($(OS),Windows_NT)
# PostgreSQL and LDAP: OFF HERE, AND NOT BECAUSE THE PACKAGES ARE MISSING.
# §50.3 rules both into the 1.0 build -- PostgreSQL a release requirement, LDAP
# strongly desired -- and MSYS2 ships both: measured on win11 2026-12-16,
# `pkg-config --exists libpq` and `ldap` are true, giving -lpq and
# -lldap -llber, with headers, import libraries and DLLs all in place. Turning
# them on compiles (once src/modules/ldap.c was ported, which it had never
# been) and then FAILS TO LINK:
#
#   ld.lld: error: duplicate symbol: pthread_getspecific   (and five more)
#
# because of where they land. The Windows link puts everything before
# `-Wl,-Bdynamic` in a STATIC region on purpose, so gbasic.exe needs nothing
# beside it but Qt -- itself a release criterion ("clean installation and
# independent runtime deployment"). MSYS2 ships libpq and OpenLDAP as DLLs
# ONLY, so linking them there pulls the dynamic winpthread in beside the static
# one this file already asks for (WIN_PTHREAD, below, for clang's undefined
# pthread_create). Of every library on the link line only libwinpthread defines
# those symbols -- not libldap, liblber, libsasl2, libpq or libcurl, each
# checked with llvm-nm -- so the collision is the static/dynamic boundary and
# not OpenLDAP's own dependencies.
#
# That looked like a conflict between two of the ruled criteria, and the cost of
# each side was measured and put to Matthew (14.05 MB, corrected to 7.63 once
# the question was asked of the PACKAGE rather than of gbasic.exe's import
# table). It is not a conflict: §50.3's own constraint -- a standalone
# application carries only the dependencies it really needs -- rules the
# dynamic link out, because the link that would carry libpq is the one every
# built program uses. The answer is to link NEITHER of them.
# RESOLVED 2026-12-16 (§50.3's own constraint decides it): pg is ON and libpq
# is OPENED, NOT LINKED -- LIBPQ_LIBS is deliberately EMPTY, so the link line
# is untouched, `gbasic.exe` needs no DLL beside it that it did not already
# need, and every program `--build` makes stays the standalone .exe it is
# today. src/pq_dynamic.h holds the table and says why at length. The headers
# are still wanted, hence the cflags.
LIBPQ_AVAILABLE := 1
LIBPQ_CFLAGS := $(shell pkg-config --cflags libpq 2>/dev/null)
LIBPQ_LIBS :=
# LDAP by that same route, and LDAP_LIBS is empty for the same reason. Its 18
# functions are in src/ldap_dynamic.h, each verified against OpenLDAP's own
# ldap.h and lber.h; `ber_*` come from a second DLL, which that header handles.
LDAP_AVAILABLE := 1
LDAP_CFLAGS := $(shell pkg-config --cflags ldap 2>/dev/null)
LDAP_LIBS :=
# M4: sqlite, STATICALLY. One library and zlib (its pkg-config Libs.private),
# and its header declares no dllimport, so no _STATIC define is needed the way
# libxml2's is. Unlocks dbframe, edgar and screener.
SQLITE3_AVAILABLE := 1
SQLITE3_CFLAGS :=
SQLITE3_LIBS := -lsqlite3 -lz
# ODBC IS ON, and is the one exception: its driver manager is odbc32.dll,
# which ships WITH Windows, so linking it costs the download nothing and needs
# nothing installed (milestone M2, docs/windows_port_plan.md §4). The drivers
# themselves are the operator's, exactly as on Linux.
ODBC_AVAILABLE := 1
ODBC_CFLAGS :=
ODBC_LIBS := -lodbc32
# M5: libcurl, STATICALLY, over SCHANNEL -- Windows' own TLS, which trusts the
# Windows certificate store and needs no OpenSSL. Built by
# tools/build-curl-windows.sh (pinned version and SHA-256) into
# ~/gbasic-deps/curl-schannel, and switched on exactly when that library
# exists, so a machine that has not built it still builds a gbasic.exe -- with
# webclient/http/smtp refusing cleanly, the HAVE_* contract. Its dependencies
# are zlib and Windows' own libraries: no LGPL (§19 of the status doc).
# BOTH HOMES, BECAUSE $HOME DEPENDS ON WHICH SHELL STARTED THE BUILD
# (2026-12-19, and it cost a signed release package). An interactive MSYS2
# shell gets HOME=/home/<user> from the passwd database (`db_home: cygwin` in
# /etc/nsswitch.conf), while a shell Windows OpenSSH starts inherits
# HOME=C:\Users\<user>. The library sits under one of them, so a build from the
# Start-menu shell compiled libcurl OUT -- webclient, http and smtp all "left
# out" -- while the same tree built over ssh had them. Nothing said so: the
# switch is detection, not a request, so a missing library is a quiet
# omission by design. Searched as a LIST, the same shape as KSYNTAX_PREFIXES
# below, and CURL_WIN_PREFIX in the environment still overrides the search.
CURL_WIN_NAME := curl-schannel$(if $(filter CLANG64,$(MSYSTEM)),-clang64)
CURL_WIN_HOMES := $(HOME) $(shell cygpath -u "$$USERPROFILE" 2>/dev/null)
CURL_WIN_FOUND := $(patsubst %/lib/libcurl.a,%,$(firstword \
    $(wildcard $(foreach h,$(CURL_WIN_HOMES),$(h)/gbasic-deps/$(CURL_WIN_NAME)/lib/libcurl.a))))
CURL_WIN_PREFIX ?= $(if $(CURL_WIN_FOUND),$(shell cygpath -m "$(CURL_WIN_FOUND)" 2>/dev/null))
ifneq ($(wildcard $(CURL_WIN_PREFIX)/lib/libcurl.a),)
LIBCURL_AVAILABLE := 1
LIBCURL_CFLAGS := -I$(CURL_WIN_PREFIX)/include -DCURL_STATICLIB
LIBCURL_LIBS := $(CURL_WIN_PREFIX)/lib/libcurl.a -lsecur32 -lbcrypt -ladvapi32 -lcrypt32 -lz -lws2_32 -liphlpapi
else
LIBCURL_AVAILABLE := 0
endif
LIBXCRYPT_AVAILABLE := 0
YESCRYPT_VENDORED := 1
# Crypto builtins over OpenSSL's libcrypto, STATICALLY -- the same code the
# Linux build runs, Apache-2.0. MSYS2's openssl package carries the archive, so
# nothing is downloaded. It is the largest single cost in the binary (measured
# stripped 4.5 -> 9.3 MB, OpenSSL 3 linking its provider layer for the thirteen
# builtins used); Windows' own CNG was the alternative and lacks Ed25519 and
# scrypt outright (status doc §21).
LIBCRYPTO_AVAILABLE := 1
LIBCRYPTO_CFLAGS :=
LIBCRYPTO_LIBS := -lcrypto -lws2_32 -lcrypt32 -luser32 -ladvapi32 -lbcrypt
# libssl, STATICALLY, from the same MSYS2 openssl package: TLS for the
# webserver and for net (status doc §33). It was off while Windows had no
# listener to put it on. Same licence as libcrypto (Apache-2.0); the notices
# already name OpenSSL. curl stays on SCHANNEL, so the client side still
# trusts the Windows certificate store.
LIBSSL_AVAILABLE := 1
LIBSSL_CFLAGS :=
LIBSSL_LIBS := -lssl -lcrypto -lws2_32 -lcrypt32 -luser32 -ladvapi32 -lbcrypt
# M3: zlib + libxml2, STATICALLY, for xml and xlsx -- the headline Windows
# feature (docs/windows_port_plan.md §4: the Linux tarballs omit xlsx because
# libxml2's soname varies across distributions, a problem a static Windows
# build does not have). THAT PARENTHESIS IS HALF TRUE AND §4 IS CORRECTED:
# the soname does vary, and NOTHING ABOUT STATIC LINKING IS WINDOWS-SPECIFIC --
# measured 2026-10-11, a static LINUX build ships xml and xlsx at a DT_NEEDED
# of libc and libm for about 700 KB, and the Linux exclusion was reasoned from
# DYNAMIC linking and never re-asked. See docs/dependency_linking_design.md.
# The Windows flags below are unaffected; only the claim to exclusivity is. LIBXML_STATIC is not optional: without it libxml2's
# headers declare every function __declspec(dllimport) and the static archive
# cannot satisfy them. The dependency list is pkg-config --static's LESS
# -liconv: libiconv is LGPL, and the three functions libxml2 takes from it are
# supplied by src/platform_win32.c over the Windows code pages instead, so no
# LGPL code is linked into gbasic.exe (tests/windows/xml_encodings.bas).
LIBXML2_AVAILABLE := 1
LIBXML2_CFLAGS := $(shell pkg-config --cflags libxml-2.0 2>/dev/null) -DLIBXML_STATIC
LIBXML2_LIBS := -lxml2 -lbcrypt -lz
ZLIB_AVAILABLE := 1
ZLIB_CFLAGS :=
ZLIB_LIBS := -lz
# Qt on Windows is a milestone of its own, and QSocketNotifier there works on
# SOCKETS ONLY -- so direction A needs QWinEventNotifier for any source that is
# not one (docs/qt_gui_design.md §5.1 names it rather than leaving it to be
# discovered during the port).
#
# WINDOWS_QT=1 IN THE ENVIRONMENT keeps what detection found (MSYS2's
# mingw-w64-ucrt-x86_64-qt6-base), linked as the Windows link block below
# describes. An ENVIRONMENT switch rather than only `make QT_AVAILABLE=1`
# because every Qt suite runs `make` itself, and a plain one silently rebuilt
# gbasic.exe without Qt, so every suite then skipped (measured, 2026-11-14).
ifneq ($(WINDOWS_QT),1)
QT_AVAILABLE := 0
endif
endif

# `make LEAN=1`: every optional library left out, whatever this machine has
# installed -- the gbasic whose built programs need only the C library, libm
# and PCRE2 (docs/aot_design.md §6; tests/run_aot_clean.sh). Installing LLVM
# installs libxml2's and libxcrypt's headers with it, so a build that leaves
# modules out by not having them is not lean on such a machine. LLVM stays: it
# is what `--build` compiles with, and a built program does not link it.
ifeq ($(LEAN),1)
LIBPQ_AVAILABLE := 0
SQLITE3_AVAILABLE := 0
ODBC_AVAILABLE := 0
LDAP_AVAILABLE := 0
LIBCURL_AVAILABLE := 0
LIBXCRYPT_AVAILABLE := 0
LIBCRYPTO_AVAILABLE := 0
LIBSSL_AVAILABLE := 0
LIBXML2_AVAILABLE := 0
ZLIB_AVAILABLE := 0
QT_AVAILABLE := 0
endif

LDLIBS += -lm

# PCRE2 IS REQUIRED, like bison: regex is core (docs/regex_pcre2_design.md), so
# there is no switch and no compiled-out error. pkg-config when it answers, and
# the library's plain name when it does not -- a build with no pkg-config at all
# still finds a system libpcre2-8. Windows links it statically (below).
PCRE2_CFLAGS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --cflags libpcre2-8 2>/dev/null)
PCRE2_LIBS := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --libs libpcre2-8 2>/dev/null)
ifeq ($(strip $(PCRE2_LIBS)),)
PCRE2_LIBS := -lpcre2-8
endif
CFLAGS += $(PCRE2_CFLAGS)
LDLIBS += $(PCRE2_LIBS)

ifeq ($(LIBPQ_AVAILABLE),1)
CFLAGS += -DHAVE_LIBPQ=1 $(LIBPQ_CFLAGS)
LDLIBS += $(LIBPQ_LIBS)
else
CFLAGS += -DHAVE_LIBPQ=0
endif

ifeq ($(SQLITE3_AVAILABLE),1)
CFLAGS += -DHAVE_SQLITE3=1 $(SQLITE3_CFLAGS)
LDLIBS += $(SQLITE3_LIBS)
else
CFLAGS += -DHAVE_SQLITE3=0
endif

# ODBC reaches the databases that have no free, packaged C client -- SQL
# Server, Oracle, DB2 -- through the driver the OPERATOR installs, so gBASIC
# never has to ship a proprietary library. One module instead of four.
ifeq ($(ODBC_AVAILABLE),1)
CFLAGS += -DHAVE_ODBC=1 $(ODBC_CFLAGS)
LDLIBS += $(ODBC_LIBS)
else
CFLAGS += -DHAVE_ODBC=0
endif

ifeq ($(LDAP_AVAILABLE),1)
CFLAGS += -DHAVE_LDAP=1 $(LDAP_CFLAGS)
LDLIBS += $(LDAP_LIBS)
else
CFLAGS += -DHAVE_LDAP=0
endif

ifeq ($(LIBCURL_AVAILABLE),1)
CFLAGS += -DHAVE_LIBCURL=1 $(LIBCURL_CFLAGS)
LDLIBS += $(LIBCURL_LIBS)
else
CFLAGS += -DHAVE_LIBCURL=0
endif

ifeq ($(LIBXCRYPT_AVAILABLE),1)
CFLAGS += -DHAVE_LIBXCRYPT=1 $(LIBXCRYPT_CFLAGS)
LDLIBS += $(LIBXCRYPT_LIBS)
else
CFLAGS += -DHAVE_LIBXCRYPT=0
endif

# password_hash WITHOUT libxcrypt: the vendored yescrypt (third_party/yescrypt,
# BSD-2), which produces and verifies the same `$y$` hashes libxcrypt does.
# Only where libxcrypt is absent -- so `make YESCRYPT_VENDORED=1
# LIBXCRYPT_AVAILABLE=0` is how the two are compared, and that is also exactly
# how BOTH RELEASE TIERS ARE NOW BUILT (2026-10-11).
#
# IT WAS WINDOWS-ONLY FOR EIGHT DAYS AND NOBODY ASKED WHETHER LINUX WANTED IT.
# The Windows block set it because libxcrypt is LGPL and gbasic.exe links no
# LGPL code; the Linux downloads, meanwhile, had `password_hash` in NEITHER
# tier, for an unrelated reason -- libxcrypt's soname is `.so.1` on the Debian
# family and `.so.2` on the RHEL family, so a DT_NEEDED on either one is a
# binary that does not start on the other half of the range. Measured on eight
# base images. Two problems, one answer sitting in the tree already, and
# third_party/yescrypt/README.md said "Linux builds are unchanged" the whole
# time. Same shape as the static-linking correction in
# docs/dependency_linking_design.md, which is what prompted looking.
# Measured cost: +44 KB of stripped binary, and DT_NEEDED does not move.
YESCRYPT_VENDORED ?= 0
YESCRYPT_OBJS :=
ifeq ($(LIBXCRYPT_AVAILABLE)$(YESCRYPT_VENDORED),01)
CFLAGS += -DHAVE_YESCRYPT=1
YESCRYPT_OBJS := third_party/yescrypt/yescrypt-opt.o third_party/yescrypt/yescrypt-common.o \
                 third_party/yescrypt/sha256.o third_party/yescrypt/insecure_memzero.o
else
CFLAGS += -DHAVE_YESCRYPT=0
endif

ifeq ($(LIBSSL_AVAILABLE),1)
CFLAGS += -DHAVE_LIBSSL=1 $(LIBSSL_CFLAGS)
LDLIBS += $(LIBSSL_LIBS)
else
CFLAGS += -DHAVE_LIBSSL=0
endif
ifeq ($(LIBCRYPTO_AVAILABLE),1)
CFLAGS += -DHAVE_LIBCRYPTO=1 $(LIBCRYPTO_CFLAGS)
LDLIBS += $(LIBCRYPTO_LIBS)
else
CFLAGS += -DHAVE_LIBCRYPTO=0
endif

ifeq ($(LIBXML2_AVAILABLE),1)
CFLAGS += -DHAVE_LIBXML2=1 $(LIBXML2_CFLAGS)
LDLIBS += $(LIBXML2_LIBS)
else
CFLAGS += -DHAVE_LIBXML2=0
endif

ifeq ($(ZLIB_AVAILABLE),1)
CFLAGS += -DHAVE_ZLIB=1 $(ZLIB_CFLAGS)
LDLIBS += $(ZLIB_LIBS)
else
CFLAGS += -DHAVE_ZLIB=0
endif



# KSYNTAXHIGHLIGHTING -- the `source` widget's highlighter (docs/qt_gui_design.md
# §0.14). DETECTED BY HEADER AND LIBRARY RATHER THAN pkg-config, which is not a
# shortcut: KDE Frameworks ship CMake config files and NO .pc at all, measured --
# `pkg-config --exists KF6SyntaxHighlighting` is false on a machine where the
# library is installed and working, so asking pkg-config would compile the
# feature out wherever it is present.
#
# IT RIDES QT'S SWITCH. The highlighter is only reachable through a widget, so a
# build without Qt has nothing to attach one to; and unlike Qt itself it is MIT,
# so it could be linked statically -- not done here, because it is a 2 MB .so
# whose only consumer is a build that already depends on a dynamically linked Qt.
# The prefix list, not just /usr: on MSYS2 the headers are under the
# environment's own prefix (/clang64/include/KF6/KSyntaxHighlighting, measured
# on win11 2026-12-16 together with lib/libKF6SyntaxHighlighting.dll.a), so a
# search of /usr alone compiled the highlighter out on every Windows build --
# which is what left run_ui_source and run_ui_notebook red there after the
# package was installed. $(MSYSTEM_PREFIX) is what the MSYS2 profile exports;
# the bare names follow it so a shell that has not exported it still finds them,
# and a wildcard that matches nothing costs nothing.
KSYNTAX_PREFIXES := /usr /usr/local $(MSYSTEM_PREFIX) /clang64 /mingw64 /ucrt64
KSYNTAX_INC := $(firstword $(wildcard $(addsuffix /include/KF6/KSyntaxHighlighting,$(KSYNTAX_PREFIXES))))
KSYNTAX_AVAILABLE := $(shell [ -d "$(KSYNTAX_INC)" ] && printf 1 || printf 0)
ifeq ($(QT_AVAILABLE),0)
KSYNTAX_AVAILABLE := 0
endif
ifeq ($(KSYNTAX_AVAILABLE),1)
QT_CXXFLAGS += -DHAVE_KSYNTAX=1 -I$(KSYNTAX_INC)
QT_LIBS += -lKF6SyntaxHighlighting
else
QT_CXXFLAGS += -DHAVE_KSYNTAX=0
endif

# QTSVG -- `ui.render_svg` and `image` blocks drawn from SVG (docs/qt_gui_design.md
# §0.38 C). A separate Qt module with a .pc of its own, so a Qt build without it
# still builds; the verb then refuses, naming the module.
QT_SVG_AVAILABLE := $(shell command -v pkg-config >/dev/null 2>&1 && pkg-config --exists Qt6Svg && printf 1 || printf 0)
ifeq ($(QT_AVAILABLE),0)
QT_SVG_AVAILABLE := 0
endif
ifeq ($(QT_SVG_AVAILABLE),1)
QT_CXXFLAGS += -DHAVE_QT_SVG=1 $(shell pkg-config --cflags Qt6Svg 2>/dev/null)
QT_LIBS += $(shell pkg-config --libs Qt6Svg 2>/dev/null)
else
QT_CXXFLAGS += -DHAVE_QT_SVG=0
endif
# UNDER MSYS2's CLANG64 Qt's headers are SYSTEM headers: pkg-config names them
# with -I, so clang warned 72 times inside them ('dllimport' ignored on members
# redeclared inline), none about gBASIC's code
#
# `-isystem DIR`, TWO WORDS: gcc takes the joined `-isystemDIR` too, clang does
# NOT -- it takes the whole thing for something else and searches no such
# directory, so `#include <QApplication>` is "file not found". The joined form
# was written first and went unmeasured: nothing makes a C++ object depend on
# this Makefile, so the already-built qt_backend.o was never recompiled and the
# CLANG64 build looked well until the first `make clean` (2026-12-11).
ifeq ($(MSYSTEM),CLANG64)
qt_isystem = $(foreach f,$(1),$(if $(findstring qt6,$(f)),$(patsubst -I%,-isystem %,$(f)),$(f)))
QT_CFLAGS := $(call qt_isystem,$(QT_CFLAGS))
QT_CXXFLAGS := $(call qt_isystem,$(QT_CXXFLAGS))
endif

ifeq ($(QT_AVAILABLE),1)
CFLAGS += -DHAVE_QT=1
QT_OBJS := src/modules/qt_backend.o
ifneq ($(OS),Windows_NT)
LDLIBS += $(QT_LIBS) $(CXX_RUNTIME)
endif
else
CFLAGS += -DHAVE_QT=0
QT_OBJS :=
endif

# LLVM -- the compiler (docs/llvm_backend_design.md §4, increment 2): a
# function's body as machine code through ORC's LLJIT, under GBASIC_COMPILE.
# Found by `llvm-config`, not pkg-config, which LLVM does not ship; and the
# name is VERSIONED where several LLVMs can be installed (Debian and Ubuntu
# have llvm-config-20 and no plain llvm-config unless llvm-dev is), so each
# name is asked in turn and the first at 18 or later WITH its C headers wins.
# A library without headers (libllvm21 alone, as here) is not a build.
#
# Its flags go on src/jit.o alone, the one file that includes LLVM's headers.
# AND IT IS NOT LINKED: src/jit.c opens the library on the first compile, from
# the path recorded here (the -l name's file in llvm-config's libdir, links
# resolved), because linked, every program paid for it -- one line printed
# peaked at 85 MB against 31 MB, GBASIC_COMPILE unset. So LLVM must be a
# shared library; a static-only LLVM (--shared-mode says `static`) is not a
# build.
LLVM_CONFIG := $(shell for c in llvm-config llvm-config-22 llvm-config-21 llvm-config-20 llvm-config-19 llvm-config-18; do \
  p=$$(command -v $$c 2>/dev/null) || continue; v=$$($$p --version 2>/dev/null); \
  [ "$${v%%.*}" -ge 18 ] 2>/dev/null || continue; \
  [ -f "$$($$p --includedir)/llvm-c/LLJIT.h" ] || continue; \
  [ "$$($$p --shared-mode 2>/dev/null)" = shared ] || continue; echo $$p; break; done)
LLVM_AVAILABLE := $(if $(LLVM_CONFIG),1,0)
ifeq ($(LLVM_AVAILABLE),1)
CFLAGS += -DHAVE_LLVM=1
ifeq ($(OS),Windows_NT)
# WINDOWS: the DLL in llvm-config's bindir (MSYS2: libLLVM-22.dll), as a
# Windows path for LoadLibrary; there is no libdl (src/jit.c, 2026-12-09)
LLVM_LIB := $(shell cygpath -m "$(firstword $(wildcard $(shell $(LLVM_CONFIG) --bindir 2>/dev/null)/libLLVM*.dll))" 2>/dev/null)
LLVM_CFLAGS := $(shell $(LLVM_CONFIG) --cflags 2>/dev/null) -DGBASIC_LLVM_LIB='"$(LLVM_LIB)"'
else
LLVM_LIB := $(shell readlink -f '$(shell $(LLVM_CONFIG) --libdir 2>/dev/null)/lib$(patsubst -l%,%,$(firstword $(shell $(LLVM_CONFIG) --libs 2>/dev/null))).so' 2>/dev/null)
LLVM_CFLAGS := $(shell $(LLVM_CONFIG) --cflags 2>/dev/null) -DGBASIC_LLVM_LIB='"$(LLVM_LIB)"'
LDLIBS += -ldl
endif
else
CFLAGS += -DHAVE_LLVM=0
LLVM_CFLAGS :=
endif

# libgbasic is every object except the CLI entry points (src/main.o, src/repl.o,
# src/lineedit.o). The CLI is
# its first consumer; the archive is the seam a future embedder links against.
# WHICH PLATFORM FILE. Overridable, because tools/cross-build-windows.sh must
# build the Windows one or it measures the POSIX file failing to be Windows,
# which is true and says nothing.
#
# NATIVE WINDOWS (an "MSYS2 UCRT64" shell, docs/windows_port_status.md §9):
# make's own OS variable is Windows_NT there. Winsock is a library rather than
# part of libc, and -static links libgcc/winpthread into the binary so
# gbasic.exe needs nothing beside it -- the UCRT itself ships with Windows.
ifeq ($(OS),Windows_NT)
PLATFORM_OBJ ?= src/platform_win32.o
# PCRE2 (BSD-3) linked statically, MSYS2's mingw-w64-ucrt-x86_64-pcre2: it
# replaced libsystre/TRE on 2026-11-03 (docs/regex_pcre2_design.md), and with
# them the gettext shim TRE's regerror needed.
CFLAGS += -DPCRE2_STATIC
# advapi32 for the owner-only security descriptor temp_file/temp_dir create
# with: named rather than left to MinGW's default library list, since only the
# optional curl and crypto lines named it before.
# winpthreads, which MSYS2's gcc links of itself (its thread model is posix)
# and clang does not: under CLANG64 pthread_create and clock_gettime64 were
# undefined
WIN_PTHREAD := $(if $(filter CLANG64,$(MSYSTEM)),-lpthread)
ifeq ($(QT_AVAILABLE),1)
# QT IS THE ONE DYNAMIC LIBRARY (LGPL-3, see the Qt block above), so -static,
# which would refuse its import libraries, becomes -Bstatic for everything
# before it and -Bdynamic for Qt itself. libstdc++ and libgcc go dynamic too:
# Qt's own DLLs already need libstdc++-6.dll and libgcc_s_seh-1.dll, and one
# C++ runtime in the process is safer than a second, static one beside it.
# Such a gbasic.exe needs Qt's DLLs and plugins beside it (windeployqt); the
# default Windows build stays without Qt and needs nothing.
LDLIBS := -Wl,-Bstatic $(LDLIBS) -lws2_32 -lbcrypt -ladvapi32 $(WIN_PTHREAD) -Wl,-Bdynamic $(QT_LIBS) $(CXX_RUNTIME) $(if $(filter -lstdc++,$(CXX_RUNTIME)),-shared-libgcc)
else
LDLIBS += -lws2_32 -lbcrypt -ladvapi32 $(WIN_PTHREAD) -static
endif
# AN 8 MB MAIN-THREAD STACK, the Linux default. Windows reserves 1 MB, and the
# tree-walking evaluator and the JSON parser recurse: the parser's 10,000-level
# nesting cap was sized for 8 MB, so on 1 MB a deep document CRASHED the
# interpreter (STATUS_STACK_OVERFLOW, measured by run_try_decode.sh) before the
# cap could refuse it -- the very crash the cap exists to prevent.
#
# AND THAT DIAGNOSIS WAS RIGHT ABOUT MORE THAN WINDOWS, which nobody re-asked
# for two months. The cap is stack-dependent on EVERY platform; a linker flag can
# only fix it where the BUILD owns the stack, and on POSIX the stack is
# `ulimit -s`. Measured 2026-10-14: at 2 MB a 9 999-deep document segfaulted on
# Linux, remotely, through an eagerly-decoded request body. The cap is DERIVED
# from the stack now (`gb_stack_limit_kb`, src/eval.c's decode_depth_limit), so
# this flag is belt-and-braces rather than the only thing standing between a
# 1 MB default and the crash -- and `gb_stack_limit_kb` on Windows reports the
# reserve this line asks for, so the two cannot disagree.
LDLIBS += -Wl,--stack,8388608
# The application manifest (UTF-8 code page): src/gbasic.manifest.
WIN_RES := src/gbasic_win32.res.o
# and the one every program --build makes links (src/program.manifest)
PROGRAM_RES := gbasic-program.res.o
endif
WIN_RES ?=
PROGRAM_RES ?=
PLATFORM_OBJ ?= src/platform_posix.o

# G-SQL (docs/gsql_design.md): the engine, the table layer, the owner and its
# protocol, and the SQL layer, linked since increment 3 gave the owner
# something to answer (docs/gsql_sql_design.md). On Windows too since
# 2026-11-10: the owner is CreateProcess, WSAPoll and an AF_UNIX socket there
# (docs/windows_port_status.md §32).
# Not a HAVE_* switch, which names an optional LIBRARY (run_docs_gate.sh holds
# each one to a README row): this needs nothing installed, and is per platform.
GSQL_OBJS := src/gsql/lsm.o src/gsql/lease.o src/gsql/xsort.o src/gsql/store_common.o src/gsql/store_util.o src/gsql/io.o src/gsql/key.o \
             src/gsql/v3.o src/gsql/table.o src/gsql/hnsw.o src/gsql/wire.o src/gsql/owner.o src/gsql/client.o \
             src/gsql/sql_parse.o src/gsql/sql_plan.o src/gsql/sql_exec.o src/gsql/sql_path.o
CFLAGS += -DGBASIC_GSQL=1

# The terminal layer (docs/tui_design.md §2): termios on POSIX, the console's
# modes and records on Windows (src/term_win.c, which term.c includes).
TERM_OBJS := src/term.o
CFLAGS += -DGBASIC_TERM=1

# KDE's syntax definitions read in C, for the terminal's `source` editor
# (docs/tui_design.md §3.9). Built everywhere; empty without libxml2, whose
# absence leaves the terminal without the `highlighting` group.
KSYNTAX_OBJS := src/ksyntax.o

LIB_OBJS := src/lexer.o src/parser.tab.o src/ast.o src/eval.o src/builtins.o src/actor.o src/diagnostics.o src/deprecated.o src/frontend.o src/window_check.o src/csv_reader.o src/aot.o $(PLATFORM_OBJ) $(YESCRYPT_OBJS) src/jit.o $(QT_OBJS) $(GSQL_OBJS) $(TERM_OBJS) $(KSYNTAX_OBJS)
OBJS := src/main.o src/repl.o src/kernel.o src/lineedit.o src/docindex.o $(LIB_OBJS)

# gbasic-lsp: the Language Server, first external consumer of libgbasic. Kept out
# of the default `all` target so a plain `make` stays lean; build it with
# `make gbasic-lsp`. It links the vendored cJSON (third_party/cjson) plus the
# archive. cJSON is built with relaxed warnings since it is third-party code.
LSP_CFLAGS := $(CFLAGS) -Isrc/lsp -Ithird_party/cjson
LSP_OBJS := src/lsp/main.o src/lsp/rpc.o src/lsp/handlers.o src/lsp/lsp_position.o third_party/cjson/cJSON.o

.PHONY: all dev clean install uninstall

# ONLY IF THE DEFINITION IS THERE, and that is not caution -- it is a fact
# about how this tree gets copied. run_regex.sh builds a SECOND tree to force
# the no-REG_STARTEND path through a real compile, and it copies
# `src include Makefile stdlib tests third_party` and NOT `editors`; making
# `all` depend unconditionally on a file under `editors/` meant that tree could
# not build at all, and the suite reported `the no-REG_STARTEND path does not
# BUILD` -- a true sentence about something entirely unrelated to regex.
#
# NOTHING IS HIDDEN BY THIS. `install` names editors/kate/gbasic.xml directly
# and fails loudly if it is absent, and run_ui_source.sh's `layout` tier
# requires the generated copy to exist and to match. What the guard says is
# that an interpreter should still build in a tree that carries no editor
# integrations, which is the right priority when somebody asked for make.
SYNTAX_LAYOUT := $(if $(wildcard editors/kate/gbasic.xml),editors/kate/syntax/gbasic.xml,)

# AND IT IS ASSIGNED ABOVE THE RULE DELIBERATELY. A rule's prerequisites are
# expanded WHEN THE RULE IS READ, so assigning this below `all:` expanded it to
# EMPTY there -- which did not make the build tolerant, it silently dropped the
# layout from the default build. `make -p` reported `all: libgbasic.a gbasic`
# with the prerequisite simply absent, while the variable itself was set
# correctly; the file survived only as stale state until the next `make clean`,
# which is why a serial gate could not see it and the parallel one could.

all: libgbasic.a gbasic $(PROGRAM_RES) $(SYNTAX_LAYOUT)

# Build every binary in the tree, including the ones kept out of `all` (the LSP
# server). This is the routine developer/CI entry point: it guarantees gbasic-lsp
# still compiles so it cannot silently rot while default builds stay lean. It also
# runs the executable-docs gate so docs/ai/COOKBOOK.md references cannot rot.
dev: all gbasic-lsp
	@bash tests/run_docs_gate.sh

libgbasic.a: $(LIB_OBJS)
	$(AR) rcs $@ $(LIB_OBJS)

# THE RUNTIME A PROGRAM THAT OPENS NO WINDOW IS BUILT WITH (`gbasic --build`,
# Matthew 2026-12-09: "Qt only when used"): eval.c again with Qt switched off,
# beside every other object but Qt's backend, so the program needs no Qt -- on
# Windows one .exe that runs anywhere. Not in `all` (it compiles eval.c a
# second time): `make install` and tests/run_aot.sh make it, and a gbasic that
# finds none beside it links every program with the full runtime, as before.
comma := ,
NOQT_LIB_OBJS := $(filter-out src/eval.o $(QT_OBJS),$(LIB_OBJS)) src/eval-noqt.o
src/eval-noqt.o: src/eval.o
	$(CC) $(subst -DHAVE_QT=1,-DHAVE_QT=0,$(CFLAGS)) -c src/eval.c -o $@
libgbasic-noqt.a: $(NOQT_LIB_OBJS)
	$(AR) rcs $@ $(NOQT_LIB_OBJS)

gbasic: src/main.o src/repl.o src/kernel.o src/lineedit.o src/docindex.o libgbasic.a $(WIN_RES)
	$(CC) $(CFLAGS) -o $@ src/main.o src/repl.o src/kernel.o src/lineedit.o src/docindex.o $(WIN_RES) libgbasic.a $(LDLIBS)

# `gbasic --doc` and `--explain` answer from tables made from the docs this
# binary was built with (src/docindex_gen.c, run here on the build machine),
# so they cannot drift from them. A tree without docs/ (run_regex.sh copies
# src, include and this Makefile) builds, with empty tables.
DOC_INPUTS := $(wildcard docs/reference.md docs/ai/ERRORS.md docs/ai/RULES.md)
src/docindex_gen: src/docindex_gen.c
	$(CC) -O2 -o $@ src/docindex_gen.c
src/doc_index.h: src/docindex_gen $(DOC_INPUTS) src/builtins.c
	./src/docindex_gen docs/reference.md docs/ai/ERRORS.md src/builtins.c docs/ai/RULES.md $@

# The same binary with every `--profile` hook compiled out (GB_NO_PROFILER),
# written to NOPROF_DIR: tests/run_profile.sh holds the hooks' cost when
# profiling is off against it (docs/profiler_design.md §4). Never ./gbasic.
NOPROF_DIR ?= .
.PHONY: gbasic-noprof
gbasic-noprof: src/main.o src/repl.o src/kernel.o src/lineedit.o src/docindex.o libgbasic.a $(WIN_RES)
	$(CC) $(CFLAGS) -DGB_NO_PROFILER -c src/eval.c -o $(NOPROF_DIR)/eval-noprof.o
	$(CC) $(CFLAGS) -o $(NOPROF_DIR)/gbasic-noprof src/main.o src/repl.o src/kernel.o src/lineedit.o src/docindex.o $(WIN_RES) $(NOPROF_DIR)/eval-noprof.o libgbasic.a $(LDLIBS)

src/gbasic_win32.res.o: src/gbasic_win32.rc src/gbasic.manifest
	windres -i src/gbasic_win32.rc -o $@

gbasic-program.res.o: src/program_win32.rc src/program.manifest
	windres -i src/program_win32.rc -o $@

gbasic-lsp: $(LSP_OBJS) libgbasic.a
	$(CC) $(LSP_CFLAGS) -o $@ $(LSP_OBJS) libgbasic.a $(LDLIBS)

src/lsp/main.o: src/lsp/main.c src/lsp/rpc.h src/lsp/handlers.h third_party/cjson/cJSON.h include/platform.h
	$(CC) $(LSP_CFLAGS) -c $< -o $@

src/lsp/rpc.o: src/lsp/rpc.c src/lsp/rpc.h third_party/cjson/cJSON.h
	$(CC) $(LSP_CFLAGS) -c $< -o $@

src/lsp/handlers.o: src/lsp/handlers.c src/lsp/handlers.h src/lsp/rpc.h src/lsp/lsp_position.h include/gbasic.h include/diagnostics.h include/ast.h third_party/cjson/cJSON.h
	$(CC) $(LSP_CFLAGS) -c $< -o $@

src/lsp/lsp_position.o: src/lsp/lsp_position.c src/lsp/lsp_position.h
	$(CC) $(LSP_CFLAGS) -c $< -o $@

third_party/cjson/cJSON.o: third_party/cjson/cJSON.c third_party/cjson/cJSON.h
	$(CC) -std=c11 -O2 -Ithird_party/cjson -c $< -o $@

# Upstream's own flags (its Makefile builds -O2 -fomit-frame-pointer); kept off
# our -Wpedantic because the code is vendored unmodified.
# -Wno-cpp: yescrypt-opt.c's own #warning lines are notes from its authors
# about which SIMD path it took (AVX/XOP off, x86-64 assembly on), printed on
# every build that compiles it (Windows, 2026-12-09), not defects to fix here
# -Wno-tautological-constant-out-of-range-compare (clang only): its portable
# overflow guard `p > SIZE_MAX / Salloc`, p 32 bits, cannot be true on a 64-bit
# machine, which clang says (MSYS2 CLANG64, 2026-12-10)
YESCRYPT_CLANG := $(if $(shell $(CC) --version 2>/dev/null | grep -i clang),-Wno-tautological-constant-out-of-range-compare)
third_party/yescrypt/%.o: third_party/yescrypt/%.c third_party/yescrypt/yescrypt.h third_party/yescrypt/sha256.h third_party/yescrypt/yescrypt-platform.c
	$(CC) -std=gnu99 -O2 -fomit-frame-pointer -Wno-cpp $(YESCRYPT_CLANG) -Ithird_party/yescrypt -c $< -o $@

src/parser.tab.c src/parser.tab.h: src/parser.y include/ast.h include/gb_decimal.h include/lexer.h include/diagnostics.h include/parse_ctx.h
	bison -d -o src/parser.tab.c src/parser.y

# See the PREFIX note at the top of this file. Kept here rather than up there so
# it cannot become the default goal.
.stdlibdir-stamp: FORCE
	@printf '%s\n%s' '$(STDLIBDIR)' '$(SOURCEDIR)' | cmp -s - $@ 2>/dev/null || printf '%s\n%s' '$(STDLIBDIR)' '$(SOURCEDIR)' > $@
FORCE:
.PHONY: FORCE

# THE SAME DEVICE FOR THE OPTIONAL-DEPENDENCY SWITCHES, and it closes a trap
# this file used to document rather than fix. No object depended on these
# values, so `make LIBCURL_AVAILABLE=0` after an ordinary build rebuilt
# NOTHING -- hence CLAUDE.md's advice to write `make clean && make
# LIBCURL_AVAILABLE=0`, which is a workaround for a missing prerequisite.
#
# IT BECAME WORSE THAN A STALE FEATURE ON 2026-10-11. `src/builtins.c`'s
# registry is now compiled conditionally so that `has_builtin` answers for THIS
# BUILD; a stale `builtins.o` therefore makes `has_builtin` LIE ABOUT THE
# BINARY IT IS IN, which is the exact defect that change was made to remove.
# Measured: after `make LIBCRYPTO_AVAILABLE=0 ZLIB_AVAILABLE=0` with no clean,
# `has_builtin("sha256")` and `("compress")` both still answered true.
#
# So the switches get a stamp, and every object compiled with CFLAGS depends on
# it. The cost is that changing a switch rebuilds the tree, which is what
# correctness here means.
# EVERY NAME HERE MUST BE A SWITCH THAT EXISTS, and one did not. This line
# carried $(YESCRYPT_AVAILABLE), which is assigned NOWHERE -- so it expanded to
# the empty string and tracked nothing, while reading exactly like the thirteen
# live names beside it. Measured 2026-10-11: the signature was
# `1|1|0|1|1|1|1|1|1|1|1|1|1||0`, with an empty field where a switch should be.
# Same class as the -DSQLITE_ENABLE_JSON1 flag the sqlite work found retired
# upstream: a dead entry in a derivation is worse than a missing one, because
# it answers the question "is that tracked?" with a yes.
# run_packaging.sh's switch-list check cannot see it -- that one greps
# `^[A-Z0-9_]+_AVAILABLE` from COLUMN ONE, and a name used only inside this
# variable never appears there -- so tests/run_library_tiers.sh asserts the
# names in this line are all assigned, which catches the NEXT one.
# a packaged gbasic's hint for --build (tools/build-linux-package.sh), in the
# signature so a build without it does not keep the last one's
BUILD_HINT ?=
# QT_CFLAGS AND QT_CXXFLAGS ARE IN IT, not only QT_AVAILABLE, because the
# switch's VALUE is not the only thing a Qt object is compiled with. Measured
# 2026-12-11: the CLANG64 change turning Qt's -I into -isystem moved no switch,
# so nothing rebuilt, src/modules/qt_backend.o stayed as it was, and a flag
# form clang does not accept went a day unseen -- until the first `make clean`,
# where the build failed outright. A Qt upgrade that moves its include paths is
# the same shape, and now rebuilds.
BUILD_SWITCH_SIG := $(LDAP_AVAILABLE)|$(LIBCRYPTO_AVAILABLE)|$(LIBCURL_AVAILABLE)|$(LIBPQ_AVAILABLE)|$(LIBSSL_AVAILABLE)|$(LIBXCRYPT_AVAILABLE)|$(LIBXML2_AVAILABLE)|$(ODBC_AVAILABLE)|$(QT_AVAILABLE)|$(LLVM_AVAILABLE)|$(KSYNTAX_AVAILABLE)|$(QT_SVG_AVAILABLE)|$(SQLITE3_AVAILABLE)|$(ZLIB_AVAILABLE)|$(YESCRYPT_VENDORED)|$(OPT)|$(BUILD_HINT)|$(QT_CFLAGS)|$(QT_CXXFLAGS)
.buildswitch-stamp: FORCE
	@printf '%s' '$(BUILD_SWITCH_SIG)' | cmp -s - $@ 2>/dev/null || printf '%s' '$(BUILD_SWITCH_SIG)' > $@

# WHICH BUILD THIS IS, for `--version` (asked for by gBASIC Studio 2026-11-03: a
# build from HEAD 588e888 said "gBASIC 0.10.0" like the installed release, and
# that produced a false test result). A build of a release TAG says the version
# alone; anything else adds `+<revision>`. Empty outside a git work tree (a
# tarball) -- and only THIS repository's tree, so a source tree unpacked inside
# another repository does not report that repository's HEAD.
#
# NO `.dirty` MARKER, measured: it was built, and the first gate failed on it.
# Suites rewrite tracked files while they run and others run `make`, so the
# marker came and went mid-gate and rebuilt main.o under the suites -- a build
# whose identity depends on what the tests are doing. The revision changes only
# with a commit.
GBASIC_REVISION := $(shell \
  [ "$$(git rev-parse --show-toplevel 2>/dev/null)" = "$(CURDIR)" ] || exit 0; \
  rev=$$(git rev-parse --short HEAD 2>/dev/null) || exit 0; \
  git describe --tags --exact-match HEAD >/dev/null 2>&1 && exit 0; \
  printf '+%s' "$$rev")
.revision-stamp: FORCE
	@printf '%s' '$(GBASIC_REVISION)' | cmp -s - $@ 2>/dev/null || printf '%s' '$(GBASIC_REVISION)' > $@

src/main.o: CPPFLAGS += -DGBASIC_REVISION='"$(GBASIC_REVISION)"'
# `--build` (docs/aot_design.md): the compiler, headers, runtime and link line
# a built program is made with. PROTOTYPE: the build tree's, by absolute path.
src/main.o: CPPFLAGS += -DGBASIC_AOT_LIBDIR='"$(PREFIX)/lib/gbasic"' -DGBASIC_AOT_LDLIBS='"$(LDFLAGS) $(LDLIBS)"'
# THE LINK OF A PROGRAM THAT OPENS NO WINDOW (Matthew, 2026-12-09: "Qt only
# when used"): the same libraries without Qt's, and on Windows every one of
# them static, so such a program is one .exe that runs on any Windows
ifeq ($(OS),Windows_NT)
AOT_LDLIBS_NOQT := $(filter-out $(QT_LIBS) $(CXX_RUNTIME) -shared-libgcc -Wl$(comma)-Bstatic -Wl$(comma)-Bdynamic,$(LDLIBS)) -static
else
AOT_LDLIBS_NOQT := $(filter-out $(QT_LIBS) $(CXX_RUNTIME),$(LDLIBS))
endif
src/main.o: CPPFLAGS += -DGBASIC_AOT_LDLIBS_NOQT='"$(LDFLAGS) $(AOT_LDLIBS_NOQT)"'
ifeq ($(OS)$(QT_AVAILABLE),Windows_NT1)
# where a program that opens a window gets Qt's plugins from when this gbasic
# has none beside it (src/main.c's build_place_qt)
QT_PLUGIN_DIR := $(shell cygpath -m "$$(qtpaths6 --plugin-dir 2>/dev/null || qtpaths --plugin-dir 2>/dev/null)" 2>/dev/null)
ifneq ($(QT_PLUGIN_DIR),)
src/main.o: CPPFLAGS += -DGBASIC_QT_PLUGIN_DIR='"$(QT_PLUGIN_DIR)"'
endif
endif
# a packaged gbasic names the package that brings --build's link
# (tools/build-linux-package.sh): BUILD_HINT="..." on make's command line
ifneq ($(BUILD_HINT),)
src/main.o: CPPFLAGS += -DGBASIC_BUILD_HINT='"$(BUILD_HINT)"'
endif
# THE LINK LISTS ABOVE ARE COMPILED INTO main.o, so a change to them is a
# change to main.o: without this a Makefile that gained a library kept linking
# every program --build made without it (MSYS2 CLANG64's -lpthread,
# 2026-12-10: pthread_create undefined in each built program, while gbasic.exe
# itself, linked by the new list, was fine)
AOT_LINK_SIG := $(LDFLAGS) $(LDLIBS)|$(LDFLAGS) $(AOT_LDLIBS_NOQT)|$(QT_PLUGIN_DIR)
.aotlink-stamp: FORCE
	@printf '%s' '$(AOT_LINK_SIG)' | cmp -s - $@ 2>/dev/null || printf '%s' '$(AOT_LINK_SIG)' > $@
src/main.o: .aotlink-stamp
src/aot_image_text.h: src/embed_gen include/gb_aot_image.h
	./src/embed_gen aot_image_header=include/gb_aot_image.h > $@.tmp && mv $@.tmp $@
src/main.o: src/aot_image_text.h
# `gbasic --licenses`: the notices this runtime carries, as text in the binary
LICENSE_TEXTS := LICENSE NOTICE licenses/Unicode-3.0.txt licenses/KDE-themes-MIT.txt licenses/yescrypt.txt
src/embed_gen: src/embed_gen.c
	$(CC) -std=c11 -O1 -o $@ $<
src/licenses.h: src/embed_gen $(LICENSE_TEXTS)
	./src/embed_gen lic_apache=LICENSE lic_notice=NOTICE lic_unicode=licenses/Unicode-3.0.txt \
	    lic_kde_themes=licenses/KDE-themes-MIT.txt lic_yescrypt=licenses/yescrypt.txt > $@.tmp && mv $@.tmp $@
src/main.o: src/licenses.h
src/main.o: src/main.c include/gb_aot.h include/gb_aot_image.h include/gb_jit.h include/ast.h include/eval.h include/lexer.h include/lineedit.h include/builtins.h include/gbasic.h include/diagnostics.h include/repl.h include/kernel.h include/platform.h include/docindex.h include/deprecated.h include/source_ext.h .stdlibdir-stamp .buildswitch-stamp .revision-stamp
src/docindex.o: src/docindex.c include/docindex.h include/builtins.h include/eval.h include/lexer.h include/platform.h src/doc_index.h include/deprecated.h .stdlibdir-stamp include/source_ext.h .buildswitch-stamp

src/repl.o: src/repl.c include/ast.h include/eval.h include/gbasic.h include/diagnostics.h include/repl.h include/lineedit.h include/platform.h .buildswitch-stamp
src/kernel.o: src/kernel.c include/kernel.h include/ast.h include/eval.h include/gbasic.h include/diagnostics.h include/platform.h include/posix_compat.h .buildswitch-stamp

src/lineedit.o: src/lineedit.c include/lineedit.h include/platform.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/platform_posix.o: src/platform_posix.c include/platform.h .buildswitch-stamp

src/platform_win32.o: src/platform_win32.c include/platform.h .buildswitch-stamp

src/lexer.o: src/lexer.c include/lexer.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/parser.tab.o: src/parser.tab.c src/parser.tab.h include/ast.h include/gb_decimal.h include/lexer.h include/diagnostics.h include/parse_ctx.h include/window_check.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c src/parser.tab.c -o $@

src/ast.o: src/ast.c include/ast.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/gsql/%.o: src/gsql/%.c $(wildcard src/gsql/*.h) $(wildcard include/gsql_*.h) include/gb_decimal.h include/gb_vector.h include/serialize_tags.h include/platform.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/eval.o: src/eval.c include/gb_fmod.h src/pq_dynamic.h src/ldap_dynamic.h src/modules/vector.c src/modules/column.c src/modules/frame_native.c src/modules/web_native.c src/modules/cli_native.c src/modules/crypto_ssh.c src/vendor/bcrypt_pbkdf.c src/modules/xml.c src/modules/smtp.c src/modules/ldap.c src/modules/xlsx.c src/modules/ui.c src/modules/ui_qt.c src/modules/ui_tui.c src/modules/ui_tui_parts.c src/modules/ui_tui_editor.c src/modules/gsql.c src/modules/csv.c src/modules/net.c src/modules/zip.c src/modules/stdin_win.c src/modules/term.c include/term.h include/ksyntax.h include/gb_csv.h include/gb_decimal.h include/gb_vector.h include/gb_number_text.h include/gsql_sql.h $(wildcard src/gsql/*.h) $(wildcard include/gsql_*.h) include/gsql_owner.h include/gsql_table.h include/eval.h include/gb_jit.h include/gb_aot.h include/gb_aot_image.h include/ast.h include/builtins.h include/actor.h include/diagnostics.h include/deprecated.h include/lexer.h include/platform.h include/posix_compat.h include/qt_backend.h include/serialize_tags.h include/ui_backend.h include/window_check.h src/currency_table.h src/unicode_case.h src/call_names.h third_party/yescrypt/yescrypt.h .stdlibdir-stamp include/source_ext.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

# THE QT BACKEND: moc, then C++. The generated unit is `#include`d by the .cpp
# (the usual arrangement for a QObject defined in a source file rather than a
# header), so there is one object rather than two -- and it means moc output is
# a build artifact that never needs committing.
# THE ENGINE'S OWN LAYOUT, derived from the one definition this repo ships.
# KSyntaxHighlighting searches `<dir>/syntax/*.xml` and `editors/kate/gbasic.xml`
# is not in that shape, so the suites and `run_ksyntax.sh` each used to build it
# in a scratch directory -- a workaround repeated per caller. It is made once
# here, which is why `GBASIC_SYNTAX_PATH=editors/kate` works from the source
# tree exactly as `GBASIC_PATH=stdlib` does, and why a developer gets the
# definition the REPO ships rather than whatever is in their home directory.
#
# GENERATED, NOT COMMITTED: two copies of one definition is the drift this tree
# tripwires against elsewhere, and a copy rule with the original as its
# prerequisite cannot go stale.
editors/kate/syntax/gbasic.xml: editors/kate/gbasic.xml
	@mkdir -p $(dir $@)
	cp $< $@

src/modules/qt_backend.moc: src/modules/qt_backend.cpp include/qt_backend.h include/ui_backend.h
	$(QT_MOC) -Iinclude $< -o $@

src/modules/qt_backend.o: src/modules/qt_backend.cpp src/modules/qt_backend.moc include/qt_backend.h include/ui_backend.h .buildswitch-stamp
	$(CXX) $(QT_CXXFLAGS) $(QT_CFLAGS) -c $< -o $@

src/builtins.o: src/builtins.c include/builtins.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/diagnostics.o: src/diagnostics.c include/diagnostics.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/window_check.o: src/window_check.c include/window_check.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/csv_reader.o: src/csv_reader.c include/gb_csv.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/term.o: src/term.c src/term_win.c include/term.h src/term_widths.h .buildswitch-stamp
src/ksyntax.o: src/ksyntax.c include/ksyntax.h include/platform.h src/ksyntax_themes.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

src/frontend.o: src/frontend.c $(wildcard src/gsql/*.h) $(wildcard include/gsql_*.h) include/gbasic.h include/diagnostics.h include/ast.h include/window_check.h include/lexer.h include/deprecated.h .buildswitch-stamp

src/deprecated.o: src/deprecated.c include/deprecated.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

# THE COMPILER, built in every build: without LLVM it is the few lines that
# accept GBASIC_COMPILE and say, under `report`, that nothing is compiled.
src/aot.o: src/aot.c include/gb_aot.h include/gb_aot_image.h include/gb_jit.h include/ast.h include/eval.h include/gbasic.h include/diagnostics.h include/platform.h .buildswitch-stamp
src/jit.o: src/jit.c include/gb_jit.h include/gb_aot.h include/gb_aot_image.h include/ast.h .buildswitch-stamp include/platform.h
	$(CC) $(CFLAGS) $(LLVM_CFLAGS) -c $< -o $@

src/actor.o: src/actor.c include/actor.h include/platform.h .buildswitch-stamp
	$(CC) $(CFLAGS) -c $< -o $@

install: gbasic libgbasic.a $(PROGRAM_RES) $(if $(filter 11,$(LLVM_AVAILABLE)$(QT_AVAILABLE)),libgbasic-noqt.a)
	install -d $(DESTDIR)$(BINDIR)
	install -m 0755 gbasic $(DESTDIR)$(BINDIR)/gbasic
ifeq ($(LLVM_AVAILABLE),1)
	@# the runtime `gbasic --build` links; a gbasic without LLVM has no --build,
	@# so it would be 22 MB nothing reads (a prebuilt download)
	install -d $(DESTDIR)$(PREFIX)/lib/gbasic
	install -m 0644 libgbasic.a $(DESTDIR)$(PREFIX)/lib/gbasic/
ifneq ($(PROGRAM_RES),)
	install -m 0644 $(PROGRAM_RES) $(DESTDIR)$(PREFIX)/lib/gbasic/
endif
ifeq ($(QT_AVAILABLE),1)
	install -m 0644 libgbasic-noqt.a $(DESTDIR)$(PREFIX)/lib/gbasic/
endif
endif
	install -d $(DESTDIR)$(STDLIBDIR)
	install -m 0644 stdlib/*.bas $(DESTDIR)$(STDLIBDIR)/
	install -d $(DESTDIR)$(STDLIBDIR)/web/swagger-ui
	install -m 0644 stdlib/web/swagger-ui/* $(DESTDIR)$(STDLIBDIR)/web/swagger-ui/
	install -d $(DESTDIR)$(SYNTAXDIR)/syntax
	install -m 0644 editors/kate/gbasic.xml $(DESTDIR)$(SYNTAXDIR)/syntax/
	install -d $(DESTDIR)$(DOCDIR)
	install -m 0644 LICENSE NOTICE LICENSING.md $(DESTDIR)$(DOCDIR)/
	install -d $(DESTDIR)$(DOCDIR)/licenses
	install -m 0644 licenses/*.txt $(DESTDIR)$(DOCDIR)/licenses/
	@echo "Installed gbasic to $(DESTDIR)$(BINDIR), stdlib to $(DESTDIR)$(STDLIBDIR),"
	@echo "and LICENSE/NOTICE to $(DESTDIR)$(DOCDIR)"

# The language server installs SEPARATELY, mirroring the decision that keeps it
# out of `all`: a plain install stays lean, and someone wiring up an editor asks
# for it explicitly. Without this target the binary `make dev` produces has no
# supported way to reach a PATH, which for an editor integration is most of the
# point of building it.
install-lsp: gbasic-lsp
	install -d $(DESTDIR)$(BINDIR)
	install -m 0755 gbasic-lsp $(DESTDIR)$(BINDIR)/gbasic-lsp
	@echo "Installed gbasic-lsp to $(DESTDIR)$(BINDIR)"

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/gbasic
	rm -f $(DESTDIR)$(BINDIR)/gbasic-lsp
	rm -rf $(DESTDIR)$(DATADIR)
	rm -rf $(DESTDIR)$(DOCDIR)
	@echo "Removed gbasic from $(DESTDIR)$(BINDIR), $(DESTDIR)$(DATADIR) and $(DESTDIR)$(DOCDIR)"

clean:
	rm -f gbasic libgbasic.a libgbasic-noqt.a src/eval-noqt.o $(OBJS) src/parser.tab.c src/parser.tab.h src/gbasic_win32.res.o gbasic-program.res.o
	rm -f src/docindex_gen src/docindex_gen.exe src/doc_index.h
	rm -f third_party/yescrypt/*.o
	rm -f gbasic-lsp $(LSP_OBJS)
	rm -f .stdlibdir-stamp .buildswitch-stamp .revision-stamp .aotlink-stamp
	rm -f src/modules/qt_backend.moc src/modules/qt_backend.o
	rm -rf editors/kate/syntax

# The libraries a C program linking libgbasic.a needs, for a suite that links
# the archive (tests/run_gsql_sql.sh): derived from this file, never repeated.
print-ldlibs:
	@echo $(LDLIBS)
.PHONY: print-ldlibs
