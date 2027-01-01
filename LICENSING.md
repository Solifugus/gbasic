# Licensing

gBASIC is under **one** license: **Apache-2.0**. Every file gBASIC wrote says so
in its own header (`SPDX-License-Identifier: Apache-2.0`), and this page is the
map. One file was **not** written here and keeps its authors' permissive
licences (ISC and BSD-3-Clause): OpenSSH's `bcrypt_pbkdf`, below.

| | License | Text |
|---|---|---|
| The language, the interpreter, and the whole standard library | **Apache-2.0** | [`LICENSE`](LICENSE) |
| OpenSSH's `bcrypt_pbkdf` and Blowfish (`src/vendor/bcrypt_pbkdf.c`) | **ISC** and **BSD-3-Clause** | in the file, and in [`NOTICE`](NOTICE) |

Copyright 2026 Matthew C. Tedder.

## The short version

**Write gBASIC programs, embed the interpreter, build a product on any of it,
ship it closed-source — nothing here restricts you.** That covers the language,
the `gbasic` binary, every C module compiled into it — including the whole xlsx
engine — and all 79 standard libraries.

There is no copyleft library in this tree, no commercial license to buy, and no
part of the standard library that reaches into your program's licensing.

## What is under Apache-2.0

Everything gBASIC wrote, which is everything but two vendored things (OpenSSH's
`bcrypt_pbkdf` and Swagger UI, below):

- The interpreter: `src/` (except `src/vendor/bcrypt_pbkdf.c`, below),
  `include/`, `tools/`, `tests/`, `examples/`
- Every C module compiled into the binary, including `src/modules/xlsx.c`
  (the ZIP container, formula evaluator and recalculation engine),
  `src/modules/xml.c`, `src/modules/smtp.c`, `src/modules/ldap.c` and
  `src/modules/rowmodel.c`
- All 79 standard libraries in `stdlib/`:

  `accounting` `accounts` `acctexport` `agent` `ari_advisor` `ari` `ari_discover` `automation`
  `chart` `chunk` `consolidate` `credit` `crypto` `dates` `dbframe`
  `decision` `deposits` `discovery` `edgar` `estate` `evals` `fake` `filetree`
  `finance` `finio_all` `finio_bai2` `finio` `finio_camt` `finio_iso20022`
  `finio_nacha` `finio_ofx` `finio_pain001` `finio_rates` `finio_registry`
  `finio_watch` `forensics` `frame` `fundamentals` `gpdf` `gpdf_metrics`
  `grid` `gsql_shell` `identity` `identity_authority` `identity_deployment`
  `identity_keys_local` `identity_local` `identity_service`
  `identity_store_gsql`
  `insiders` `insight` `intake` `lending`
  `llm` `mail`
  `market` `matrix` `mcp` `mdna` `nlq` `notation` `ocr` `oidc` `otp` `ownership`
  `pdf` `persist` `reasoning` `retrieval` `rules` `schedule` `scoring` `screener` `soap`
  `stats` `tools` `trace` `web` `websocket`

## Code from elsewhere: OpenSSH's `bcrypt_pbkdf`

`src/vendor/bcrypt_pbkdf.c` is OpenBSD's `bcrypt_pbkdf` and the Blowfish it is
built on, as openssh-portable 10.2p1 ships them. It is the key derivation of
passphrase-protected `openssh-key-v1` files, which OpenSSL does not provide, and
hand-writing a cipher's key schedule is the thing crypto_design.md §1 says not to
do. Its header carries `SPDX-License-Identifier: ISC AND BSD-3-Clause`, both
licences' full text, and the list of the few changes made
(`tools/vendor_bcrypt_pbkdf.py` makes them).

- `bcrypt_pbkdf.c`: Copyright (c) 2013 Ted Unangst, **ISC**.
- Blowfish: Copyright 1997 Niels Provos, **BSD-3-Clause** (no advertising
  clause).

Both are permissive and compatible with Apache-2.0, so nothing above changes for
a program or a product: no copyleft, and no obligation beyond keeping the
notices. That one obligation is real for a **binary**: BSD-3-Clause asks that a
binary distribution reproduce Blowfish's notice, so `NOTICE`, which
`make install` and the release tarballs ship, carries both.

## Data from elsewhere, compiled in

Two generated tables are compiled into every runtime, and their sources'
licences ask that a notice travel with a binary. Their full texts are in
`licenses/` and `gbasic --licenses` prints them:

- `src/unicode_case.h` and `src/term_widths.h`, from the **Unicode Character
  Database** 16.0.0: **Unicode License v3** (`licenses/Unicode-3.0.txt`).
- `src/ksyntax_themes.h`, KDE's 30 **syntax-highlighting themes**, in a build
  with libxml2: **MIT**, each theme's copyright line collected in
  `licenses/KDE-themes-MIT.txt`.

Both were compiled in before they were listed here; found 2026-12-05 while
deciding what `gbasic --licenses` must print for a program `gbasic --build`
makes, which carries the runtime whole.

## A program `gbasic --build` makes

It contains this runtime and the standard libraries it loads, so it is a
redistribution of everything above that this gbasic compiled in. Ship the text
`gbasic --licenses` prints with it. A library it loads from the system at run
time is not redistributed and is not listed (docs/aot_design.md §8).

## Code from elsewhere: Swagger UI

`stdlib/web/swagger-ui/` holds five files of swagger-ui-dist 5.35.0, unchanged
(`SOURCE` names the release and its tarball's sha256, `SHA256SUMS` each file's),
which `load web` serves for a server declaring `openapi: { ui: "/docs" }`. It is
not compiled into the binary; `make install` copies it beside the standard
libraries.

- Swagger UI: Copyright 2020-2021 SmartBear Software Inc., **Apache-2.0**
  (`LICENSE`, `NOTICE`).
- What its bundle holds, each notice in `swagger-ui-bundle.js.LICENSE.txt`:
  React and most others under **MIT**, ieee754 under **BSD-3-Clause**, and
  DOMPurify under **Apache-2.0 or MPL-2.0** (taken under Apache-2.0).

All permissive, and the notices travel with the files wherever they are
installed, which is what each licence asks. A program serving Swagger UI to
browsers is distributing those files, under those notices.

## Why there is only one license

Until 2026-09-27 ten libraries were **AGPL-3.0-or-later** with a commercial
license offered beside them: the spreadsheet-to-database pipeline (`grid`,
`consolidate`, `dbframe`) and the EDGAR securities suite (`edgar`,
`fundamentals`, `forensics`, `insiders`, `ownership`, `mdna`, `screener`).
They are Apache-2.0 now, and the split is retired rather than adjusted.

**Copyleft on a library in an interpreted language's standard library points the
wrong way.** gBASIC libraries *are* source, and `load grid` combines that source
into the caller's program with no LGPL-style linking exception. So a business
that cleaned a spreadsheet with `grid` inside a web application owed its
**entire application** under the AGPL — and nothing at the `load` site said so.
The dependency direction the old page checked (no Apache file may depend on an
AGPL one) was the easy half; the hazard ran from the user's program into the
library, which is the direction only the user can see.

Two things follow from removing it, and both are the point rather than a side
effect. Contributions no longer need a CLA — see below. And a reader no longer
has to work out which half of the standard library they are in.

## Installing and redistributing

`make install` places `LICENSE`, `NOTICE` and this page under
`$PREFIX/share/doc/gbasic`. Apache-2.0 asks you to keep the license and the
`NOTICE` text with any redistribution, and to state changes you made.

### Third-party code in the Linux downloads

~~The Linux `gbasic` links its optional libraries dynamically, from the
system.~~ **That was true until 2026-10-11 and is now only half true**, and the
half that changed creates an obligation that did not exist before. A build from
source still links everything dynamically, and redistributes nothing. **The
published tarballs no longer do**: `tools/build-release-tarball.sh` compiles
five things *into* `bin/gbasic`, so each download is a redistribution of each
of them.

| component | licence | why it is inside |
| --- | --- | --- |
| libxml2 | MIT | soname varies across distributions (`.so.2`, `.so.16` from 2.14) |
| zlib | Zlib | ditto in effect, and tiny |
| SQLite | public domain | removes a `DT_NEEDED` entry rather than adding one |
| yescrypt | BSD-2-Clause | libxcrypt's soname is `.so.1` on Debian, `.so.2` on RHEL |
| PCRE2 | BSD-3-Clause, with its binary-library exception | the regex engine, required, so the lean tier stays libc and libm (since 2026-11-03) |

libxml2's MIT licence and yescrypt's BSD-2 **both require their notice to
travel with a binary**, so every tarball now carries
`share/doc/gbasic/THIRD-PARTY-NOTICES.txt` with the version and full licence
text of each. The release build generates it from the sources it actually
compiled and **refuses to publish** an archive missing one — and it decides
which components need an entry by asking whether their symbols are *defined* in
the binary (we carry it) or *undefined* (the system supplies it), which is the
same line the licences draw. libcurl, libssl and libcrypto in the `-full` tier
stay dynamic and are deliberately absent from that file, with a check that they
have not quietly become static.

**Nothing non-compliant was published.** The static linking is committed and
unreleased; the 0.7.0 archives predate all of it. The reasoning is in
`docs/dependency_linking_design.md`.

### Third-party code in the Windows binary

The **Windows `gbasic.exe` links them statically** as well, and more of them,
so it contains:

- curl;
- OpenSSL's libcrypto (Apache-2.0);
- libxml2;
- SQLite;
- zlib;
- PCRE2 (BSD-3, since 2026-11-03; TRE with libsystre before);
- yescrypt;
- the mingw-w64 and GCC runtimes.

Each licence is permissive, and none is copyleft. **Each still asks that its
notice travel with the binary**, so every Windows package carries
`licenses/THIRD-PARTY-NOTICES.txt`, with the version and full licence text of
each component. `tools/make-notices.sh` generates it from the archives the
linker actually used. The build fails if one of those archives has no notice,
so the list cannot fall behind the binary. If you redistribute `gbasic.exe`,
keep that file with it.

## Contributing

See [`CONTRIBUTING.md`](CONTRIBUTING.md). Contributions are **inbound=outbound**:
you offer a change under Apache-2.0, the same license the file already carries,
and no separate agreement is needed. That is the Rust/Kubernetes/Go convention,
and it is possible here only because there is nothing left to sublicense.

## This is not legal advice

It is a description of intent by the copyright holder. If it matters to your
situation, read [`LICENSE`](LICENSE) and ask a lawyer.
