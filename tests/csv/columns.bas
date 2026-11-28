' csv.columns(f, [shape,] options): a file as a frame, a record of equal
' columns, in one call (docs/columnar_analytics_design.md §5 B). Every answer
' below is worked by hand from the text written here.
shape item
    sku:text
    qty:number
    price:money(USD)
    due:date
    note:text = "none"
end shape

function refusal(case_fn)
    on error goto next
    x = case_fn()
    e = error
    if not e then
        return "no refusal"
    end if
    return e.message
end function

dir = env("CSV_COLUMNS_DIR")

f{file}= dir + "/items.csv"
write(f, "sku,qty,price,due,extra\r\nA-1,3,2.50,2026-01-05,x\r\n\"B,2\",,10,2026-02-01,y\r\nC-3,7,0.99,,z\r\n")

' --- no shape: text, the header's names in its order --------------------------
t = csv.columns(f)
print keys(t)
print t.sku
print t.qty
print t.extra

' --- a shape: its fields in its order, each cell converted -------------------
' the file's `extra` has no field (warned once), `note` no column (its default)
on warning goto next
c = csv.columns(f, item)
if warning then
    print "warned: " + warning.message
end if
print keys(c)
print c.sku
print c.qty
print c.price
print c.due
print c.note
print type(c.qty[0]) + " " + type(c.price[0]) + " " + type(c.due[0])
print is_nothing(c.qty[1]) and is_nothing(c.due[2])

' --- the same answer as csv.records, gathered --------------------------------
skus = []
for each r in csv.records(f, item)
    append(skus, r.sku)
next
print skus = array(c.sku)

' --- packed: each column of numbers, text or booleans is a column (money and
' dates stay arrays until columns hold them); packed: false, arrays throughout
print type(c.sku) + " " + type(c.qty) + " " + type(c.price) + " " + type(c.due)
print type(t.sku)
a = csv.columns(f, item, { packed: false })
print type(a.sku) + " " + type(a.qty)
print a.qty = array(c.qty)

' --- names: for a file with no header ---------------------------------------
g{file}= dir + "/bare.csv"
write(g, "1,2\n3,4\n")
print csv.columns(g, { header: false, names: ["a", "b"] })

' --- an empty file -----------------------------------------------------------
e{file}= dir + "/empty.csv"
write(e, "")
print csv.columns(e)
print csv.columns(e, item)

' --- refused -------------------------------------------------------------------
function bad_cell()
    h{file}= env("CSV_COLUMNS_DIR") + "/bad.csv"
    write(h, "sku,qty,price,due\nA,1,1,2026-01-01\nB,many,1,2026-01-01\n")
    return csv.columns(h, item)
end function
print refusal(bad_cell)
function short_record()
    h{file}= env("CSV_COLUMNS_DIR") + "/short.csv"
    write(h, "a,b\n1,2\n3\n")
    return csv.columns(h)
end function
print refusal(short_record)
function deliver()
    return csv.columns({file}(env("CSV_COLUMNS_DIR") + "/bare.csv"), { header: false, names: ["a", "b"], problems: "deliver" })
end function
print refusal(deliver)
function no_names()
    return csv.columns({file}(env("CSV_COLUMNS_DIR") + "/bare.csv"), { header: false })
end function
print refusal(no_names)
function packed_word()
    return csv.columns({file}(env("CSV_COLUMNS_DIR") + "/bare.csv"), { header: false, names: ["a", "b"], packed: "yes" })
end function
print refusal(packed_word)
function packed_elsewhere()
    for each r in csv.records({file}(env("CSV_COLUMNS_DIR") + "/bare.csv"), { header: false, packed: true })
        print r
    next
    return nothing
end function
print refusal(packed_elsewhere)
function not_a_file()
    return csv.columns(5)
end function
print refusal(not_a_file)
