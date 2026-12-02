' a library-heavy workload: 3000 postings to a double-entry ledger, then a
' trial balance (stdlib/accounting.bas)
load accounting

function post_one(lg, books, i)
    day {date}= "2026-04-01"
    when = day + mod(i, 28) * 1 day
    amount = {USD}"10.00" + {USD}"0.25" * mod(i, 40)
    return accounting.post(lg, accounting.entry(books, when, "sale " + string(i), [
        { account: "1000", debit: amount },
        { account: "4000", credit: amount }
    ]))
end function

books = accounting.chart([
    { code: "1000", name: "Cash", kind: "asset" },
    { code: "4000", name: "Fees", kind: "revenue" }
])
lg = accounting.ledger()
for i = 1 to 3000
    lg = post_one(lg, books, i)
next
tb = accounting.trial_balance(lg)
print count(tb.rows)
