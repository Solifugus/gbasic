' sorting numbers and records (builtin-dominated)
s = 7
xs = []
rows = []
for i = 1 to 300000
    s = mod(s * 1103515245 + 12345, 2147483648)
    append(xs, s)
    append(rows, { k: mod(s, 1000), v: i })
next
a = sort(xs)
b = sort(rows, { by: "k" })
print a[0]
print b[0].k
