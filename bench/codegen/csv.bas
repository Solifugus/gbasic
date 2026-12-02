' CSV text parsed into records, then summed
lines = ["id,name,qty"]
for i = 1 to 100000
    append(lines, string(i) + ",item" + string(i) + "," + string(mod(i, 9)))
next
rows = csv.parse(join(lines, "\n"))
q = 0
for each r in rows
    q = q + number(r.qty)
end for
print q
