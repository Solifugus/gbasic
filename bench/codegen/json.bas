' JSON encoded and decoded (builtin-dominated)
rows = []
for i = 1 to 50000
    append(rows, { id: i, name: "n" + string(i), tags: ["a", "b"], ok: mod(i, 2) = 0 })
next
t = json_encode(rows)
back = decode(t)
print count(back)
