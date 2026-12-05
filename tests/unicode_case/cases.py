"""The oracle for tests/run_unicode_case.sh: Python's str.upper, str.lower and
str.casefold, which follow the same Unicode data with the same one context
rule (Final_Sigma). Writes CASES (one string a line, then a tab, then its
casefold) and EXPECT (its upper and lower, a tab between), and prints a census:
how many cases there are and how many of them an ASCII-only fold gets wrong,
the control that the oracle can tell the old behaviour from the new.

    python3 -I tests/unicode_case/cases.py CASES EXPECT SEED"""
import random, sys, unicodedata

cases_path, expect_path, seed = sys.argv[1], sys.argv[2], int(sys.argv[3])
rnd = random.Random(seed)

def usable(c):
    o = ord(c)
    return not (0xD800 <= o <= 0xDFFF) and c not in '\n\r\t'

# every codepoint whose case changes, and a sample of the rest
changes, rest = [], []
for o in range(0x110000):
    c = chr(o)
    if not usable(c):
        continue
    if c.upper() != c or c.lower() != c or c.casefold() != c:
        changes.append(c)
    elif unicodedata.category(c) != 'Cn':
        rest.append(c)
singles = changes + rnd.sample(rest, 4000)

# random strings, sigma in every position, case-ignorables between letters
pool = (list('AaZz09 .,\'-') + ['Σ', 'σ', 'ς', 'ß', 'ẞ', 'İ', 'ı', 'ǅ', 'ﬃ', 'Ω', 'é', 'É',
        '́', '­', '’', 'Δ', 'δ', 'Я', 'я', 'Ꭰ', 'ꭰ', '𐐀', '𐐨', '1']
        + rnd.sample(changes, 200))
strings = [''.join(rnd.choice(pool) for _ in range(rnd.randint(1, 10))) for _ in range(3000)]

def ascii_upper(s):
    return ''.join(c.upper() if c < '\x80' else c for c in s)

def ascii_lower(s):
    return ''.join(c.lower() if c < '\x80' else c for c in s)

all_cases = singles + strings
differ = 0
with open(cases_path, 'w', encoding='utf-8', newline='\n') as cf, \
     open(expect_path, 'w', encoding='utf-8', newline='\n') as ef:
    for s in all_cases:
        cf.write(s + '\t' + s.casefold() + '\n')
        ef.write(s.upper() + '\t' + s.lower() + '\n')
        if s.upper() != ascii_upper(s) or s.lower() != ascii_lower(s):
            differ += 1
print('cases %d singles %d strings %d ascii_differs %d' % (len(all_cases), len(singles), len(strings), differ))
