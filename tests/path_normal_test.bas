' normal_path, is_absolute_path and same_path over a file of paths, three
' answers a path, for tests/path_normal_oracle.py to judge.
' usage: path_normal_test.bas PATHS CWD
program main(args)
    cwd = args[1]
    for each p in read_lines({file}args[0])
        n = normal_path(p)
        print n
        print string(is_absolute_path(p))
        ' the same file spelled absolutely, built here from the normal form
        whole = n if is_absolute_path(n) else join_path(cwd, n)
        print string(same_path(p, whole))
    next
end program
