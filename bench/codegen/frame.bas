' a frame summarized by group (stdlib/frame.bas over its native internals)
load frame

function total_amount(g)
    return sum(g.amount)
end function
s = 11
region = []
amount = []
for i = 1 to 200000
    s = mod(s * 1103515245 + 12345, 2147483648)
    append(region, "r" + string(mod(s, 50)))
    append(amount, mod(s, 1000) / 4)
next
df = { region: region, amount: amount }
out = frame.summarize(df, "region", { total: total_amount })
print count(out.region)
