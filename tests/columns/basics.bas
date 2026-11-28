' The packed column (docs/columnar_analytics_design.md §8, increment 1): every
' answer here worked by hand. An element reads back as exactly the value it was
' made from, so printing, indexing and looping cannot tell a column from an
' array; type() can.
q = column([1, 2, 3])
p = column([2.50, 10, 0.1])
print type(q)
print q
print len(q)
print q[1]
print [q[0], q[2]]

' --- elementwise, exactly as the operator ---------------------------------------
print q * p
print q + 1
print 10 - q
print q / 2
print q + q
print sum(q * p)
print sum(q)
print sum(p)
print mean(q)
print max(p)
print min(q)
print median(q)

' --- exact stays exact, double stays double ----------------------------------
c = column([3, 3.0, 3e0])
print [serialize(c[0]) = serialize(3), serialize(c[1]) = serialize(3.0), serialize(c[2]) = serialize(3e0)]
print sum(column([0.1, 0.2]))
print column([0.1, 0.2]) * 3

' --- absences ---------------------------------------------------------------------
u = column([1, unknown, 3])
print u
print u * 2
print unknown * q
print column([nothing, 2])

' --- text and booleans -----------------------------------------------------------
t = column(["a", "b", "a", unknown])
print t
print t[3]
print t + "!"
print column([true, false, nothing])
print column([])
print len(column([]))

' --- comparing, looping, converting ----------------------------------------------
print q = column([1, 2, 3])
print q != column([1, 2, 4])
print q = [1, 2, 3]
print array(q) = [1, 2, 3]
print type(array(q))
for each x, i in q
    print string(i) + ":" + string(x)
next
print json_encode(q)
print type(deserialize(serialize(q)))
print deserialize(serialize(q)) = [1, 2, 3]
print column(q) = q
if q then
    print "a column with elements is true"
end if
if not column([]) then
    print "an empty one is false"
end if

' --- a frame: a record of equal columns or arrays answers brackets (increment 2)
t = { region: column(["West", "East", "West", "West", unknown]), qty: column([12, 15, 3, 10, 20]), paid: [true, false, true, unknown, true] }
w = t[.region = "West", .qty >= 10]
print w
print type(w.region) + " " + type(w.qty) + " " + type(w.paid)
print t[.paid]
print t[not .paid]
print t[.qty > 10 or .region = "East"]
print t[.qty * 2 > 25]
print t[.region = "Nowhere"]
print t[.missing = 1]
print t{qty, paid}
print { a: column([1, 2]), b: [1] }["a"]

' --- refused, each saying why -----------------------------------------------------
function refusal(case_fn)
    on error goto next
    x = case_fn()
    e = error
    if not e then
        return "no refusal"
    end if
    return e.message
end function
function mixed()
    return column([1, "a"])
end function
print refusal(mixed)
function a_record()
    return column([{ a: 1 }])
end function
print refusal(a_record)
function not_array()
    return column(5)
end function
print refusal(not_array)
function changed()
    c2 = column([1, 2])
    c2[0] = 5
    return c2
end function
print refusal(changed)
function ordered()
    return column([1]) < column([2])
end function
print refusal(ordered)
function lengths()
    return column([1, 2]) + column([1, 2, 3])
end function
print refusal(lengths)
function with_array()
    return column([1, 2]) + [1, 2]
end function
print refusal(with_array)
function by_zero()
    return column([1, 2]) / column([1, 0])
end function
print refusal(by_zero)
function out_of_range()
    return q[3]
end function
print refusal(out_of_range)
function not_a_frame()
    return { a: column([1, 2]), b: [1] }[.a > 1]
end function
print refusal(not_a_frame)
