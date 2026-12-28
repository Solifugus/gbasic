#!/usr/bin/env python3
# The percent-encoding oracle. stdlib/oidc.bas carries its own encoder because
# gBASIC has none, so the thing being measured and the thing measuring it must
# not be the same code: every sample here is encoded by Python's
# urllib.parse.quote and compared with what tests/oidc/url_test.bas printed.
#
# The samples are chosen to cover the boundaries of RFC 3986 §2.3's unreserved
# set -- the characters either side of A-Z, a-z and 0-9, every reserved
# character, space, a NUL (a gBASIC string is counted bytes, so one is content),
# and text whose UTF-8 is more than one byte per character, which is where an
# encoder that reasons in characters rather than bytes goes wrong.
import json
import os
import random
import subprocess
import sys
from urllib.parse import quote


def samples():
    out = ["", "plain", "-._~", "ABCyz019",
           "@", "[", "`", "{", "/", ":", "?", "#", "[]", "!$&'()*+,;=",
           " ", "a b", "%", "%41", "+", "\x00", "a\x00b", "\x7f",
           "é", "héllo wörld", "日本語", "🔐", "ß", "Ω",
           "https://app.test/return?x=1&y=2", "a/b/c", "..", "a%2Fb"]
    rng = random.Random(20261227)
    alphabet = ("abcXYZ019-._~ %+/?#&=:@[]!$'()*,;" "éΩ日🔐\x00\x01\x7f\xff")
    for _ in range(200):
        n = rng.randrange(0, 12)
        out.append("".join(rng.choice(alphabet) for _ in range(n)))
    return out


def main(outdir, gbasic):
    os.makedirs(outdir, exist_ok=True)
    ss = samples()
    with open(os.path.join(outdir, "samples.json"), "w") as fh:
        json.dump(ss, fh)
    env = dict(os.environ, GBASIC_PATH="stdlib")
    r = subprocess.run([gbasic, "tests/oidc/url_test.bas", outdir],
                       capture_output=True, text=True, env=env, timeout=120)
    if r.returncode != 0:
        print(r.stdout[-2000:])
        print(r.stderr[-2000:], file=sys.stderr)
        return 2

    got = {}
    structure = []
    seen_structure = False
    for line in r.stdout.splitlines():
        if line == "STRUCTURE":
            seen_structure = True
            continue
        if seen_structure:
            structure.append(line)
            continue
        i, _, enc = line.partition("\t")
        got[int(i)] = enc

    bad = 0
    for i, s in enumerate(ss):
        want = quote(s, safe="")
        if i not in got:
            print(f"  FAIL sample {i} ({s!r}) printed nothing")
            bad += 1
        elif got[i] != want:
            print(f"  FAIL sample {i} ({s!r}): {got[i]!r} != {want!r}")
            bad += 1
    if bad == 0:
        print(f"  ok   {len(ss)} samples encoded exactly as urllib.parse.quote does")

    # The structure, read by hand from RFC 6749 §4.1.1 and RFC 7636 §4.3.
    want_first = ("https://issuer.test/authorize?tenant=a&response_type=code"
                  "&client_id=client%201"
                  "&redirect_uri=https%3A%2F%2Fapp.test%2Freturn%3Fx%3D1"
                  "&state=s-1&code_challenge=c-1&code_challenge_method=S256"
                  "&scope=openid%20email%20address&nonce=n-1")
    want_second = ("https://issuer.test/authorize?response_type=code"
                   "&client_id=client-1"
                   "&redirect_uri=https%3A%2F%2Fapp.test%2Freturn"
                   "&state=s-1&code_challenge=c-1&code_challenge_method=S256")
    for label, want, line in (("an endpoint that already has a query takes &",
                               want_first, structure[0] if structure else ""),
                              ("one that has none takes ?",
                               want_second, structure[1] if len(structure) > 1 else "")):
        if line == want:
            print(f"  ok   {label}")
        else:
            print(f"  FAIL {label}:\n         got  {line}\n         want {want}")
            bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
