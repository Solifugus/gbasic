' join converts a simple value as string() does (2026-11-28), as + already
' makes text; an absence and anything with no one text are refused.
print join([1, 2.5, 1e20, 9007199254740993, 0.1 + 0.2], ", ")
print join(["id", 7, true, false, {date}"2026-11-28", 90 minutes, {USD}"12.5"], "|")
print join([], ",") + "<"
print join([3], ",")
print join([1, 2]) = join(["1", "2"])
print join(["a" + chr(0) + "b", 3], "-") = "a" + chr(0) + "b-3"
ids = [17, 4, 2026]
print "ids: " + join(ids, ", ")
for each x in [1, 2.5, true, {date}"2026-11-28", {USD}"3"]
    print join([x], "") = string(x)
next
