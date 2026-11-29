#!/usr/bin/env python3
"""The cost oracle: prices each line tests/llm/cost_cases.bas printed from
its TEXT alone (the counts and the prices as written), with Python's decimal
module, and holds llm.cost's answer to it. The rule, from
docs/llm_design.md §11: unknown when tokens of a kind were used that the
price leaves out; otherwise the sum of count x price, divided by a million
once, rounded half-even to the currency's minor unit plus four guard digits
(docs/money_design.md). Prints a census and every difference; exits 1 on one.
usage: cost_oracle.py CASES_FILE MIN_CASES"""
import sys
from decimal import Decimal, ROUND_HALF_EVEN, getcontext

getcontext().prec = 60
MINOR = {"USD": 2, "JPY": 0, "BHD": 3, "EUR": 2}

def expected(cur, counts, prices):
    total = Decimal(0)
    for n, p in zip(counts, prices):
        if n == 0:
            continue
        if p == "-":
            return "unknown"
        total += Decimal(p) * n
    if all(p == "-" for p in prices):
        return "unknown"
    places = MINOR[cur] + 4
    q = (total / Decimal(1000000)).quantize(Decimal(1).scaleb(-places), rounding=ROUND_HALF_EVEN)
    return int(q.scaleb(places))

def rounded_per_kind(cur, counts, prices):
    """THE CONTROL: each kind's part rounded on its own, then added. It must
    disagree with llm.cost on some case, or the comparison could not tell
    "divided once" from this."""
    places = MINOR[cur] + 4
    unit = Decimal(1).scaleb(-places)
    total = Decimal(0)
    for n, p in zip(counts, prices):
        if n:
            total += (Decimal(p) * n / Decimal(1000000)).quantize(unit, rounding=ROUND_HALF_EVEN)
    return int(total.scaleb(places))

def got_value(text):
    if text == "unknown":
        return "unknown"
    whole, _, frac = text.partition(".")
    if frac.strip("0"):
        raise ValueError("a scaled answer with a fraction: " + text)
    return int(whole)

def main():
    lines = [l.split() for l in open(sys.argv[1]) if l.strip()]
    floor = int(sys.argv[2])
    bad = 0
    census = {"priced": 0, "unknown": 0, "rounded": 0, "control_differs": 0}
    for f in lines:
        cur, counts, prices, answer = f[0], [int(x) for x in f[1:5]], f[5:9], f[9]
        want = expected(cur, counts, prices)
        got = got_value(answer)
        if want == "unknown":
            census["unknown"] += 1
        else:
            census["priced"] += 1
            exact = sum(Decimal(p) * n for n, p in zip(counts, prices) if n) / Decimal(1000000)
            if exact != exact.quantize(Decimal(1).scaleb(-(MINOR[cur] + 4))):
                census["rounded"] += 1
            if rounded_per_kind(cur, counts, prices) != want:
                census["control_differs"] += 1
        if got != want:
            bad += 1
            if bad <= 10:
                print("DIFF", " ".join(f), "want", want)
    print("census", census)
    print(f"{len(lines)} cases, {bad} differences")
    if len(lines) < floor or census["priced"] < floor // 3 or census["rounded"] < floor // 10 or census["control_differs"] < floor // 20:
        print("under the floor")
        return 1
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
