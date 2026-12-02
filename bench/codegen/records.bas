' records made and their fields read and written
function run(n)
    rows = []
    for i = 1 to n
        append(rows, { id: i, qty: mod(i, 7), price: i / 10 })
    next
    total = 0
    for each r, i in rows
        r.qty = r.qty + 1
        rows[i] = r
        total = total + r.qty * r.price
    end for
    return round(total, 2)
end function
print run(300000)
