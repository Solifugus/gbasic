' A file into typed columns two ways, for the speed tier: `columns` in one
' call, `loop` as a program writes it with csv.records. Prints the rows read.
shape row
    id:number
    qty:number
    price:number
    day:date
end shape

program main(args)
    if args[1] = "columns" then
        c = csv.columns({file}args[0], row)
        print len(c.id)
    else
        c = { id: [], qty: [], price: [], day: [] }
        for each r in csv.records({file}args[0], row)
            append(c.id, r.id)
            append(c.qty, r.qty)
            append(c.price, r.price)
            append(c.day, r.day)
        next
        print len(c.id)
    end if
end program
