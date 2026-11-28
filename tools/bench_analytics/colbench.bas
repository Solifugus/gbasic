' The analytics tasks with columns (docs/columnar_analytics_design.md §8):
' csv.columns through a shape, a frame's brackets, column arithmetic, and
' frame.bas for grouping and joining. usage: gbasic colbench.bas ORDERS CUSTOMERS TASK
load frame

shape order
    id:number
    customer:number
    region:text
    day:text
    qty:number
    price:number
end shape

shape client
    id:number
    segment:text
end shape

function total(sub)
    return sum(sub.amount)
end function

function n_rows(sub)
    return len(sub.amount)
end function

program main(args)
    o = csv.columns({file}args[0], order)
    task = args[2]
    if task = "load" then
        print string(len(o.id)) + " rows"
        exit(0)
    end if
    o.amount = o.qty * o.price
    if task = "filter" then
        w = o[.region = "West", .qty >= 10]
        print string(len(w.id)) + " " + string(sum(w.amount))
    else if task = "group" then
        g = frame.sort_by(frame.summarize({ region: o.region, amount: o.amount }, "region", { n: n_rows, total: total }), "region")
        out = []
        for each r, i in g.region
            append(out, r + ":" + string(g.n[i]) + ":" + string(g.total[i]))
        next
        print join(out, " ")
    else if task = "bycust" then
        g = frame.summarize({ customer: o.customer, amount: o.amount }, "customer", { total: total })
        rows = sort(frame.to_rows(g), { by: ["total", "customer"], descending: ["total"] })
        out = []
        for i = 0 to 4
            append(out, string(rows[i].customer) + ":" + string(rows[i].total))
        next
        print join(out, " ")
    else if task = "top" then
        rows = sort(frame.to_rows({ id: o.id, amount: o.amount }), { by: ["amount", "id"], descending: ["amount"] })
        out = []
        for i = 0 to 9
            append(out, rows[i].id)
        next
        print join(out, " ")
    else if task = "join" then
        c = frame.rename(csv.columns({file}args[1], client), { id: "customer" })
        j = frame.join({ customer: o.customer, amount: o.amount }, c, "customer")
        g = frame.sort_by(frame.summarize(j, "segment", { total: total }), "segment")
        out = []
        for each s, i in g.segment
            append(out, s + ":" + string(g.total[i]))
        next
        print join(out, " ")
    else if task = "month" then
        m = []
        for each d in o.day
            append(m, left(d, 7))
        next
        g = frame.sort_by(frame.summarize({ month: m, amount: o.amount }, "month", { n: n_rows }), "month")
        print string(len(g.month)) + " " + string(g.n[0]) + " " + string(g.n[len(g.n) - 1])
    end if
end program
