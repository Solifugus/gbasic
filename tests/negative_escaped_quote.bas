' A backslash written for a backslash, from C or Python: \" escapes the
' quote, the string runs on to line 7, and the error used to be there
' ("unexpected name, expecting then"). scifi-writer's findings, 2026-11-28.
x = "a"
if x = "\" then
    print 1
end if
y = "b"
print y
