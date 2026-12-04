' renamed before 1.0 (docs/compatibility_1_0.md §5.2 question 10): lines(f) is
' refused at the call, naming line_count
f = {file}"README.md"
n = lines(f)
print "not reached"
