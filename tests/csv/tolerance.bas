' run_csv.sh: what a file's header may get wrong by accident and still be
' read (docs/compatibility_1_0.md §5.2 question 4, ruled 2026-12-02), each
' said, 2133 -- and, beside each, the neighbour that is still refused.
load frame

shape item
    sku:text
    price:number
end shape

function read_all(label, text, options)
    on error goto refused
    rows = []
    for each r in csv.parse(text, options)
        append(rows, r)
    end for
    print label + ": " + string(rows)
    return nothing
refused:
    print label + ": RAISED " + error.message
    return nothing
end function

program main(args)
    ' a delimiter ending every line, as Excel writes: the unnamed column dropped
    x = read_all("trailing delimiter", "sku,price,\nA,1,\nB,2,\n", {})
    x = read_all("some lines without it", "sku,price,\nA,1\nB,2,\n", {})
    x = read_all("two of them", "sku,price,,\nA,1,,\n", {})
    ' ... but a value in it is a column that shifted
    x = read_all("a value in the unnamed column", "sku,price,\nA,1,\nB,2,oops\n", {})
    ' an unnamed column BEFORE a name is a header missing a word
    x = read_all("unnamed in the middle", "sku,,price\nA,x,1\n", {})
    ' names trimmed
    x = read_all("spaces around names", " sku ,price \nA,1\n", {})
    ' the same through a shape, and as columns
    for each r in csv.parse("SKU,Price ,\nA,1,\n", item)
        print "shaped: " + string(r)
    end for
    f = temp_file()
    written = write(f, "sku,price,\nA,1,\nB,2,\n")
    print "columns: " + string(csv.columns(f))
    gone = delete(f)

    ' frame: a shape's fields matched as a csv header's are
    df = { "SKU": ["A", "B"], "Price ": [1, 2] }
    print "conform: " + string(frame.conform(df, item))
    print "to_rows: " + string(frame.to_rows(df, item)[0])
    r = try frame.conform({ sku: ["A"], "Price": [1], "price ": [2] }, item)
    print "two columns for one field: " + error.message
end program
