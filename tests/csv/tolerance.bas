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
    ' A HEADER THAT NAMES NOTHING IS NOT A HEADER. The trim above can take every
    ' column, which left no names at all -- and no names reads as "no header
    ' given", so every width check was skipped and the data row came back as an
    ' ARRAY with ok true, two lines after the warning promised that a record
    ' with something in an unnamed column is refused. `sku,` refused the row and
    ' `,` did not, which is what makes it a defect rather than a rule.
    x = read_all("every column unnamed", ",\nx,y\n", {})
    x = read_all("three unnamed", ",,\nx,y,z\n", {})
    ' ...and a BLANK first line is not an unnamed header: blank lines are
    ' skipped, so the header is the first line that has anything on it. Here
    ' because the refusal above must not be mistaken for this.
    x = read_all("a blank line first", "\nx\ny\n", {})
    ' THE NEIGHBOUR, and the reason: one name left is enough to be a header, and
    ' then the row IS refused -- which is the behaviour the all-unnamed case now
    ' shares.
    x = read_all("one name left", "sku,\nA,oops\n", {})
    ' ...and `header: false` is how a file with no names is actually read.
    x = read_all("no header asked for", ",\nx,y\n", { header: false })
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
