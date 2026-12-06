' Top-level statements, no program block, built ahead of time
' (tests/run_aot.sh): the file's own list is compiled whole.
function double(n)
    return n * 2
end function

total = 0
for i = 1 to 10
    total = total + double(i)
next
print "total " + string(total)

n = 0
while n < 5
    n = n + 1
end while
print "while " + string(n)

k = 0
do
    k = k + 3
until k > 10
print "do " + string(k)

s = ""
for each w in ["a", "b", "c"]
    s = s + w
next
print "each " + s

if total > 100 then
    print "big"
else
    print "small"
end if
