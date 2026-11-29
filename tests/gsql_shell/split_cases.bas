' For tests/gsql_shell/split_oracle.py: each text in the JSON file, and
' whether gsql_shell.is_ended finds it ended, one 0 or 1 a line.
' usage: gbasic split_cases.bas CASES.json
load gsql_shell
program main(args)
    for each t in decode(read({file}args[0]))
        if gsql_shell._is_ended(t) then
            print 1
        else
            print 0
        end if
    next
end program
