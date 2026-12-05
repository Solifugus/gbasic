' Unicode case by hand (docs/compatibility_1_0.md §5.2 question 36): each line
' of tests/unicode_case/by_hand.out worked out from the Unicode tables, not
' from this build. Bytes are printed as hex where the point is a byte.
print upper("straße émile øyvind łucja ñandú")
print lower("ÉMILE ØYVIND ŁUCJA ΑΒΓ")
print lower("ΟΔΟΣ ΣΑΣ Σ Σ.")              ' a sigma ends a word: ς; alone: σ
print upper("ﬃ ǆ ŉ")                     ' one becomes three, a digraph, ʼN
print lower("İ")                          ' i and a combining dot above, no locale
x{uppered}= "café"
y{lowered}= "CAFÉ"
print x + " " + y
print "Émile" {caseless}= "émile"
print "STRASSE" {caseless}= "straße"
print "Émile" {caseless}= "Emile"          ' a different letter stays different
print "ﬁ" {caseless}= "FI"
' a byte that is not UTF-8 is kept as it is, beside the letters around it
bad = "a" + hex_decode("c3") + "b" + hex_decode("ff") + "é"
print hex_encode(upper(bad))
' an overlong form (C0 81 is not "A") is kept too, not re-encoded
print hex_encode(lower(hex_decode("c081") + "Q"))
' a NUL inside is content
print hex_encode(upper("a" + chr(0) + "ß"))
print len(upper("ß")) + len(lower("ẞ"))
