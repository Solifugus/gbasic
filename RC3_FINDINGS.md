# gBASIC 1.0 RC3 findings for the main development session

**19 open findings** · 13 high, 5 medium, 1 low · 2026-12-25 · Linux x86-64
Baseline `v1.0.0-rc3` at `c47c46666a9ccc195001793456a6daf4e9d0c280`. Finding IDs match the original reports from the [independent bug hunt](docs/bug_hunt_brief.md). Severity and ordering are recommendations for Matthew's triage.

**Start with [11](#finding-11), [01](#finding-01) and [09–10](#finding-09).** These silently change currency identity, skip statements or substitute spreadsheet values. For release readiness, also prioritize [16–17](#finding-16) and [18](#finding-18). All four Linux runtime packages installed, yet compiled worker startup and one compiler installation failed.

## Suggested repair order

| Report | Severity | What happened |
| --- | --- | --- |
| [11 · Currency identity](#finding-11) | High | One PTS became one ABC in a fresh process. Adding another ABC returned 2. Registering both currencies exposed the conflict. |
| [01 · Source reader](#finding-01) | High | A NUL between statements let the first run alone. Both the check and interpreter exited 0. |
| [09 · Spreadsheet amount](#finding-09) | High | Adding a comma in the stored XML value changed 1250.5 to 1. |
| [10 · Spreadsheet lookup](#finding-10) | High | A damaged shared string index put a column heading into a data row. |
| [16 · Worker startup](#finding-16) | High | A compiled two-worker service exited 1 at its own readiness deadline. |
| [17 · Worker arguments](#finding-17) | High | Once running, compiled workers saw an interpreter flag and source path before their application argument. |
| [18 · AlmaLinux 10](#finding-18) | High for compiler users | The add-on requires development files for a feature explicitly disabled on that target. |
| [02 · Incomplete duration](#finding-02) | High | Typed text accepted an unfinished duration and discarded its last part. |
| [07 · Trailing input](#finding-07) | High | Both dialect readers lost a second value after a raw NUL. |
| [08 · CSV header](#finding-08) | High | A header with no names turned record mode into array mode. The warning promised refusal, yet the row reported success. |
| [13 · Money conversion](#finding-13) | High | An invalid six-byte field became 1.25 through money.of and typed CSV. |
| [14 · Number conversion](#finding-14) | High | The corresponding number conversion also accepted the prefix. |
| [15 · Duration scaling](#finding-15) | High | Halving 1,000,000,001 seconds rounded up, whereas halving 999,999,999 seconds raised the required error. |
| [03 · Calendar units](#finding-03) | Medium | Notation could write a week, month or year and then refused to read it. |
| [04 · Duration fields](#finding-04) | Medium | A round trip turned 24 hours into 1 day. Elapsed time stayed the same, but the hours field became 0. |
| [05 · JSON whitespace](#finding-05) | Medium | The strict reader accepted two extra whitespace characters. |
| [06 · JSON text](#finding-06) | Medium | The strict reader returned a string that failed valid_utf8. |
| [12 · Currency tags](#finding-12) | Medium | Notation emitted registered two-, four- and six-letter codes it could not read back. |
| [19 · MSIX version guard](#finding-19) | Low | The version block accepted a nonnumeric suffix. The real RC3 mapped to 1.0.0.3. |

## Related work

- **Data conversion.** Keep the two-process control in 11. A single process that knows both currencies misses the collision. For 13 and 14, exercise direct calls and both CSV storage modes. For 08, keep explicit `header: false` working.
- **Typed text.** Findings 02–04 share `stdlib/notation.bas`'s duration reader. Test malformed input, calendar units and individual fields. Total seconds cannot distinguish 24 hours from 1 day. Finding 12 concerns the same library's tag handling.
- **Decoders.** Findings 05–07 share parsing code. Keep strict JSON and the permissive dialect distinct. A raw NUL between values and an escaped NUL inside a string have different meanings.
- **Workers.** Retest 16 and 17 together. Getting the supervisor to start still leaves an argument check. Use the normal compiled launch without an environment override as the final startup test.

## Reading the evidence

Run individual examples from a built checkout root, following `AGENTS.md` and `CLAUDE.md`. Use the **Expected** sections for regression assertions. The output comments show what RC3 actually did, including the defects. Several controls intentionally exit nonzero. Each Bash example for 01–15 runs in its own subshell and temporary directory. The XLSX examples copy the existing fixture in memory.

The 53 invocations for 01–15 gave the same output and exit status on the checkout, private install, lean and full archives, RC3 packages for Ubuntu 24.04, Debian 13, AlmaLinux 10 and Fedora 42, and an earlier Ubuntu RC1 package. The 52 inputs accepted by `--check` also matched in compiled runs using `"$gb" --build FILE -o app` followed by `./app` inside the example subshell. The other input was a deliberate syntax error. These results include the wrong answers.

The separate worktree at `../gbasic-hunt-51/hunt/` contains the original reports, drivers, transcripts and `gbasic-1.0.0-rc3-testing.zip`. The local package builds are in `../gbasic-hunt-pkg/dist/`. No published download, live ODBC server or Windows installation was tested. Finding 19 covers a shell calculation only. No fixes or golden changes are included here.

## Finding 01

**A NUL between statements ends a successful run early** · High severity

**Expected**

Reject the damaged file with a location and nonzero status before executing any statement. A valid second line must run when the damage is removed.

docs/ai/UNLEARN.md describes the earlier silent truncation of top-level files as fixed. src/main.c:106–143 reads bytes, but src/lexer.c:7 treats the first zero byte as end of input. In this example no diagnostic reaches either CLI mode.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

python3 - <<'PY'
open('p.gbas','wb').write(b'print 1\n\x00print 2\n')
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '1\n'   stderr ''

cat >p.gbas <<'GBASIC'
print 1
@print 2
GBASIC
"$gb" --check p.gbas
# exit 1   stdout '{"severity":"error","code":"GB_DIAG_LEX_ERROR","subcode":0,"path":"p.gbas","start":{"line":2,"column":1},"end":{"line":2,"column":2},"message":"unexpected token"}\n'   stderr ''
"$gb" p.gbas
# exit 1   stdout ''   stderr 'syntax error at p.gbas:2:1: unexpected token\n'

cat >p.gbas <<'GBASIC'
print 1
print 2
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '1\n2\n'   stderr ''
)
```

Only a top-level file opened by the CLI was tested. No conclusion about the editor, REPL or library loader.

## Finding 02

**An unfinished duration gets a successful parse** · High severity

**Expected**

Return ok=false with a location for a dangling amount or a word with no amount. A complete second pair should add two hours. Otherwise hand-editing a time limit can silently shorten it or reset it to zero.

docs/reference.md describes notation.try_from_text as reporting malformed text. stdlib/notation.bas:705–735 processes pairs while two tokens remain and returns the accumulated duration even with a token left.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
load notation
print notation.try_from_text("{d{duration}:\"1 day 2\"}")
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{"ok":true,"value":{"d":1 day},"message":""}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
print notation.try_from_text("{d{duration}:\"x\"}")
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{"ok":true,"value":{"d":0 seconds},"message":""}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
print notation.try_from_text("{d{duration}:\"1 day 2 hours\"}")
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{"ok":true,"value":{"d":1 day 2 hours},"message":""}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
print notation.try_from_text("{d{duration}:\"1 dx\"}")
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{"ok":false,"value":nothing,"message":"notation: unknown duration unit \'dx\' at line 1, column 14"}\n'   stderr ''
)
```

Exercised a single duration field in a record, without testing all whitespace or plural forms.

## Finding 03

**Notation cannot read back a week, month or year** · Medium severity

**Expected**

Read each duration that the writer produced. A one-element array containing one week should survive a save and reload.

docs/reference.md lists seven duration units and describes notation as typed text for editing and reading back. stdlib/notation.bas:705–735 recognizes only days, hours, minutes and seconds.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
load notation
s = notation.to_text([1 week])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{duration}: [ "1 week" ]\n\n{"ok":false,"value":nothing,"message":"notation: unknown duration unit \'week\' at line 1, column 15"}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
s = notation.to_text([1 month])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{duration}: [ "1 month" ]\n\n{"ok":false,"value":nothing,"message":"notation: unknown duration unit \'month\' at line 1, column 15"}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
s = notation.to_text([1 year])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{duration}: [ "1 year" ]\n\n{"ok":false,"value":nothing,"message":"notation: unknown duration unit \'year\' at line 1, column 15"}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
s = notation.to_text([1 day])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{duration}: [ "1 day" ]\n\n{"ok":true,"value":[1 day],"message":""}\n'   stderr ''
)
```

Probed singular units in an array. This finding concerns outright refusal, separate from a change to the stored components.

## Finding 04

**Notation rewrites 24 hours as one day** · Medium severity

**Expected**

Keep the fields [0,24] after the round trip. There is no difference in elapsed time here, but reading the hours field after reload gives 0.

docs/reference.md says duration fields expose the stored components and specifically distinguishes 24 hours from 1 day when reading text. The library constructs the duration through arithmetic in stdlib/notation.bas:705–735. Comparing total seconds alone would miss the change.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
load notation
d = 24 hours
r = notation.from_text(notation.to_text([d]))[0]
print [d.days,d.hours,r.days,r.hours]
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '[0,24,1,0]\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
d = 23 hours
r = notation.from_text(notation.to_text([d]))[0]
print [d.days,d.hours,r.days,r.hours]
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '[0,23,0,23]\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
d = 1 day
r = notation.from_text(notation.to_text([d]))[0]
print [d.days,d.hours,r.days,r.hours]
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '[1,0,1,0]\n'   stderr ''
)
```

Observed component changes only. No claim about calendaring or elapsed time.

## Finding 05

**Strict JSON treats form feed and vertical tab as whitespace** · Medium severity

**Expected**

Refuse the extra bytes and identify their position. The JSON whitespace set is space, horizontal tab, LF and CR.

docs/reference.md promises RFC 8259 only for json_decode. src/eval.c:23328 uses isspace, which also consumes form feed and vertical tab in the C locale.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
print json_decode("0" + chr(12))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '0\n'   stderr ''

cat >p.gbas <<'GBASIC'
print json_decode("0" + chr(11))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '0\n'   stderr ''

cat >p.gbas <<'GBASIC'
print json_decode("0" + chr(9))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '0\n'   stderr ''

cat >p.gbas <<'GBASIC'
print json_decode("0" + chr(120))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout ''   stderr 'runtime error at p.gbas:1:1: json_decode: not JSON: text after the JSON value at byte 1\n'
)
```

Only trailing bytes in the C locale were replayed here. No change is assumed for the permissive dialect.

## Finding 06

**Strict JSON returns a string containing a lone Latin-1 byte** · Medium severity

**Expected**

The strict RFC 8259 reader should refuse an incomplete UTF-8 sequence in a JSON string. The UTF-8 spelling of é should decode to valid text.

docs/reference.md specifies RFC 8259 for json_decode and defines valid_utf8. The strict entry in src/eval.c:23998 checks raw NULs. The permissive reader has separate byte-preserving tests in tests/run_try_decode.sh. This report is specific to strict JSON exchanged as UTF-8.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
print valid_utf8(json_decode(from_bytes([34,233,34])))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout 'false\n'   stderr ''

cat >p.gbas <<'GBASIC'
print valid_utf8(json_decode(from_bytes([34,195,169,34])))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout 'true\n'   stderr ''

cat >p.gbas <<'GBASIC'
print valid_utf8(json_decode(from_bytes([34,9,34])))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout ''   stderr 'runtime error at p.gbas:1:1: json_decode: not JSON: unescaped control character at byte 2\n'
)
```

Tested byte input and the resulting string. No HTTP or third-party consumers were involved.

## Finding 07

**A NUL hides a second value from decode and try_decode** · High severity

**Expected**

Report trailing input. A NUL between two numbers is part of a counted string, and an extra value makes the document malformed.

docs/reference.md says decode raises on malformed input and try_decode reports the same failure as a value. The trailing-text tests in src/eval.c:23887 and 23976 stop at the first NUL. The strict reader separately checks the full byte length at 24000.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
s = "0" + chr(0) + "1"
print try_decode(s)
print decode(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{"ok":true,"value":0,"message":"","offset":0,"line":0,"column":0}\n0\n'   stderr ''

cat >p.gbas <<'GBASIC'
s = "0" + chr(32) + "1"
print try_decode(s)
print decode(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout '{"ok":false,"value":nothing,"message":"unexpected trailing text at byte 2","offset":2,"line":1,"column":3}\n'   stderr 'runtime error at p.gbas:3:1: decode error: unexpected trailing text at byte 2\n'

cat >p.gbas <<'GBASIC'
print json_decode("0" + chr(0) + "1")
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout ''   stderr 'runtime error at p.gbas:1:1: json_decode: not JSON: a NUL byte at byte 1; JSON text holds none\n'
)
```

Raw NUL between values only. Escaped NUL in a quoted string is a different input.

## Finding 08

**An entirely unnamed CSV header yields a successful array row** · High severity

**Expected**

Refuse the occupied unnamed columns. With a header enabled the element should be a record. An array is documented for header: false.

docs/reference.md describes warning 2133 and the refusal when an unnamed trailing column contains data. src/modules/csv.c:851–909 removes all empty names. csv_row_width at 983 treats zero names as no header, and csv_cursor_next then emits an array. The warning in the failing case promises the refusal.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
for each r, at in csv.parse(",\nx,y")
    print [r,at.ok]
next
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '[["x","y"],true]\n'   stderr 'warning: csv.parse: the header on line 1 ends with 2 unnamed columns (a delimiter ending the line); they are dropped, and a record with something there is refused at p.gbas:1:1 [2133]\n'

cat >p.gbas <<'GBASIC'
for each r, at in csv.parse("a,\nx,y")
    print [r,at.ok]
next
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout ''   stderr "warning: csv.parse: the header on line 1 ends with 1 unnamed column (a delimiter ending the line); it is dropped, and a record with something there is refused at p.gbas:1:1 [2133]\nruntime error at p.gbas:1:1: csv.parse: line 2 (record 1) has 'y' in column 2, which the header does not name\n"

cat >p.gbas <<'GBASIC'
for each r, at in csv.parse("a,b\nx,y")
    print [r,at.ok]
next
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '[{"a":"x","b":"y"},true]\n'   stderr ''

cat >p.gbas <<'GBASIC'
for each r, at in csv.parse("a,b\nx,y", {header: false})
    print [r,at.ok]
next
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '[["a","b"],true]\n[["x","y"],true]\n'   stderr ''
)
```

Tested csv.parse with the default problem policy. No claim about shaped input or column readers.

## Finding 09

**A thousands separator turns a spreadsheet amount of 1250.5 into 1** · High severity

**Expected**

Refuse a malformed numeric cell or report an unreadable value. Returning a normal number based only on the prefix changes a ledger amount.

docs/xlsx_design.md describes a clean error for invalid input. docs/xlsx_cookbook.md uses Ledger B2 as a numeric cell. A single comma is added to the stored value in the first example. src/modules/xlsx.c:654–660 falls back to strtod without checking where conversion stopped.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
c = xlsx.open("b.xlsx").cell("Ledger","B2")
print [c.kind,c.value]
GBASIC
python3 - "${gb%/*}/examples/fixtures/xlsx/basic.xlsx" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as f, zipfile.ZipFile('b.xlsx','w') as g:
    for k in f.namelist():
        b=f.read(k)
        if k=='xl/worksheets/sheet1.xml':
            assert b.count(b'1250.5')==1
            b=b.replace(b'1250.5',b'1,250.5')
        g.writestr(k,b)
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '["number",1]\n'   stderr ''

cat >p.gbas <<'GBASIC'
c = xlsx.open("b.xlsx").cell("Ledger","B2")
print [c.kind,c.value]
GBASIC
python3 - "${gb%/*}/examples/fixtures/xlsx/basic.xlsx" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as f, zipfile.ZipFile('b.xlsx','w') as g:
    for k in f.namelist():
        b=f.read(k)
        if k=='xl/worksheets/sheet1.xml':
            assert b.count(b'1250.5')==1
            b=b.replace(b'1250.5',b'1250.5')
        g.writestr(k,b)
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '["number",1250.5]\n'   stderr ''

cat >p.gbas <<'GBASIC'
c = xlsx.open("b.xlsx").cell("Ledger","B2")
print [c.kind,c.value]
GBASIC
python3 - "${gb%/*}/examples/fixtures/xlsx/basic.xlsx" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as f, zipfile.ZipFile('b.xlsx','w') as g:
    for k in f.namelist():
        b=f.read(k)
        if k=='xl/worksheets/sheet1.xml':
            assert b.count(b'1250.5')==1
            b=b.replace(b'1250.5',b'12O')
        g.writestr(k,b)
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '["number",12]\n'   stderr ''
)
```

Only the stored value returned by cell was measured. This changes the value in XML, not the display format. Formula recalculation and Excel repair were not tested.

## Finding 10

**An invalid shared string index returns a different cell’s text** · High severity

**Expected**

An unreadable index should yield an error or unknown, as an out-of-range index does. Selecting entry zero inserts the header Account in a data row.

Ledger A2 in examples/fixtures/xlsx/basic.xlsx holds index 2. The first input changes one byte. src/modules/xlsx.c:1030 reads the index via strtol without checking for digits. The control with index 0 identifies where the substituted text comes from.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
c = xlsx.open("b.xlsx").cell("Ledger","A2")
print [c.kind,c.value]
GBASIC
python3 - "${gb%/*}/examples/fixtures/xlsx/basic.xlsx" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as f, zipfile.ZipFile('b.xlsx','w') as g:
    for k in f.namelist():
        b=f.read(k)
        if k=='xl/worksheets/sheet1.xml':
            assert b.count(b'<v>2</v>')==1
            b=b.replace(b'<v>2</v>',b'<v>x</v>')
        g.writestr(k,b)
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '["text","Account"]\n'   stderr ''

cat >p.gbas <<'GBASIC'
c = xlsx.open("b.xlsx").cell("Ledger","A2")
print [c.kind,c.value]
GBASIC
python3 - "${gb%/*}/examples/fixtures/xlsx/basic.xlsx" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as f, zipfile.ZipFile('b.xlsx','w') as g:
    for k in f.namelist():
        b=f.read(k)
        if k=='xl/worksheets/sheet1.xml':
            assert b.count(b'<v>2</v>')==1
            b=b.replace(b'<v>2</v>',b'<v>2</v>')
        g.writestr(k,b)
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '["text","Opening & carry"]\n'   stderr ''

cat >p.gbas <<'GBASIC'
c = xlsx.open("b.xlsx").cell("Ledger","A2")
print [c.kind,c.value]
GBASIC
python3 - "${gb%/*}/examples/fixtures/xlsx/basic.xlsx" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as f, zipfile.ZipFile('b.xlsx','w') as g:
    for k in f.namelist():
        b=f.read(k)
        if k=='xl/worksheets/sheet1.xml':
            assert b.count(b'<v>2</v>')==1
            b=b.replace(b'<v>2</v>',b'<v>0</v>')
        g.writestr(k,b)
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '["text","Account"]\n'   stderr ''

cat >p.gbas <<'GBASIC'
c = xlsx.open("b.xlsx").cell("Ledger","A2")
print [c.kind,c.value]
GBASIC
python3 - "${gb%/*}/examples/fixtures/xlsx/basic.xlsx" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as f, zipfile.ZipFile('b.xlsx','w') as g:
    for k in f.namelist():
        b=f.read(k)
        if k=='xl/worksheets/sheet1.xml':
            assert b.count(b'<v>2</v>')==1
            b=b.replace(b'<v>2</v>',b'<v>999</v>')
        g.writestr(k,b)
PY
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '["text",unknown]\n'   stderr ''
)
```

Only shared string indexes on the Ledger sheet were read. Inline text cells have a different representation.

## Finding 11

**Deserialization silently adds points to a different currency** · High severity

**Expected**

A value written as PTS must not become ABC or add to it. Preserve currency identity or refuse the collision. Registering PTS alongside ABC in the reader gives the expected mixed-currency error.

docs/reference.md says money cannot be added across currencies and describes the numeric fallback for an unregistered code. docs/gsql_storage_design.md §3.3 specifies that fallback. The defect is the collision when that number already means something else. src/eval.c:21337–21356 keeps the writer’s numeric ID when alphabetic lookup fails. tests/serialize/serialize_test.bas:109–119 registers the incoming code on both sides.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >writer.gbas <<'GBASIC'
print money.register("PTS",0)
write("v",serialize(money.of("PTS","1")))
GBASIC
"$gb" --check writer.gbas
# exit 0   stdout ''   stderr ''
"$gb" writer.gbas
# exit 0   stdout '1000\n'   stderr ''

cat >reader.gbas <<'GBASIC'
print money.register("ABC",0)
v = deserialize(read("v"))
print money.currency(v)
print v + money.of("ABC","1")
GBASIC
"$gb" --check reader.gbas
# exit 0   stdout ''   stderr ''
"$gb" reader.gbas
# exit 0   stdout '1000\nABC\n2\n'   stderr ''

cat >reader.gbas <<'GBASIC'
print money.register("ABC",0)
print money.register("PTS",0)
v = deserialize(read("v"))
print money.currency(v)
print v + money.of("ABC","1")
GBASIC
"$gb" --check reader.gbas
# exit 0   stdout ''   stderr ''
"$gb" reader.gbas
# exit 1   stdout '1000\n1001\nPTS\n'   stderr 'runtime error at reader.gbas:5:9: cannot add money in different currencies (PTS and ABC)\n'
)
```

Two local programs exchanged a file written by the same build. No actor messaging, database files, v1 or v2 payloads were tested here.

## Finding 12

**Notation refuses its own registered currency tags outside three letters** · Medium severity

**Expected**

Read back the money value using the same registration in the same process. If the format intentionally excludes these codes, its writer should refuse to generate unreadable text.

docs/reference.md allows two to six uppercase letters in money.register. stdlib/notation.bas:696 only tries money.of for three letters. This uses no cross-process numeric IDs.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
load notation
money.register("MILE",0)
s = notation.to_text([money.of("MILE","2")])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{MILE}: [ "2" ]\n\n{"ok":false,"value":nothing,"message":"notation: unknown type tag \'MILE\' at line 1, column 11"}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
money.register("PT",0)
s = notation.to_text([money.of("PT","2")])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{PT}: [ "2" ]\n\n{"ok":false,"value":nothing,"message":"notation: unknown type tag \'PT\' at line 1, column 9"}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
money.register("POINTS",0)
s = notation.to_text([money.of("POINTS","2")])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{POINTS}: [ "2" ]\n\n{"ok":false,"value":nothing,"message":"notation: unknown type tag \'POINTS\' at line 1, column 13"}\n'   stderr ''

cat >p.gbas <<'GBASIC'
load notation
money.register("PTS",0)
s = notation.to_text([money.of("PTS","2")])
print s
print notation.try_from_text(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '{PTS}: [ "2" ]\n\n{"ok":true,"value":[2],"message":""}\n'   stderr ''
)
```

Tested four lengths with the same exponent. No currency retirement or re-registration was involved.

## Finding 13

**money.of silently stops at a NUL in a numeric field** · High severity

**Expected**

Refuse the malformed field just as when a space separates the final digit. The original input has six bytes. Taking only the first four changes the amount.

docs/csv_design.md §3 calls NUL content. docs/reference.md describes refusal on failed cell conversion. src/eval.c:7541 is the corresponding conversion check. The last program compares the raw field with a typed read and both column modes.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
s = "1.25" + chr(0) + "9"
print byte_count(s)
print money.text(money.of("USD",s))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '6\n1.250000\n'   stderr ''

cat >p.gbas <<'GBASIC'
s = "1.25 9"
print byte_count(s)
print money.text(money.of("USD",s))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout '6\n'   stderr 'runtime error at p.gbas:3:1: money text has trailing characters\n'

cat >p.gbas <<'GBASIC'
s = "1.259"
print byte_count(s)
print money.text(money.of("USD",s))
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '5\n1.259000\n'   stderr ''

cat >p.gbas <<'GBASIC'
shape payment
    amt:money(USD)
end shape
write("t.csv","amt\n1.25" + chr(0) + "9")
for each r in csv.records("t.csv")
    print byte_count(r.amt)
next
for each r in csv.records("t.csv",payment)
    print r.amt
next
for each packed in [true,false]
    f = csv.columns("t.csv",payment,{packed:packed})
    print f.amt[0]
next
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '6\n1.25\n1.25\n1.25\n'   stderr ''
)
```

Measured one decimal field and a one-column CSV. No driver, spreadsheet or external payment system was used.

## Finding 14

**number silently stops at a NUL in a numeric field** · High severity

**Expected**

Refuse the malformed field just as when a space separates the final digit. The original input has six bytes. Taking only the first four changes the amount.

docs/csv_design.md §3 calls NUL content. docs/reference.md describes refusal on failed cell conversion. src/eval.c:43332 is the corresponding conversion check. The last program compares the raw field with a typed read and both column modes.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
s = "1.25" + chr(0) + "9"
print byte_count(s)
print number(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '6\n1.25\n'   stderr ''

cat >p.gbas <<'GBASIC'
s = "1.25 9"
print byte_count(s)
print number(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout '6\n'   stderr 'runtime error at p.gbas:3:1: number conversion failed: invalid numeric string\n'

cat >p.gbas <<'GBASIC'
s = "1.259"
print byte_count(s)
print number(s)
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '5\n1.259\n'   stderr ''

cat >p.gbas <<'GBASIC'
shape payment
    amt:number
end shape
write("t.csv","amt\n1.25" + chr(0) + "9")
for each r in csv.records("t.csv")
    print byte_count(r.amt)
next
for each r in csv.records("t.csv",payment)
    print r.amt
next
for each packed in [true,false]
    f = csv.columns("t.csv",payment,{packed:packed})
    print f.amt[0]
next
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '6\n1.25\n1.25\n1.25\n'   stderr ''
)
```

Measured one decimal field and a one-column CSV. No driver, spreadsheet or external payment system was used.

## Finding 15

**Halving an odd duration silently rounds once the result reaches 500 million seconds** · High severity

**Expected**

Refuse a non-integral second. Half of 1000000001 is 500000000.5, exactly representable as a binary fraction. Doubling the returned duration adds a second to the original.

docs/reference.md under Duration algebra says scaling between whole seconds is refused. src/eval.c:49433 allows an error of 1e-9 times the result. That reaches half a second at this boundary.

**Reproduction and observed output**

```bash
(
set +e
gb="$PWD/gbasic"
work=$(mktemp -d) || exit 1
cd "$work" || exit 1
unset HOME GBASIC_PATH
export LC_ALL=C

cat >p.gbas <<'GBASIC'
print (1000000001 seconds) / 2
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '5787 days 53 minutes 21 seconds\n'   stderr ''

cat >p.gbas <<'GBASIC'
print (999999999 seconds) / 2
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 1   stdout ''   stderr 'runtime error at p.gbas:1:1: that duration would be 499999999.5 seconds, and a duration holds whole seconds; round the seconds first, such as (1 second) * round(n)\n'

cat >p.gbas <<'GBASIC'
print (1000000000 seconds) / 2
GBASIC
"$gb" --check p.gbas
# exit 0   stdout ''   stderr ''
"$gb" p.gbas
# exit 0   stdout '5787 days 53 minutes 20 seconds\n'   stderr ''
)
```

Positive fixed-length durations only. No calendar conversion, sleep or clock was involved.

## Finding 16

**Compiled web servers with two workers fail to start by default** · High severity

The compiled supervisor should start without a buffering override. Instead it exits 1 at its own readiness deadline. The run below used loopback with stdout captured and LLVM available. The same program reproduces 17.

From the checkout root, the original driver can exercise the current build directly.

```bash
python3 -u ../gbasic-hunt-51/hunt/workers.py ./gbasic
```

For a manual reproduction, use the following source in an empty temporary directory. Run the final command with output redirected so the port announcement cannot be mistaken for a readiness signal. On a working build the service remains running until stopped.

```bash
gb="$PWD/gbasic"
work=$(mktemp -d)
cd "$work" || exit 1
unset HOME GBASIC_PATH GBASIC_LINE_BUFFERED
cat >serve.gbas <<'GBASIC'
server demo(port:0, workers:2)
    get "/args"(req)
        return {body:encode(process.self().args)}
    end get
end server

program main(args)
    h = web.serve(demo)
end program
GBASIC
"$gb" --check serve.gbas
"$gb" --build serve.gbas -o site
./site north >server.out 2>server.err
echo "$?"
cat server.out server.err
```

The initial eight-second test was inconclusive. A fresh run waited for the supervisor to exit on its own. The Ubuntu 24.04 package produced the following output, with the interpreter and a line-buffered executable as controls.

```text
--check     exit 0, both streams empty
--build     exit 0, stdout empty
stderr      built site: 65 of 65 bodies compiled, 15 functions the program never names left interpreted
interpreter PORT 36167, GET /args 200, exit 0 after stop
GBASIC_LINE_BUFFERED=1  PORT 36333, GET /args 200, exit 0 after stop
./site north
stdout      PORT 35859
stderr      runtime error at /usr/share/gbasic/stdlib/web.bas:1695:13: serve: worker pool failed to start: worker did not report ready within 10s
exit 1
```

**Expected and scope**

The supervisor should receive READY from its children without an environment override. The reference sections on web.serve and --build describe a pool of copies of the program and a compiled executable that takes all flags as program arguments. stdlib/web.bas:1687 puts --line-buffered into the child command, but src/aot.c:335 reads GBASIC_LINE_BUFFERED from the environment. The worker prints READY at stdlib/web.bas:1848. The environment control changes startup on the same executable.

The checkout, private installation and all four locally built Linux packages reproduced this behavior. Ports and temporary paths vary. Only the loopback example was measured.

## Finding 17

**Compiled web workers see two extra arguments before the first application argument** · High severity

Use the program from [16](#finding-16). The same driver prints both response bodies. For manual testing, run the following commands one at a time from the temporary directory in 16. For each server, request `/args` on its announced loopback port from another terminal, then stop that server. The environment override lets the compiled workers get past startup.

```bash
"$gb" --line-buffered serve.gbas north
GBASIC_LINE_BUFFERED=1 ./site north
```

The first argument should be `north` in both workers. The Ubuntu 24.04 package produced these results.

```text
--check exit 0, both streams empty
--build exit 0, stdout empty
stderr  built site: 65 of 65 bodies compiled, 15 functions the program never names left interpreted
PORT 36167
GET /args 200 b'["north"]'
PORT 36333
GET /args 200 b'["--line-buffered","/tmp/tmp2ujv7yyp/serve.gbas","north"]'
```

**Expected and scope**

Both handlers should see just ["north"]. docs/reference.md describes spawning copies of the program. stdlib/web.bas:1686–1692 prepends the interpreter flag and the script path to every worker. The executable consumes neither, as described in docs/reference.md under --build.

The checkout, private installation and all four locally built Linux packages reproduced this behavior. Ports and temporary paths vary. Only the loopback example was measured.

## Finding 18

**AlmaLinux 10 installs gbasic but cannot resolve gbasic-build on the stock image** · High severity for compiler users

The runtime RPM installs and reports RC3. Users following its hint to install the compiler add-on encounter a missing dependency on the syntax highlighter.

### Reproduction

Run the first command at a clean checkout of c47c4666. The package tool uses a disposable build container. The remaining commands run only inside a new stock AlmaLinux 10 container with the local output mounted read-only.

```bash
TARGET=almalinux-10 tools/build-linux-package.sh
podman run --rm -v "$PWD/dist/almalinux-10:/pkgs:ro" docker.io/library/almalinux:10 bash -ec '
dnf repolist
rpm -qp --requires /pkgs/gbasic-build*.rpm
dnf -qy install /pkgs/gbasic-1*.rpm
gbasic --version
gbasic --doc notation.try_from_text
dnf -qy install /pkgs/gbasic-build*.rpm'
```

### Actual

The packaging tool exited 0. The last installation exited 1. The full package build (`../gbasic-hunt-51/hunt/logs/rpm.txt`) and full installation output (`../gbasic-hunt-51/hunt/logs/rpm-install.txt`) include all RPM dependencies. The installed package was built in a sibling worktree. rpm.sh (`../gbasic-hunt-51/hunt/rpm.sh`) preserves the exact container commands and kept the container alive for the control during the test. Relevant lines follow.

```text
KSyntaxHighlighting: left out for almalinux-10 on purpose (CRB/EPEL would make the package uninstallable)
qt source highlighting: NO (not linked; the terminal still highlights)
TRIED OK
repo id                          repo name
appstream                        AlmaLinux 10 - AppStream
baseos                           AlmaLinux 10 - BaseOS
crb                              AlmaLinux 10 - CRB
extras                           AlmaLinux 10 - Extras
kf6-syntax-highlighting-devel
gBASIC (Good BASIC) 1.0.0-rc3
Error:
 Problem: conflicting requests
  - nothing provides kf6-syntax-highlighting-devel needed by gbasic-build-1.0.0~rc3-1.x86_64 from @commandline
```

### Expected and control

The compiler add-on should omit dependencies of a feature excluded from this target. The runtime build gets KSYNTAX_AVAILABLE=0 in tools/build-linux-package.sh. The make invocation that collects flags for the development packages at lines 166–174 omits that override. The final install check tries only the runtime package.

The command above removes its disposable container on exit. To repeat the optional control, keep that container running or use the original driver. Run the following installation commands inside that container only. Enabling EPEL provided the missing dependency. alma-control.sh (`../gbasic-hunt-51/hunt/alma-control.sh`) ran the following steps with arith.gbas (`../gbasic-hunt-51/hunt/cases/arith.gbas`) in the working directory. The complete control log (`../gbasic-hunt-51/hunt/logs/alma-control.txt`) records the resulting program output.

```bash
dnf -qy install epel-release
dnf -qy install /pkgs/gbasic-build*.rpm
rpm -q kf6-syntax-highlighting-devel gbasic-build
gbasic --check arith.gbas
gbasic --build arith.gbas -o check
./check
```

```text
kf6-syntax-highlighting-devel-6.30.0-1.el10_3.x86_64
gbasic-build-1.0.0~rc3-1.x86_64
built check: 2 of 2 bodies compiled, 43 functions the program never names left interpreted
2
2024-02-29
2024-02-29 23:30:00
330
0.3
2.68
1
2
0.000003
[0.02,0.02,0.01]
0.05
```

All control commands exited 0. This was a locally built RC3 artifact on the cached AlmaLinux 10 image. I did not test a published RPM, a physical host, other Enterprise Linux variants or an earlier release of the add-on.

## Finding 19

**The MSIX version calculation accepts nonnumeric candidate suffixes** · Low severity

The real RC3 string gives the intended fourth number. The defect concerns a malformed future input at the release preparation step.

### Reproduction

Run `bash ../gbasic-hunt-51/hunt/check-version.sh` from the checkout root. The driver extracts the actual shell block from tools/build-msix.sh, supplies the two version variables the script sets before it, and prints the resulting version. The smallest failing suffix is a digit followed by a letter.

```bash
fragment="$(sed -n '/^version="${version%%-\*}"$/,/^msix_version=/p' tools/build-msix.sh)"
test -n "$fragment"
reported=1.0.0-rc3a version=1.0.0-rc3a bash -eu -c "$fragment"$'\n''echo "$msix_version"'
echo "$?"
```

```text
1.0.0.3a
0
```

The complete output (`../gbasic-hunt-51/hunt/logs/msix-version.txt`) includes the controls. RC3 yielded 1.0.0.3, rc98 yielded 1.0.0.98 and the final release yielded 1.0.0.99. The script refused rc99 with status 1 and also refused beta. It accepted rc0 as 1.0.0.0.

### Expected and scope

The script says only -rcN is understood, in the range rc1 through rc98. Both shell patterns use [0-9]*, which requires one digit followed by arbitrary characters. A malformed suffix should exit 1 here. The observed output has a letter in its fourth component.

Only the version calculation ran, under Linux Bash with synthetic version strings. No claim about what the earlier release checks, makeappx, a signing service or Windows would accept. No VM, signing or package creation was involved.
