' run_deprecated.sh: a function the program declares under a deprecated
' name is its own, and nothing is said of it.
function len(x)
    return 99
end function

program main(args)
    print len("abc")
end program
