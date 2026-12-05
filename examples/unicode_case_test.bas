' Case is Unicode's (docs/compatibility_1_0.md §5.2 question 36, 2026-12-05):
' upper/lower use the full case mappings, {caseless} the full case folding.
' It was ASCII-only, non-ASCII passing through unchanged. More in
' tests/run_unicode_case.sh, which holds every codepoint to Python's.
print(upper("hello"))
print(lower("HELLO"))
print(upper("café"))
print(lower("CAFÉ"))
print(upper("Ω greek ß"))
name = "Bob"
if name {caseless}= "bob" then
    print("caseless ascii match")
end if
if "café" {caseless}= "CAFÉ" then
    print("non-ascii folded too")
end if
if "café" {caseless}= "cafe" then
    print("an accent is a different letter (should NOT print)")
end if
