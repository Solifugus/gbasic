' A variable holding a function wins too.
function elsewhere()
    return "a variable's function"
end function

program main(args)
    here = elsewhere
    print here()
end program
