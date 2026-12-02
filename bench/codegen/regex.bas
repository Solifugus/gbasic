' regular expressions over many lines
re = regex("([a-z]+)([0-9]+)")
n = 0
for i = 1 to 100000
    t = replace("abc" + string(i) + " def" + string(i * 3), re, "$2$1")
    if contains(t, "9abc") then
        n = n + 1
    end if
next
print n
