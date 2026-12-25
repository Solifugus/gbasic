#!/usr/bin/env bash
# Strict JSON serialization (json_encode / json_encodable).
#
# Two tiers:
#
#   * GOLDEN — examples/json_strict_test.bas against its .out (also run by
#     run_examples.sh). Pins the type mapping, the escaping, and the fact that the
#     native encode/decode dialect is UNCHANGED.
#   * STANDARDS PROOF — every JSON document json_encode emits is parsed by an
#     INDEPENDENT, standards-compliant parser (python3's json module). This is the
#     point of the suite: gBASIC's own `decode` deliberately accepts the historical
#     dialect (bare `nothing`/`unknown`), so round-tripping through it proves
#     nothing about standards compliance. The NAP-13 provider payloads are
#     re-validated the same way.
#
# Skips cleanly when python3 is unavailable (same policy as the webclient suite).
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
set -euo pipefail

cd "$(dirname "$0")/.."

make >/dev/null

stdout_file="$(mktemp)"
trap 'rm -f "$stdout_file"' EXIT

# --- Tier 1: golden ---------------------------------------------------------
if timeout 60 ./gbasic examples/json_strict_test.bas >"$stdout_file" 2>&1; then
    if diff -u examples/json_strict_test.out "$stdout_file"; then
        printf 'PASS examples/json_strict_test.bas\n'
    else
        printf 'FAIL examples/json_strict_test.bas (golden mismatch)\n'
        exit 1
    fi
else
    printf 'FAIL examples/json_strict_test.bas (exit %d)\n' "$?"
    cat "$stdout_file"
    exit 1
fi

# --- Tier 1b: strict means the RFC's bytes, not C's -----------------------------
# `json_decode` promises RFC 8259 and nothing else, and two of its decisions were
# the C library's rather than the RFC's (RC3 findings 05, 06):
#
#   isspace()  also accepts form feed and vertical tab, so `0\f` and `0\v`
#              decoded as 0 -- trailing bytes the RFC does not allow, accepted
#              silently, and locale-dependent besides
#   UTF-8      RFC 8259 says JSON text SHALL be encoded in UTF-8, and a lone
#              Latin-1 byte inside a string came back as a `string` that
#              valid_utf8 then called false: text that cannot be written back out
#
# The permissive dialect (`decode`/`try_decode`) is deliberately byte-preserving
# and is NOT changed: tests/run_try_decode.sh holds that half.
strict() { # label gbasic-expression want   ('REFUSE' to require a raise)
    local label=$1 expr=$2 want=$3 got
    printf 'print %s\n' "$expr" >"$stdout_file.bas"
    got=$(timeout 60 ./gbasic "$stdout_file.bas" 2>&1 </dev/null) || true
    if [ "$want" = REFUSE ]; then
        case "$got" in
            *"not JSON"*) printf 'PASS strict %-28s refused: %s\n' "$label" "${got##*not JSON: }" ;;
            *) printf 'FAIL strict %-28s (want a refusal, got <%s>)\n' "$label" "$got"; exit 1 ;;
        esac
    elif [ "$got" = "$want" ]; then
        printf 'PASS strict %-28s %s\n' "$label" "$got"
    else
        printf 'FAIL strict %-28s (want <%s>, got <%s>)\n' "$label" "$want" "$got"
        exit 1
    fi
}

# THE FOUR THE RFC ALLOWS, each as trailing whitespace after a complete value.
strict "trailing space"    'json_decode("0 ")'           0
strict "trailing tab"      'json_decode("0" + chr(9))'   0
strict "trailing LF"       'json_decode("0" + chr(10))'  0
strict "trailing CR"       'json_decode("0" + chr(13))'  0
# AND THE TWO IT DOES NOT, beside an ordinary trailing letter as the control:
# all three are text after the JSON value.
strict "trailing form feed" 'json_decode("0" + chr(12))'  REFUSE
strict "trailing vtab"      'json_decode("0" + chr(11))'  REFUSE
strict "trailing letter"    'json_decode("0" + chr(120))' REFUSE
# The same two LEADING, where they used to be skipped just as quietly.
strict "leading form feed"  'json_decode(chr(12) + "0")'  REFUSE
strict "leading space"      'json_decode(" 0")'           0

# UTF-8, which the RFC requires of the whole document. 233 alone is Latin-1 `é`;
# 195,169 is its UTF-8 spelling and must still read.
strict "a lone Latin-1 byte" 'json_decode(from_bytes([34,233,34]))'       REFUSE
strict "a cut-short sequence" 'json_decode(from_bytes([34,226,130,34]))'  REFUSE
strict "a bare continuation"  'json_decode(from_bytes([34,169,34]))'      REFUSE
strict "é in UTF-8"          'valid_utf8(json_decode(from_bytes([34,195,169,34])))' true
strict "and it is the é"     'byte_count(json_decode(from_bytes([34,195,169,34])))'  2
# Invalid UTF-8 OUTSIDE a string is refused for the same reason.
strict "an invalid byte outside" 'json_decode(from_bytes([91,233,93]))'   REFUSE
# THE CONTROL: ordinary documents still decode, or every refusal above is
# satisfied by a reader that refuses everything.
strict "CONTROL: an object"  'json_encode(json_decode("{\"a\":[1,2,null],\"b\":\"x\"}"))' '{"a":[1,2,null],"b":"x"}'
rm -f "$stdout_file.bas"

# --- Tier 2: independent standards proof ------------------------------------
if ! command -v python3 >/dev/null 2>&1; then
    printf 'SKIP standards proof (python3 not available)\n'
    exit 0
fi

# Only the emitted JSON documents are checked, not the human-readable report
# lines; the golden above pins those. A document is any line the strict encoder
# produced, which in this fixture is every line before the first "encodable ".
python3 - "$stdout_file" <<'PY'
import json, sys

path = sys.argv[1]
checked = 0
with open(path, encoding='utf-8') as fh:
    for lineno, line in enumerate(fh, 1):
        line = line.rstrip('\n')
        # The report tail is prose, not JSON documents.
        if line.startswith('encodable ') or line.startswith('encode ') \
           or line.startswith('decode ') or line.startswith('string '):
            continue
        if line == '':
            continue
        try:
            json.loads(line)
        except Exception as exc:
            print('FAIL line %d is not valid JSON: %s\n  %s' % (lineno, exc, line))
            sys.exit(1)
        checked += 1
print('PASS %d json_encode documents parsed by python3 json' % checked)
PY

# --- Tier 2b: NAP-13 provider payloads --------------------------------------
# Every request body the llm tool path puts on the wire must parse externally.
# `llm` loads `webclient`; without it the fixture cannot load, and "no provider
# payloads were emitted" would blame the encoder for an absent module.
. tests/build_has.sh
if ! build_has webclient; then
    printf 'SKIP llm provider payloads (this build has no webclient, which llm loads)\n'
    exit 0
fi
timeout 60 ./gbasic examples/llm_tools_test.bas 2>/dev/null | grep '^{' | python3 -c "
import json, sys
n = 0
for line in sys.stdin:
    line = line.strip()
    if not line.startswith('{'):
        continue
    n += 1
    try:
        json.loads(line)
    except Exception as exc:
        print('FAIL provider payload %d is not valid JSON: %s' % (n, exc))
        sys.exit(1)
if n == 0:
    print('FAIL no provider payloads were emitted')
    sys.exit(1)
print('PASS %d llm provider payloads parsed by python3 json' % n)
"
