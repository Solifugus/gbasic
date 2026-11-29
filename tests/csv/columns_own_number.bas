' A program's own `number` modifier answers a csv.columns number field, packed
' or not: the shortcut from a cell's bytes is taken only when no program's
' modifier could answer. usage: columns_own_number.bas DIR
modifier number for assign
    return 42
end modifier

shape justn
    n:number
end shape

program main(args)
    f{file}= join_path(args[0], "own.csv")
    write(f, "n\n1\n2.5\n7\n")
    print array(csv.columns(f, justn).n)
    print csv.columns(f, justn, { packed: false }).n
end program
