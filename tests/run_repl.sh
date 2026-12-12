#!/usr/bin/env bash
# GATE-LANE: serial -- drives a real pty whose fallback for a line printing no prompt is a quiet window, which is a guess about how fast the machine is
# The gBASIC prompt (src/repl.c over the session split in src/eval.c).
#
# WHY THIS SUITE IS SELF-CHECKING RATHER THAN A GOLDEN. Every defect a prompt
# can have produces an ORDINARY-LOOKING TRANSCRIPT. A session that quietly
# forgets its variables looks like a user who mistyped a name; a `run` that
# reuses the session prints a number that is merely one too large; a resident
# program that records the questions you asked still lists as a program and
# still runs. A golden would record any of those as expected output and defend
# it. So each tier states the answer it wants and prints `ok` or a MISMATCH
# naming both sides.
#
# THE LOAD-BEARING TIER IS QUESTION_NOT_PROGRAM (below). The tier that is NOT
# load-bearing, and says so, is `run` starting from a fresh session: that is the
# right semantics -- a program must begin the way it begins from a file -- and
# MEASURED, removing it leaves every check in this file green, because a line is
# recorded exactly when it ACTED, so every line that makes state is also in the
# program that remakes it. It is asserted against the SOURCE, with the reason
# written beside it, rather than by a check that would pass either way.
#
# WHY QUESTION_NOT_PROGRAM CARRIES THE LOAD. `sq(3)` at a prompt is an enquiry and
# `setup()` is an instruction, and the only thing that separates them is whether
# an answer came back -- so the recording decision is made AFTER the chunk runs.
# Get it wrong and `list` shows a program that still parses and still runs, one
# whose `run` merely warns about a discarded result. Asserted with its control:
# `print sq(3)`, which acts rather than answers, MUST be in the listing, or
# "questions are not recorded" is satisfied by recording nothing at all.
#
# CONTINUE_MESSAGES IS A TRIPWIRE. Deciding a line is unfinished is asked of the
# parser, not of a keyword table, and the answer is carried in two message
# texts. A rewording would cost the prompt its continuation SILENTLY -- a `for`
# loop would be reported as an error instead of waiting for `next` -- so the two
# wordings are asserted against what the binary actually emits.
. "$(dirname "$0")/portable.sh"   # GNU coreutils behaviour where the tools are BSD
. "$(dirname "$0")/premise.sh"
set -u

root="$(cd "$(dirname "$0")/.." && pwd)"
# The shared policy, not our own flags: run_valgrind_policy.sh fails any suite
# that types its own, because 35 suites each choosing a strictness by accident
# is the state that replaced.
. "$root/tests/valgrind_tier.sh"
GB="$root/gbasic"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
# EVERY SESSION THIS SUITE STARTS WRITES A CACHE FILE, and one that quits with
# unsaved work KEEPS it -- which is the feature, and which the tiers below
# assert. Pointed at the developer's own state directory they accumulate there:
# measured 2026-09-23, 5,721 of them, and the next time a person opened a prompt
# on this machine it greeted them with "5721 previous sessions ended without
# saving". A suite must not leave its droppings where the product
# will report them to a user. The cache tier still sets its own directory, on
# purpose, because it looks INSIDE it.
export GBASIC_SESSION_DIR="$work/sessions"
mkdir -p "$GBASIC_SESSION_DIR"

# What THIS binary on THIS platform can do (tests/build_has.sh): actors, a line
# editor and POSIX signals are each absent on Windows today, and a tier whose
# subject is absent says so by name rather than failing as if it were broken.
has_cap() { ( cd "$root" && . tests/build_has.sh && build_has "$1" ); }

pass=0; fail=0
check() {
    local label="$1" want="$2" got="$3"
    if [ "$want" = "$got" ]; then
        printf 'ok   %s\n' "$label"; pass=$((pass+1))
    else
        printf 'FAIL %s\n       want: %s\n       got:  %s\n' "$label" "$(printf '%s' "$want" | tr '\n' '|')" "$(printf '%s' "$got" | tr '\n' '|')"
        fail=$((fail+1))
    fi
}
contains() {
    local label="$1" needle="$2" hay="$3"
    case "$hay" in
        *"$needle"*) printf 'ok   %s\n' "$label"; pass=$((pass+1)) ;;
        *) printf 'FAIL %s\n       wanted to contain: %s\n       got:  %s\n' "$label" "$needle" "$(printf '%s' "$hay" | tr '\n' '|')"; fail=$((fail+1)) ;;
    esac
}
lacks() {
    local label="$1" needle="$2" hay="$3"
    case "$hay" in
        *"$needle"*) printf 'FAIL %s\n       must NOT contain: %s\n       got:  %s\n' "$label" "$needle" "$(printf '%s' "$hay" | tr '\n' '|')"; fail=$((fail+1)) ;;
        *) printf 'ok   %s\n' "$label"; pass=$((pass+1)) ;;
    esac
}
# Feed lines to a prompt and capture stdout (stderr separately where a tier
# needs it). Piped, so no banner and no prompts -- which is what makes these
# comparisons exact.
repl() { printf '%s' "$1" | "$GB" --repl 2>/dev/null; }
repl_err() { printf '%s' "$1" | "$GB" --repl 2>&1 >/dev/null; }

if [ ! -x "$GB" ]; then
    echo "SKIP run_repl.sh: no ./gbasic (run make first)"; exit 0
fi

echo "== PERSIST: one environment across lines =="
check "a variable outlives its line" "5" "$(repl 'x = 5
print x
quit
')"
check "a function outlives its line" "49" "$(repl 'function sq(n)
return n * n
end function
print sq(7)
quit
')"
# The reason a session accumulates its ROOT rather than replacing it per line:
# `load util` on one line has to find a library declared on an earlier one.
check "a library declared on an earlier line can be loaded on a later one" "hi from util" "$(repl 'library util
function greet()
return "hi from util"
end function
end library
load util
print util.greet()
quit
')"

echo
echo "== ECHO: a line that is not a statement is a question =="
check "arithmetic" "3" "$(repl '1 + 2
quit
')"
check "a string" "hi" "$(repl '"hi"
quit
')"
check "a bare name" "5" "$(repl 'x = 5
x
quit
')"
check "a builtin call" "3" "$(repl 'len("abc")
quit
')"
check "an expression with a trailing comment" "3" "$(repl "1 + 2 ' three
quit
")"
# THE CONTROL. Suppressing `nothing` is only meaningful beside a call that DOES
# answer -- without this line, a prompt that echoed nothing at all would pass.
check "a call that answers is echoed" "42" "$(repl 'function ret()
return 42
end function
ret()
quit
')"
check "a call that answers nothing is silent" "after" "$(repl 'function noop()
return nothing
end function
noop()
print "after"
quit
')"

echo
echo "== CONTINUE: an unfinished line asks for the rest =="
check "a block waits for its end" "1
2
3" "$(repl 'for i = 1 to 3
print i
next
quit
')"
check "a bracket waits for its close" "3" "$(repl 'print (1 +
2)
quit
')"
check "a nested block waits" "inner" "$(repl 'if true then
if true then
print "inner"
end if
end if
quit
')"
# A blank line SUBMITS an unfinished chunk. Without it a typo that merely looks
# unfinished would hold the prompt open with no way out but end-of-input, and
# the author would never see the diagnostic naming it.
out="$(repl_err 'print (1 +

print "after"
quit
')"
contains "a blank line forces the diagnostic out" "unclosed" "$out"
check "and the prompt carries on" "after" "$(repl 'print (1 +

print "after"
quit
')"

# A STRING IS THE THIRD UNFINISHED SHAPE, and until 2026-09-23 it was the one
# the prompt would not wait for. A file has always accepted a literal running
# across lines and `tutorial.md` teaches it, so the bench and the file
# disagreed on the one construct a beginner is most likely to try before
# committing it -- and it disagreed in the direction that reads as "you typed
# it wrong". The refusal comes from the LEXER, one stage before the parser
# would have asked for more, which is why the two bracket cases above never
# revealed it.
check "a quote waits for its partner" "Think of an animal,
and I will guess." "$(repl 'rules = "Think of an animal,
and I will guess."
print rules
quit
')"
# THE VALUE, not just the printing: the two lines are ONE string with a newline
# in it, which is what a reader building a prompt for a game needs.
check "and the newline is in the string" "true" "$(repl 'm = "a
b"
print len(m) = 3
quit
')"
# ASSERTED AS A DIFFERENCE against the file, because that is the claim -- the
# bench and the file now agree. Same two lines, same answer, neither route
# special-cased.
printf 'm = "a\nb"\nprint len(m)\n' > "$work/mls.bas"
check "the file and the prompt give the same string" "$("$GB" "$work/mls.bas" 2>&1)" "$(repl 'm = "a
b"
print len(m)
quit
')"
# THE ESCAPE, and it is the same one every other continuation has: a quote the
# author FORGOT rather than meant must not hold the prompt open with nothing to
# type that ends it. The cost is stated in src/repl.c and here -- a blank line
# inside a multi-line string submits the chunk instead of becoming a paragraph
# break -- and it is the rule brackets already follow.
out="$(repl_err 'print "oops

print "after"
quit
')"
contains "a blank line forces a forgotten quote out" "unterminated string" "$out"
check "and the prompt carries on after one" "after" "$(repl 'print "oops

print "after"
quit
')"
# THE CONTROL that keeps the whole tier from being satisfied by a lexer that
# never refuses anything: a backslash at the end of a line is NOT running out
# of input -- the input continues, the escape is simply not one gBASIC has --
# so it is still an error and must NOT put up `...`.
out="$(repl_err 'm = "abc\
print "after"
quit
')"
contains "a dangling escape is still refused" "unterminated escape sequence" "$out"

echo
echo "== CONTINUE_MESSAGES: the tripwire under that decision =="
# src/repl.c decides a chunk is unfinished by matching these two texts. Asserted
# against the BINARY, not against a copy of the string, so a rewording fails
# here rather than silently costing the prompt its continuation.
printf 'for i = 1 to 3\n' > "$work/block.bas"
contains "an unfinished block still says 'unexpected end of file'" \
    "unexpected end of file" "$("$GB" "$work/block.bas" 2>&1)"
printf 'print (1 +\n' > "$work/bracket.bas"
contains "an unfinished bracket still says \"unclosed '\"" \
    "unclosed '" "$("$GB" "$work/bracket.bas" 2>&1)"
# The third, and the one that comes from a DIFFERENT STAGE: the lexer, not the
# grammar. It is sound to read it as "give me the rest" because the lexer emits
# it at exactly one place -- having run off the end of its buffer with a string
# still open -- so a rewording here costs the prompt multi-line strings as
# silently as the other two cost it blocks and brackets.
printf 'print "oops\n' > "$work/quote.bas"
contains "an unfinished string still says 'unterminated string'" \
    "unterminated string" "$("$GB" "$work/quote.bas" 2>&1)"

echo
echo "== RUN / NEW =="
check "run replays the program" "1
1
1" "$(repl 'n = 0
n = n + 1
print n
run
run
quit
')"
check "new forgets the session" "" "$(repl 'a = 1
new
vars
quit
')"
check "new forgets the program" "" "$(repl 'a = 1
new
list
quit
')"
# The control: without `new`, both are still there.
check "and without new they are not forgotten" "a = 1" "$(repl 'a = 1
vars
quit
')"

# STRUCTURAL, AND THE REASON IS THE HONEST PART -- see the header. A behavioural
# check here would pass on a `run` that simply continued the session, so what is
# asserted is that the close is still there.
if grep -A4 'command_word(line, "run"' "$root/src/repl.c" | grep -q 'gb_session_close'; then
    printf 'ok   run closes the session before replaying (structural)\n'; pass=$((pass+1))
else
    printf 'FAIL run no longer closes the session before replaying -- the resident\n'
    printf '     program would run on top of whatever the prompt had already made\n'
    fail=$((fail+1))
fi

echo
echo "== QUESTION_NOT_PROGRAM: an answer is not source =="
prog="$(repl 'function sq(n)
return n * n
end function
sq(3)
print sq(4)
list
quit
')"
contains "a question was answered" "9" "$prog"
# PINNED WITH ITS NUMBER, and that is a correction: this check used to look for
# a bare "\nsq(3)" and `list` renders every entry as "  N  text", so the needle
# could never match and the check passed on ANY binary. Found 2026-09-23 by
# perturbing `gb_session_acted` to say every line acted -- `sq(3)` went into
# the listing and this tier stayed green, while the session-cache tier three
# hundred lines below caught it. The number is what makes it bite: a question
# recorded here does not merely add a line, it RENUMBERS the one after it.
lacks "the question is not in the listing" "  2  sq(3)" "$prog"
# THE CONTROL: a line that ACTS is recorded. Without it, recording nothing at
# all would satisfy the assertion above.
contains "a statement is in the listing" "  2  print sq(4)" "$prog"
# And the consequence the recording rule exists for: replaying the program must
# not produce a discarded-result warning about a question the user asked.
lacks "run does not warn about a recorded question" "is discarded" \
    "$(repl_err 'function sq(n)
return n * n
end function
sq(3)
run
quit
')"

echo
echo "== ACT_AND_ANSWER: MERELY is the load-bearing word =="
# The rule is that a line which ACTS is kept and one which MERELY ANSWERS is
# not, and the discriminator implemented read only the answer half:
# `append` and `write` act AND answer, so the array grew, the file was written,
# and NEITHER LINE was in `list`, in `save` or in what `run` replayed. The
# reference's own worked example of a KEPT call was `write(f, "hello")` -- the
# exact case that vanished.
#
# EVERY CHECK HERE IS A DIFFERENCE BETWEEN TWO LINES THAT BOTH ECHO, because a
# check on the acting line alone passes on a prompt that records everything and
# a check on the asking line alone passes on one that records nothing.
prog="$(repl 'nodes = []
append(nodes, 1)
append(nodes, 2)
count(nodes)
list
quit
')"
contains "a mutator that answers is in the listing" "  2  append(nodes, 1)" "$prog"
lacks "and the question beside it is not" "count(nodes)" "$prog"
# THE END-TO-END ONE, which is the shape the defect was reported as: a session
# that built a list and then ran its own program got an EMPTY list back, with
# nothing said at any point.
check "run rebuilds what the session built" "2" "$(repl 'nodes = []
append(nodes, 1)
append(nodes, 2)
run
print count(nodes)
quit
' | tail -1)"
# `save` is the sharp end: the count it reports is what the author is told they
# kept, and it said `saved 1 line` for a four-line session.
contains "save counts the acting lines" "saved 3 lines" "$(repl "nodes = []
append(nodes, 1)
append(nodes, 2)
save \"$work/saved.bas\"
quit
")"

# THE FILE FAMILY, and the reference's own example.
fprog="$(repl "f{file}= \"$work/act.txt\"
write(f, \"hello\")
read(f)
list
quit
")"
contains "write is in the listing" "  2  write(f," "$fprog"
lacks "and the read beside it is not" "read(f)" "$fprog"

# THE CONTROL THAT COSTS THE MOST TO GET WRONG, and the reason the flag is
# raised by the EVALUATOR rather than inferred from the shape of the text:
# almost every function in this stdlib builds its answer in a local `out = []`
# and appends to it. Counting those appends would make `stats.mean(xs)` a line
# of your program. What separates them is whose frame the name lives in.
lprog="$(repl 'function evens(xs)
out = []
for each x in xs
if mod(x, 2) = 0 then append(out, x)
end for
return out
end function
ys = [1, 2, 3, 4]
evens(ys)
list
quit
')"
contains "the function answered" "[2,4]" "$lprog"
lacks "a function appending to its OWN local is still a question" "evens(ys)" "$lprog"
# ... AND ITS OPPOSITE, which a call-depth rule would have missed: gBASIC has
# no closures, so assignment inside a function shadows -- but `append` resolves
# through the parent chain and mutates the global in place (measured). That one
# IS an act, and the answer it also gives does not make it a question.
gprog="$(repl 'g = [1]
function touch()
append(g, 2)
return "done"
end function
touch()
list
quit
')"
contains "the function answered too" "done" "$gprog"
contains "but reaching past its own frame is an act" "
  3  touch()" "$gprog"

# `sleep` AND `seed` ARE THE SAME SHAPE AND MUST AGREE. Both act and neither
# has a meaningful answer, and `sleep` used to return its own ARGUMENT -- not
# an answer, the caller already has it -- so the act/answer rule read it as a
# question and left it out of the program, while `seed` beside it was kept.
# Nothing chose that; one was instrumented and the other was not. `sleep`
# answers `nothing` now, which fixes both halves at once: the prompt stops
# printing a number nobody asked for, and the line is kept.
#
# ASSERTED AS THE PAIR, because either alone passes on the inconsistency: the
# point is that two calls of the same kind are treated the same way.
sprog="$(repl 'x = 1
seed(7)
sleep(0)
list
quit
')"
contains "seed is kept" "  2  seed(7)" "$sprog"
contains "and sleep beside it is kept too" "  3  sleep(0)" "$sprog"
# AND NEITHER PRINTS. Both used to answer their own argument, so `seed(7)`
# printed 7 and `sleep(0)` printed 0 at a prompt -- and it was the ANSWER that
# made the resident program drop `sleep`. Asserting the listing alone would
# pass on a build that still echoes them.
#
# LINE-EXACT, NOT A SUBSTRING WITH A LEADING NEWLINE. The first draft of these
# two used `lacks "\n7"`, which cannot match a `7` printed as the FIRST line --
# and it is the first line here, since `x = 1` prints nothing. Proven by the
# perturbation that puts the answers back: it reddened the listing checks and
# left both of these green. This file already records the same trap once (a
# `4` printed first, missed by a `lacks` on raw text); `grep -x` is the fix
# both times.
check "and seed prints nothing" "0" "$(printf '%s\n' "$sprog" | grep -cx '7')"
check "and sleep prints nothing" "0" "$(printf '%s\n' "$sprog" | grep -cx '0')"

# A NATIVE MODULE CALL IS AN ACT, deliberately coarser than the truth: nothing
# at the call site tells `sqlite.exec` from `sqlite.query`, and deciding per
# verb would need a table of every verb of every module -- one that rots
# silently, and whose rot looks exactly like the defect this closes. `?` is the
# author's spelling for the other answer, so the two are asserted TOGETHER or
# "modules are acts" would be satisfied by recording every line there is.
mprog="$(repl 'money.currency({USD}"1.00")
? money.currency({EUR}"1.00")
list
quit
')"
contains "both were answered" "EUR" "$mprog"
contains "a module call is kept" "  1  money.currency({USD}" "$mprog"
# COUNTED, not looked for: `?` takes a path through run_chunk that returns
# before the recording decision is reached at all, so "the `?` line is absent"
# is true of any binary and says nothing. What the pair is for is that EXACTLY
# ONE of two module calls was kept, which is false in both directions -- a
# prompt recording neither, and one recording both.
check "and exactly one of the two was kept" "1" \
    "$(printf '%s\n' "$mprog" | grep -c '^  [0-9]')"

echo
echo "== REDEFINE: at a prompt, typing it again is an edit =="
check "the new definition wins" "9
27" "$(repl 'function sq(n)
return n * n
end function
print sq(3)
function sq(n)
return n * n * n
end function
print sq(3)
quit
')"
# The listing keeps the declaration WHERE IT WAS: dropping and appending would
# move a function you just fixed to the bottom of a program you are reading.
check "and it is replaced in place" "9
  1  function sq(n)
     return n * n * n
     end function
  2  print sq(3)" "$(repl 'function sq(n)
return n * n
end function
print sq(3)
function sq(n)
return n * n * n
end function
list
quit
')"
# THE CONTROL. The relaxation is scoped to a session: in a FILE two definitions
# of one name are still refused, which is the rule run_scope.sh established and
# which this must not have weakened.
printf 'function sq(n)\nreturn 1\nend function\nfunction sq(n)\nreturn 2\nend function\nprint sq(1)\n' > "$work/twice.bas"
contains "a file with two definitions is still refused" "defined twice" \
    "$("$GB" "$work/twice.bas" 2>&1)"

# A SHAPE TOO (2026-11-29, Studio's live session): typed again, it replaces the
# earlier chunk's; what was made from the old one keeps it, and a lock names
# the new one. It was refused "declared twice", which a file still is.
check "a shape typed again replaces it, and the old record keeps its own" '{"b":2}
{"a":1}
{"b":5}' "$(repl 'shape s
a:number = 1
end shape
old = new s
shape s
b:number = 2
end shape
print new s
print old
x:s = { b: 5 }
print x
quit
')"
printf 'shape s\n    a:number = 1\nend shape\nshape s\n    b:number = 2\nend shape\n' > "$work/twice_shape.bas"
contains "a file declaring a shape twice is still refused" "declared twice" \
    "$("$GB" "$work/twice_shape.bas" 2>&1)"

# AN `sql` BLOCK ON AN EARLIER LINE'S DATABASE (2026-11-29, Studio's live
# session): the check that a block's database is declared was the file's, so a
# database on one prompt line and its queries on the next was refused. A block
# on a database no line declared still is.
if [ "$(printf 'load gsql\nprint "yes"\n' | GBASIC_PATH="$root/stdlib" "$GB" --repl 2>/dev/null)" != yes ]; then
    printf 'ok   SKIP sql-on-an-earlier-database (no G-SQL in this build)\n'; pass=$((pass+1))
else
    sqlout="$(printf 'load gsql\ndatabase d( file: "%s/repl_sql.gsql", create: true )\nsql q on d\nselect 41 + 1 as x\nend sql\nprint q.query()[0].x\nsql r on nosuch\nselect 2 as x\nend sql\nquit\n' "$work" \
        | GBASIC_PATH="$root/stdlib" "$GB" --repl 2>&1)"
    contains "an sql block finds the database an earlier line declared" "42" "$sqlout"
    contains "and one on a database no line declared is refused" "there is no \`database nosuch" "$sqlout"
fi

echo
echo "== ERRORS: a failed line does not end the session =="
check "after a runtime error" "alive" "$(repl 'print undefined_thing
print "alive"
quit
')"
check "after a parse error" "alive" "$(repl 'pritn "typo"
print "alive"
quit
')"
contains "the runtime error is reported" "undefined variable: undefined_thing" \
    "$(repl_err 'print undefined_thing
quit
')"
# A typo must be described as a typo. The prompt retries an unparseable line
# wrapped as `print (...)`; if that also fails, what gets reported is the
# ORIGINAL complaint and never the wrapper's.
# THE DISCRIMINATOR IS THE POSITION, not the words. The wrapper puts the typed
# text on its SECOND line and inside brackets, so it complains at 2:7 about a
# missing `)`; what was typed is at 1:7. Asserting only "unexpected STRING"
# would pass on either, since both say it -- measured, and the first draft of
# this tier did exactly that.
# AN ECHOED EXPRESSION REPORTS WHERE IT WAS, and the oracle is a FILE: the same
# line run from a file must name the same position. The echo path evaluates the
# expression directly and so skipped the stamp `eval_stmt` normally does, which
# reported every such error at 0:0 -- harmless for a one-line entry and wrong
# the moment a block is typed. Found by the book's Chapter 1 plan, reading the
# diagnostics a beginner meets on page three. Asserted as AGREEMENT, not as a
# literal, so it cannot be satisfied by both paths being wrong in the same way.
printf 'prnit("hello")\n' > "$work/pos.bas"
file_pos="$(printf '%s' "$("$GB" "$work/pos.bas" 2>&1)" | sed 's/.*pos\.bas//;s/: invalid.*//')"
prompt_pos="$(printf '%s' "$(repl_err 'prnit("hello")
quit
')" | sed 's/.*<prompt>//;s/: invalid.*//')"
check "an echoed expression names its position as a file does" "$file_pos" "$prompt_pos"
check "and that position is not 0:0" "0" "$(printf '%s' "$prompt_pos" | grep -c '^:0:0$')"

err="$(repl_err 'pritn "typo"
quit
')"
contains "a typo is reported where it was typed" "<prompt>:1:7" "$err"
lacks "and not where the prompt moved it to" "<prompt>:2:7" "$err"

# A QUESTION THAT IS NOT A STATEMENT IS RUN BY WRAPPING IT, and until the
# wrapper was given a LINE ORIGIN every diagnostic from one named a line the
# author never typed. `age > 12` is not a statement, so it runs as
# `print (\n age > 12\n)` and reported `<prompt>:2:5` -- line 2 of a buffer the
# author typed ONE line of. The echo path above was fixed in 27dd275; this
# path was not, and the two are different code.
#
# NO WRAPPER CAN FIX IT, which is why the fix is in the parser: `print (` is
# seven characters against the author's one, so keeping the text on line 1
# merely trades a wrong line for a column six to the right (MEASURED: 13 where
# the author typed 7). `gb_parse_at` numbers the opener line 0 instead.
#
# THE LINE IS THE LOAD-BEARING HALF, because it is the half that names
# something that does not exist. Asserted across several error shapes, since
# the first attempt at this fix was right for ONE of them -- `1/0` carries its
# own position on the operator node, so it read correctly while seven other
# shapes still said line 0.
for q in 'age > 12' 'undefined_fn()' '[1, 2][99]' 'sqrt("x")' 'len()'; do
    line="$(printf '%s' "$(repl_err "$q
quit
")" | sed -n '1s/.*<prompt>:\([0-9]*\):.*/\1/p')"
    check "a question reports the line it was typed on ($q)" "1" "$line"
done

# AND THE SAME FOR `?`, which takes a different path into the wrapper.
for q in '? age' '? sqrt("x")' '? {a: 1}.b'; do
    line="$(printf '%s' "$(repl_err "$q
quit
")" | sed -n '1s/.*<prompt>:\([0-9]*\):.*/\1/p')"
    check "and so does a ? question ($q)" "1" "$line"
done

# THE COLUMN IS A SEPARATE, SMALLER FAULT and needed its own fix: `?` used to
# be STRIPPED, which shifted every column one to the left -- and a column that
# is nearly right still reads as right, so nothing would ever have reported it.
# It is BLANKED now, so what the parser sees is the same width as what was
# typed. Asserted as AGREEMENT between the two spellings of one question,
# which is what the blanking buys and what no single-form check can see.
bare="$(printf '%s' "$(repl_err 'age > 12
quit
')" | sed -n '1s/.*<prompt>:\([0-9]*:[0-9]*\).*/\1/p')"
asked="$(printf '%s' "$(repl_err '? age > 12
quit
')" | sed -n '1s/.*<prompt>:\([0-9]*:[0-9]*\).*/\1/p')"
check "a ? question is located two columns right of the bare one" \
    "$(printf '%s:%s' "${bare%%:*}" "$(( ${bare##*:} + 2 ))")" "$asked"
# THE CONTROL on that: indenting must move it further still, or "two to the
# right" is satisfied by a constant nobody derived from the text.
indented="$(printf '%s' "$(repl_err '   ? age > 12
quit
')" | sed -n '1s/.*<prompt>:\([0-9]*:[0-9]*\).*/\1/p')"
check "and indenting it moves the column with it" \
    "$(printf '%s:%s' "${bare%%:*}" "$(( ${bare##*:} + 5 ))")" "$indented"

# THE ORACLE IS A FILE, for the shapes a file locates the same way. A binary
# operator carries its own position, so `print (age > 12)` in a file names the
# operator and the prompt must name it too, offset only by the 7 characters of
# `print (` the prompt does not make the author type. This is the check that
# cannot pass by both paths being wrong together.
printf 'print (age > 12)
' > "$work/qpos.bas"
fcol="$(printf '%s' "$("$GB" "$work/qpos.bas" 2>&1)" | sed -n '1s/.*qpos\.bas:1:\([0-9]*\).*/\1/p')"
check "and it agrees with the same expression in a file" \
    "$(( fcol - 7 ))" "${bare##*:}"

# WHAT THIS DOES *NOT* CLAIM, stated so nobody reads more into the tier than it
# proves: for an error a file blames on the whole STATEMENT (an undefined
# function, a bad builtin argument), a file says column 1 and the prompt names
# the failing construct instead -- the prompt is MORE precise, because the
# wrapper's synthetic `print` is located at its own expression. That is a
# deliberate difference, not agreement, and the coarser file behaviour is
# pre-existing and untouched here.
lacks "nor as a malformed print" 'expecting `)`' "$err"

echo
echo "== SAVE / LOAD =="
check "a saved program reloads and runs" "4
saved 5 lines to saved.bas
4" "$(cd "$work" && repl 'x = 2
function dbl(n)
return n * 2
end function
print dbl(x)
save "saved.bas"
new
load "saved.bas"
quit
')"
check "the saved file is the listing" "x = 2
function dbl(n)
return n * 2
end function
print dbl(x)" "$(cat "$work/saved.bas")"
# THE CONTROL that keeps `load "file"` from eating the language: a QUOTED
# argument is a file the prompt reads, a bare word is still gBASIC's own
# statement. Nothing else distinguishes them.
check "load with a bare name is still the gBASIC statement" "sqlite is loaded" \
    "$(repl 'load sqlite
print "sqlite is loaded"
quit
')"

echo
echo "== EXIT / QUIT =="
printf 'print "before"\nexit(3)\nprint "never"\n' | "$GB" --repl >/dev/null 2>&1
check "exit(n) leaves with n" "3" "$?"
printf 'print "a"\n' | "$GB" --repl >/dev/null 2>&1
check "end of input leaves with 0" "0" "$?"
# A session that saw a failure exits nonzero. Interactively nobody reads $?;
# piped, this is the difference between a script that worked and one that
# reported three errors and was taken for success.
printf 'print nosuchname\nprint "after"\nquit\n' | "$GB" --repl >/dev/null 2>&1
check "a session that failed leaves with 1" "1" "$?"
printf 'print nosuchname\nexit(0)\n' | "$GB" --repl >/dev/null 2>&1
check "and an explicit exit(n) still wins" "0" "$?"
check "quit stops reading" "a" "$(repl 'print "a"
quit
print "b"
')"

echo
echo "== PIPED: no prompt, no banner =="
# Load-bearing for every check above: a banner or a prompt on stdout would be in
# each of those comparisons. Asserted directly so the reason is visible.
check "piped output is exactly the program's" "5" "$(repl 'print 5
quit
')"
out="$(printf 'print 5\nquit\n' | GBASIC_REPL_PROMPT=1 "$GB" --repl 2>/dev/null)"
contains "and a prompt appears when asked for" "> " "$out"
contains "with a banner" "help" "$out"
check "no arguments is the prompt" "7" "$(printf 'print 7\nquit\n' | "$GB" 2>/dev/null)"
# A UTF-8 BYTE-ORDER MARK opening the stream is an encoding marker, not input:
# PowerShell puts one before everything it pipes to a native program. The
# command on the FIRST line is the case that failed (`quit` read as code, an
# exit of 1), so it is the subject, with the control that the line after it
# would have run. Measured on Windows 2026-10-04 (docs/windows_port_status.md §23).
bom_out="$(printf '\357\273\277quit\nprint 9\n' | "$GB" --repl 2>&1)"; bom_rc=$?
check "a byte-order mark does not hide the first line's command" "0" "$bom_rc"
lacks "and quit really stopped reading" "9" "$bom_out"
check "a byte-order mark before code is skipped too" "4" "$(printf '\357\273\277print 4\nquit\n' | "$GB" --repl 2>&1)"

echo
echo "== COMMANDS: what a curious person reaches for =="
check "? is BASIC's shorthand" "3" "$(repl '? 1 + 2
quit
')"
# And the reason `?` is a QUESTION rather than sugar for `print`: it is how you
# ask for a name a COMMAND would otherwise claim.
check "? reaches a name a command would claim" "5" "$(repl 'list = 5
? list
quit
')"

# `? x = 5` IS A QUESTION ABOUT x, NOT AN ASSIGNMENT TO IT. The two readings
# are both legal gBASIC -- `x = 5` is a perfectly good assignment -- so the
# ordinary path took it, acted, and answered nothing. THE REPORTED SYMPTOM WAS
# SILENCE AND THE REAL DAMAGE WAS THE WRITE: the reader asked whether x was 5
# and the prompt MADE it 5. The assignment is not recorded either, so the
# session and the resident program then disagree and `run` rebuilds a
# different x -- an ordinary-looking program that no longer matches the
# session it was typed in.
check "? with a comparison answers" "false" "$(repl 'x = 1
? x = 5
quit
')"
# THE LOAD-BEARING HALF. "It printed false" is satisfied by a prompt that
# answers AND assigns; only reading x back afterwards catches the write.
check "and does not assign" "false
1" "$(repl 'x = 1
? x = 5
? x
quit
')"
# THE CONTROL, without which the fix is indistinguishable from a prompt where
# assignment stopped working: the SAME text with no `?` must still assign, and
# must still be recorded as program text.
check "while the same line without ? still assigns" "5
  1  x = 1
  2  x = 5" "$(repl 'x = 1
x = 5
? x
list
quit
')"
# THE OTHER CONTROL: `?` must never cost a line that would otherwise have
# worked. A statement with no expression reading still runs as a statement.
check "? in front of a statement still runs it" "hi" "$(repl '? print "hi"
quit
')"
check "? answers a comparison of two names" "true" "$(repl 'age = 13
? age > 12
quit
')"
check "list names one declaration" "  1  function sq(n)
     return n*n
     end function" "$(repl 'function sq(n)
return n*n
end function
function dbl(n)
return n*2
end function
list sq
quit
')"
check "delete by the number list shows" "3
  1  x = 1
  2  print 3" "$(repl 'x = 1
y = 2
print 3
delete 2
list
quit
')"
check "delete by declaration name" "  1  x = 1" "$(repl 'x = 1
function sq(n)
return n*n
end function
delete sq
list
quit
')"
# A delete that matched nothing SAYS SO. Silently doing nothing is the
# commonest way a delete command lies, and the listing afterwards looks
# perfectly ordinary.
contains "a delete that matches nothing says so" "nothing to delete: 9" \
    "$(repl_err 'x = 1
delete 9
quit
')"
contains "cls clears the screen" "$(printf '\033[H\033[2J')" "$(repl 'cls
quit
')"
# THE CONTROL ON EVERY COMMAND ABOVE: a command name is only a command as a
# WHOLE WORD. Without the delimiter rule, declaring `function run()` would make
# the author's own function unreachable -- and `list` was reported as a syntax
# error about a missing LPAREN, which names neither the command nor the call.
# A NAME THAT MERELY STARTS WITH A COMMAND WORD IS NOT THAT COMMAND. Without
# the delimiter, a variable called `listing` is read as `list ing` and answers
# "nothing named 'ing' in the program" -- a puzzle about a program the author
# never mentioned. `run()` does NOT catch this, because the parenthesis already
# makes its argument non-empty; only a command that TAKES an argument can be
# fooled, which is why the case is spelled with `list`.
check "a name that starts with a command word is a name" "7" "$(repl 'listing = 7
listing
quit
')"
check "run() is still the author's own function" "called" "$(repl 'function run()
return "called"
end function
print run()
quit
')"

echo
echo "== SESSION CACHE: there is always a file =="
# What you type is written to a cache file as you go. Two things come of it, and
# the second is what motivated it: `spawn` needs a SOURCE FILE to re-exec (the
# child re-parses it) and a session had none, and a killed session used to lose
# everything typed.
cache="$work/state"
rm -rf "$cache"; mkdir -p "$cache"
cached() { printf '%s' "$1" | GBASIC_SESSION_DIR="$cache" "$GB" --repl 2>&1; }
# BOUNDED, because the spawn tier below WAITS FOR A REPLY: if the child never
# starts, `receive()` blocks and the suite does not fail, it HANGS -- the third
# way this gate can go quiet, and the one run_string_nul.sh already had to
# defend against. -k because the interpreter installs a SIGTERM handler for pool
# drain, and a bound that might not fire is not a bound.
cached_bounded() { printf '%s' "$2" | GBASIC_SESSION_DIR="$cache" timeout -k 5 "$1" "$GB" --repl 2>&1; }

# The cache holds the PROGRAM, not the transcript -- the same rule `list` and
# `save` follow. A question is not program text, and the literal transcript is
# what history is for.
# A LIVE SESSION IS DRIVEN THROUGH A COPROCESS, which is an ordinary pipe. It was
# a `mkfifo` FIFO, and a native Windows program reads NOTHING from an MSYS2 FIFO
# (measured: no output even after the writer closed) -- so on Windows every tier
# below was a session that never received a line. A pipe works on both.
# The cache is found by GLOB, not `session-$!.bas`: gBASIC names it with its own
# pid, which under MSYS2 is not the pid the shell reports.
coproc CSESS { GBASIC_SESSION_DIR="$cache" exec "$GB" --repl >/dev/null 2>&1; }
cpid=$CSESS_PID
exec 4>&"${CSESS[1]}"
# `dbl(x)` and not `1 + 1`: a bare call PARSES, so it is the recording rule's
# real subject -- `1 + 1` does not parse at all and takes the wrapper path,
# which records nothing either way, so a check using it is vacuous. Measured:
# with the rule removed it stayed green.
printf 'x = 2\nfunction dbl(n)\nreturn n*2\nend function\nprint dbl(x)\ndbl(x)\n' >&4
wait_for_cache() { local i=0; while [ "$i" -lt 100 ]; do
    for f in "$cache"/session-*.bas; do [ -s "$f" ] && return 0; done
    sleep 0.1; i=$((i+1)); done; return 1; }
wait_for_cache || true
sleep 0.5
live="$(cat "$cache"/session-*.bas 2>/dev/null)"
check "the cache holds the program while you type" "x = 2
function dbl(n)
return n*2
end function
print dbl(x)" "$live"
lacks "and not the questions asked along the way" "
dbl(x)" "$live"
# Owner-only is a MODE here, and a mode means nothing where the filesystem does
# not keep one (Windows: ACLs, and MSYS2 shows the file -rw-r--r--). Asked of the
# filesystem first -- can a file be made 600 at all? -- and skipped by name if not.
modes_kept() { local f="$work/.modeprobe"; : > "$f"; chmod 600 "$f" 2>/dev/null
    local m; m="$(ls -l "$f" | awk '{print $1}')"; rm -f "$f"; [ "$m" = "-rw-------" ]; }
if modes_kept; then
    check "and only its owner can read it" "-rw-------" \
        "$(ls -l "$cache"/session-*.bas 2>/dev/null | head -1 | awk '{print $1}')"
else
    printf 'ok   SKIP owner-only cache file (this filesystem keeps no Unix modes)\n'; pass=$((pass+1))
fi

# SIGKILL: the case the whole thing exists for.
kill -9 "$cpid" 2>/dev/null; wait "$cpid" 2>/dev/null
exec 4>&-
check "a killed session leaves its program behind" "1" \
    "$(ls "$cache" 2>/dev/null | grep -c '^session-')"
contains "the next session says so" "ended without saving" \
    "$(printf 'quit\n' | GBASIC_SESSION_DIR="$cache" GBASIC_REPL_PROMPT=1 "$GB" --repl 2>&1)"

# RECOVER RESTORES, AND DOES NOT RUN. Asserted as a DIFFERENCE, because "the
# program came back" is equally satisfied by a recovery that executed it -- and
# executing yesterday's half-finished work on someone's behalf is the one
# behaviour here that could destroy something.
rec="$(cached 'recover
list
quit
')"
contains "recover brings the program back" "print dbl(x)" "$rec"
# AS THE ENTRIES IT WAS, not as one blob. Recorded whole, a recovered ten-line
# program came back as ONE numbered entry, so `delete 1` removed all of it and
# `list` numbered only the first line -- reported by the book's Chapter 1 plan,
# which had to warn readers off `delete` after `recover`. The load-bearing half
# is the DELETE: a listing that merely looks right is satisfied by numbering
# that lies, and only removing one entry proves the boundaries are real.
made="$(printf '%s\n' "$rec" | grep -cE '^ *[0-9]+  ')"
check "restored as the entries it was, not one blob" "3" "$made"
# and a multi-line declaration stays ONE entry, or the split has gone the other
# way and cut a function into its lines.
contains "a block is still one entry" "  2  function dbl(n)" "$rec"
# Asserted against the OUTPUT LINES. A `lacks` on the raw text missed it: with
# recovery made to run the program the `4` lands as the FIRST thing printed, so
# a needle written with a leading newline never matched. Third time in this file
# that a contains/lacks wanted a line-exact match instead.
check "and does not run it" "" "$(printf '%s\n' "$rec" | grep -x '4')"
check "and recovering consumes it" "0" \
    "$(ls "$cache" 2>/dev/null | grep -c '^session-')"
# ... with the control that `run` DOES produce the answer, or "does not run" is
# satisfied by a recovery that brought back nothing at all. A fresh orphan is
# made the same way -- by killing a session -- rather than by writing the file
# by hand, which would test the reader and not the thing that writes it.
make_orphan() {   # a coprocess, as above: a pipe a native program can read
    coproc OSESS { GBASIC_SESSION_DIR="$cache" exec "$GB" --repl >/dev/null 2>&1; }
    local p=$OSESS_PID
    exec 5>&"${OSESS[1]}"
    printf '%s' "$1" >&5
    wait_for_cache || true
    sleep 0.3
    kill -9 "$p" 2>/dev/null; wait "$p" 2>/dev/null
    exec 5>&-
}
make_orphan 'x = 2
function dbl(n)
return n*2
end function
print dbl(x)
'
rec2="$(cached 'recover
run
quit
')"
contains "run then produces its answer" "4" "$rec2"

# Leaving deliberately with unsaved work keeps it too: that loses the program
# just as completely as a crash, and is the commoner way to lose it.
rm -rf "$cache"; mkdir -p "$cache"
cached 'y = 9
quit
' >/dev/null
check "quitting with unsaved work keeps it" "1" \
    "$(ls "$cache" 2>/dev/null | grep -c '^session-')"
# THE CONTROL: having saved, there is nothing to warn about, so the next start
# must be silent -- a notice that fires every time is one nobody reads.
rm -rf "$cache"; mkdir -p "$cache"
cached "z = 1
save \"$work/kept.bas\"
quit
" >/dev/null
check "and after save it does not" "0" \
    "$(ls "$cache" 2>/dev/null | grep -c '^session-')"

# `discard` is the other answer to the notice.
rm -rf "$cache"; mkdir -p "$cache"
cached 'w = 1
quit
' >/dev/null
cached 'discard
quit
' >/dev/null
check "discard forgets it" "0" "$(ls "$cache" 2>/dev/null | grep -c '^session-')"

echo
echo "== SPAWN: the cache is the file a child re-execs =="
# A spawned actor is fork+exec and the child re-parses the SOURCE FILE, so a
# session had nothing for a child to run -- docs/multiprocessing_design.md §3
# predicted this would need "a clear error at spawn", and nothing could reach
# the case until the prompt existed. The cache dissolves it: there IS a file.
if ! has_cap actors; then
    printf 'ok   SKIP spawn tier (actors are not available on this platform)\n'; pass=$((pass+1))
else
rm -rf "$cache"; mkdir -p "$cache"
# THE CHILD MUST PROVE IT RAN. A weak version of this check -- `print "spawn
# works"` on the line after the spawn -- passes on the REFUSAL too, because the
# session survives an error and runs the next line either way; measured, it did.
# So the assertion is a REPLY that only a real child process can send.
contains "spawn works at the prompt" "A got: hello" "$(cached_bounded 30 'function worker(parent, name)
msg = receive()
send(parent, name + " got: " + msg)
end function
me = self()
a = spawn worker(me, "A")
send(a, "hello")
print(receive())
quit
')"
# AND THE REFUSAL IS STILL THERE as the fallback, for a machine with nowhere to
# write a cache. Without this the error would have become unreachable and would
# rot; with it, both the ordinary path and the fallback are asserted.
# A directory UNDER A REGULAR FILE cannot be created anywhere. (/proc/... could
# not be on Linux, but MSYS2 rewrites that to C:/msys64/proc/..., which Windows
# happily creates -- so there the cache existed and the spawn simply worked.)
: > "$work/not_a_dir"
nofile="$(printf 'function worker()
return 1
end function
h = spawn worker()
print "session survives"
quit
' | GBASIC_SESSION_DIR="$work/not_a_dir/nope" "$GB" --repl 2>&1)"
contains "and without a cache it refuses, naming the cause" \
    "nothing for the child actor to run" "$nofile"
lacks "rather than leaking the child's own complaint" "No such file or directory" "$nofile"
contains "the session survives either way" "session survives" "$nofile"
# THE CONTROL on all of it: spawn from a real file is untouched.
printf 'function worker()\n  return 1\nend function\nprogram main()\n  h = spawn worker()\n  print "spawned ok"\nend program\n' > "$work/spawn.bas"
contains "and spawn from a file still works" "spawned ok" "$("$GB" "$work/spawn.bas" 2>&1)"
fi   # has_cap actors

echo
echo "== EDITING: the pty tier =="
# The line editor runs ONLY when stdin and stdout are both terminals, so a pipe
# cannot exercise a single key of it -- tests/repl_pty.py gives it a real
# pseudo-terminal and types one byte at a time, because the editor reads a byte
# at a time and redraws after each.
if ! has_cap lineedit; then
    # Windows: raw_on declines, so the prompt reads PLAIN LINES -- no arrows, no
    # history. A known gap (docs/windows_port_status.md), not an editor that
    # broke; typeahead is skipped with it, being the editor's own window.
    echo "SKIP editing and typeahead tiers (the line editor is not available on this platform yet)"
elif premise_pty; then
    # Strip the redraw: every keystroke repaints the row, so what a tier wants
    # is the program's output, not the repainting.
    # Keystrokes are written with ANSI-C quoting ($'...') at the call sites, so
    # an escape byte is a byte here and printf does no interpreting of its own.
    pty() { printf '%s' "$1" | GBASIC_HISTORY="${2:-}" python3 "$root/tests/repl_pty.py" "$GB" --repl 2>/dev/null | tr -d '\r' | sed $'s/\033\\[[0-9]*[A-Za-z]//g'; }

    # HISTORY IS A DIFFERENCE. "the output contains 1" is satisfied by a prompt
    # with no history at all, since the first line already printed it -- so the
    # assertion is that Up makes it happen TWICE, against a control that runs
    # the same keys without the Up and gets it once.
    up_twice="$(pty $'print 1\n\033[A\nquit\n')"
    check "Up recalls the last line" "2" "$(printf '%s\n' "$up_twice" | grep -c '^1$')"
    once="$(pty $'print 1\nquit\n')"
    check "and without it, once" "1" "$(printf '%s\n' "$once" | grep -c '^1$')"

    # EDITING A RECALLED LINE. Recall `print 99`, move left one, type 8: the
    # answer must be 989, which no amount of recalling alone produces.
    edited="$(pty $'print 99\n\033[A\033[D8\nquit\n')"
    contains "a recalled line can be edited" "989" "$edited"

    kills="$(pty $'print "keep"\n\033[A\001\013print "new"\nquit\n')"
    contains "Ctrl-A and Ctrl-K rewrite the line" "new" "$kills"

    # ONE BACKSPACE DELETES ONE CHARACTER, not one byte: `é` is two bytes, and
    # a byte-wise delete leaves half a character behind and a broken string.
    # Type print "café", then TWO backspaces -- the first takes the quote, the
    # second must take the whole `é`, which is two bytes. A byte-wise delete
    # leaves half a character behind and a string that will not lex.
    utf="$(pty $'print "caf\303\251"\177\177"\nquit\n')"
    check "one backspace deletes a whole multi-byte character" "caf" \
        "$(printf '%s\n' "$utf" | grep -x 'caf')"

    # Ctrl-C WHILE EDITING throws the line away; Ctrl-C while a chunk RUNS
    # interrupts it (the tier above). Same key, two meanings, decided by which
    # of the two the prompt is doing -- so the assertion is that the cancelled
    # line did NOT run and the session did.
    cancel="$(pty $'x = 5\nprint 999\003print x\nquit\n')"
    # Asserted against the OUTPUT LINES, not the text: every keystroke is
    # echoed by the redraw, so `999` appears in the transcript however the tier
    # comes out. What must not exist is a line that IS 999 -- the program's
    # answer -- and the first draft of this check did not distinguish them.
    check "Ctrl-C while editing does not run the line" "" \
        "$(printf '%s\n' "$cancel" | grep -x '999')"
    contains "and the session is untouched" "5" "$cancel"

    hist="$work/hist"
    rm -f "$hist"
    pty $'print 42\nquit\n' "$hist" >/dev/null
    contains "history is kept between sessions" "print 42" "$(cat "$hist" 2>/dev/null)"
    # A prompt session can contain a connection string with a password in it, so
    # the file it is written to may not be readable by everyone on the machine.
    check "and only its owner can read it" "-rw-------" \
        "$(ls -l "$hist" 2>/dev/null | awk '{print $1}')"
    back="$(pty $'\033[A\nquit\n' "$hist")"
    contains "and a new session can recall it" "42" "$back"

    # A BARE ESCAPE MUST NOT HANG THE PROMPT. An arrow key is three bytes that
    # arrive together and Escape is one byte that arrives alone, and the only
    # thing telling them apart is whether more is waiting -- so reading the
    # second byte unconditionally leaves the prompt frozen until the user
    # presses something else, which reads as a crash. Typed at a HUMAN pace
    # here, deliberately: at the driver's default the following keystroke
    # arrives inside the 50ms window and is legitimately taken as part of a
    # sequence, which is what Alt+key is and is not a defect.
    esc="$(printf '%s' $'\033print 5\nquit\n' \
        | GBASIC_HISTORY= GBASIC_PTY_DELAY=0.2 python3 "$root/tests/repl_pty.py" \
          "$GB" --repl 2>/dev/null | tr -d '\r' | sed $'s/\033\\[[0-9]*[A-Za-z]//g')"
    check "a bare Escape is swallowed and the line still runs" "5" \
        "$(printf '%s\n' "$esc" | grep -x 5)"

    # A LINE LONGER THAN THE TERMINAL is scrolled horizontally, not wrapped --
    # a wrapped redraw has no idea how many rows it used and paints over the
    # wrong ones. The oracle is the RESULT: 300 characters must survive being
    # typed, recalled from history and run again, which a garbled redraw and a
    # mis-tracked cursor both break.
    longline="print \"$(printf 'y%.0s' $(seq 1 300))\""
    scrolled="$(pty "$longline"$'\n\033[A\n quit\n')"
    check "a line longer than the terminal survives an edit and a recall" "2" \
        "$(printf '%s\n' "$scrolled" | grep -c 'y\{300\}')"

    # AND THE COST OF THAT SCROLLING IS LINEAR, asserted as a RATIO across a 4x
    # size step (gate 8x; linear is ~4x and the quadratic version this replaced
    # measured 8.44s against 1.48s for one 3000-character line). The obvious
    # scroll search recomputes the column count from the start of the line on
    # every step, which is invisible at 80 characters and a stutter at 3000.
    # GBASIC_PTY_DELAY=0 because the driver's own pacing would otherwise be what
    # is being measured.
    shape_ms() {
        local n="$1" t0 t1
        local text; text="print \"$(printf 'z%.0s' $(seq 1 "$n"))\""
        t0=$(date +%s%N)
        printf '%s' "$text"$'\nquit\n' \
            | GBASIC_PTY_DELAY=0 GBASIC_PTY_TOTAL=200 python3 "$root/tests/repl_pty.py" \
              "$GB" --repl >/dev/null 2>&1
        t1=$(date +%s%N)
        echo $(( (t1 - t0) / 1000000 ))
    }
    small=$(shape_ms 1000)
    large=$(shape_ms 4000)
    if [ "$small" -lt 30 ]; then
        small=30      # a floor, so a fast machine does not divide by noise
    fi
    ratio=$(( large * 100 / small ))
    if [ "$ratio" -le 800 ]; then
        printf 'ok   redrawing a long line is linear (%sms -> %sms, %d.%02dx over a 4x step)\n' \
            "$small" "$large" "$((ratio / 100))" "$((ratio % 100))"; pass=$((pass+1))
    else
        printf 'FAIL redrawing a long line is not linear: %sms -> %sms is %d.%02dx over a 4x step\n' \
            "$small" "$large" "$((ratio / 100))" "$((ratio % 100))"; fail=$((fail+1))
    fi

    # THE EDITOR ALSO NEEDS VALGRIND, and the piped tier below cannot reach it:
    # a pipe never enters raw mode, so the history list, the edit buffer and the
    # saved not-yet-submitted line are all allocated on a path nothing else
    # runs. Through the shared policy, in a shell, so the flags stay in one
    # place. The exit status is the child's, so this cannot pass by reading a
    # report that was never produced.
    if vg_available; then
        printf '%s' $'print 12\n\033[A\033[D3\n\033[A\001\013print "x"\nquit\n' \
            | GBASIC_HISTORY="$work/vghist" python3 "$root/tests/repl_pty.py" \
              /bin/bash -c ". \"$root/tests/valgrind_tier.sh\"; vg_run \"$GB\" --repl" \
              > "$work/vgpty.out" 2>&1
        vgst=$?
        if [ "$vgst" = "$VG_EXIT" ]; then
            tr -d '\r' < "$work/vgpty.out" | grep -E "definitely lost|Invalid" | head -3
            printf 'FAIL valgrind over the editor\n'; fail=$((fail+1))
        else
            printf 'ok   the editor leaks nothing and reads nothing invalid\n'; pass=$((pass+1))
        fi
        # AND THE CONTROL THAT THE RUN ACTUALLY HAPPENED. It earned its place
        # immediately: the first draft used `/bin/sh -c "... exec vg_run ..."`,
        # and dash cannot exec a shell function, so the prompt never started --
        # the valgrind check reported `ok` over `exec: vg_run: not found`,
        # which is the silence of a clean run and the silence of no run at all.
        contains "and that run really edited a line" "132" \
            "$(tr -d '\r' < "$work/vgpty.out" | sed $'s/\033\\[[0-9]*[A-Za-z]//g')"
    else
        printf 'ok   SKIP (valgrind unavailable)\n'; pass=$((pass+1))
    fi

    echo
    echo "== TYPEAHEAD: a line typed while a command runs is not thrown away =="
    # THE ECHO IS THE WHOLE PROBLEM. Between the Enter that ends one line and
    # the prompt that begins the next, the prompt is in COOKED mode and the
    # line discipline echoes -- so a line typed while a command is still
    # running appears on the screen exactly as a line that was taken, and
    # `raw_on`'s TCSAFLUSH then DESTROYED it as the next prompt was drawn. No
    # output, no diagnostic, no history entry. A prompt that ignored type-ahead
    # in silence would be merely unhelpful; this one showed the user their
    # command and then did not run it.
    #
    # ONLY A PTY CAN SEE IT, and only with the driver's ordinary wait-for-the-
    # prompt discipline TURNED OFF -- that wait exists to keep every other tier
    # out of this window, and this is the one tier whose subject is the window.
    ahead="$(printf 'sleep(1)\nprint 6*7\nquit\n' \
        | GBASIC_HISTORY= GBASIC_PTY_TYPEAHEAD=1 GBASIC_PTY_TOTAL=40 \
          python3 "$root/tests/repl_pty.py" "$GB" --repl 2>/dev/null \
        | tr -d '\r' | sed $'s/\033\\[[0-9]*[A-Za-z]//g')"
    contains "the line typed ahead ran" "42" "$ahead"
    # AND THE CHECK THAT KEEPS THAT FROM BEING VACUOUS, because "42 appeared"
    # is equally satisfied by a driver that quietly waited for the prompt like
    # every other tier and typed into an idle terminal. The proof that the
    # bytes really arrived DURING the run is the cooked-mode echo: a bare copy
    # of the line with no `> ` in front of it and no per-keystroke redraw,
    # which only the line discipline produces and only while the editor is not
    # reading. The editor then echoes the same text again as it redraws, so the
    # line appears TWICE and the count is what separates the two runs.
    check "and it really was typed while the command was running" "2" \
        "$(printf '%s\n' "$ahead" | grep -c 'print 6\*7')"
else
    echo "SKIP editing tier (python3 here has no pty -- the line editor was NOT measured)"
fi

# LOAD-BEARING FOR EVERY OTHER TIER IN THIS FILE: the editor must be OFF for a
# pipe. It writes escape sequences to repaint the row, and one of those in the
# output would be in every comparison above.
lacks "a pipe gets no escape sequences" "$(printf '\033')" "$(repl 'print 1
quit
')"

echo
echo "== INTERRUPT: Ctrl-C ends the chunk, not the session =="
# A beginner's first `while true` must not take the whole prompt with it, along
# with a resident program they have not saved. Driven deterministically: the
# loop PRINTS once it is running, so the signal is sent when the loop is
# provably executing rather than after a guessed sleep.
# JOB CONTROL ON, and this is not a detail: a NON-INTERACTIVE shell sets SIGINT
# to IGNORED for every background job it starts (POSIX), so without `set -m` the
# control below would send a signal to a process that cannot receive it. The
# prompt itself is unaffected -- it installs a handler, which replaces the
# inherited ignore -- so the tier would have passed while its control measured
# nothing, which is exactly the failure this file keeps guarding against.
#
# THE WHOLE TIER IS POSIX SIGNALS, sent with kill -INT down a FIFO: neither
# reaches a native Windows console program from MSYS2, so there the tier has no
# premise. Whether Ctrl-C at a Windows prompt interrupts a loop is recorded as
# UNVERIFIED in docs/windows_port_status.md rather than claimed here.
if ! has_cap signals; then
    printf 'ok   SKIP interrupt tier (no POSIX signals to send on this platform)\n'; pass=$((pass+1))
else
set -m

wait_for() {   # wait_for FILE PATTERN SECONDS
    local i=0
    while [ "$i" -lt "$(( $3 * 10 ))" ]; do
        grep -q "$2" "$1" 2>/dev/null && return 0
        sleep 0.1; i=$((i+1))
    done
    return 1
}
int_fifo="$work/int.fifo"; rm -f "$int_fifo"; mkfifo "$int_fifo"
int_out="$work/int.out"; : > "$int_out"
"$GB" --repl < "$int_fifo" > "$int_out" 2>&1 &
gb_pid=$!
exec 3>"$int_fifo"          # opening the write end releases the reader
printf 'x = 7\n' >&3
printf 'i = 0\nwhile true\ni = i + 1\nif i = 1 then print "LOOPING"\nend while\n' >&3
if wait_for "$int_out" LOOPING 15; then
    kill -INT "$gb_pid" 2>/dev/null
    wait_for "$int_out" interrupted 15 || true
fi
printf 'print "SURVIVED"\nprint x\nquit\n' >&3
exec 3>&-
( sleep 10; kill -KILL "$gb_pid" 2>/dev/null ) & guard=$!
wait "$gb_pid" 2>/dev/null
kill "$guard" 2>/dev/null; wait "$guard" 2>/dev/null
int_result="$(cat "$int_out")"
contains "the runaway loop was reached" "LOOPING" "$int_result"
contains "and interrupted" "interrupted" "$int_result"
contains "the session survived" "SURVIVED" "$int_result"
# THE LOAD-BEARING HALF: surviving is not enough -- the session must still hold
# what it held. A prompt that recovered by restarting itself would print
# SURVIVED and have forgotten everything.
contains "with its variables intact" "7" "$int_result"

# AND A `lock` MUST NOT TAKE THE SIGNAL AWAY (DOGFOOD 47). `with lock(f)` used
# to install its own SIGINT handler with `signal()`, which REPLACES whatever is
# there -- so one lock anywhere in a session silently disarmed everything
# above: Ctrl-C then KILLED the prompt (status 130) and took the unsaved
# resident program with it, where the same keys without a lock report
# `interrupted` and leave the session intact.
#
# The handler was removed rather than reordered, because it was never needed:
# `flock` is released by the KERNEL when the process dies, and
# run_lock_signal.sh is green without it. THIS TIER IS THE GUARD ON THAT --
# anything that installs a signal handler from inside the interpreter has to
# pass it, and the failure it catches is silent everywhere else.
lock_fifo="$work/lock.fifo"; rm -f "$lock_fifo"; mkfifo "$lock_fifo"
lock_out="$work/lock.out"; : > "$lock_out"
printf 'x\n' > "$work/locked.txt"
"$GB" --repl < "$lock_fifo" > "$lock_out" 2>&1 &
lock_pid=$!
exec 4>"$lock_fifo"
printf 'kept = 7\nf {file}= "%s"\nwith lock(f)\nprint "LOCKED"\nend with\n' "$work/locked.txt" >&4
wait_for "$lock_out" LOCKED 15 || true
printf 'i = 0\nwhile true\ni = i + 1\nif i = 1 then print "LOOPING"\nend while\n' >&4
if wait_for "$lock_out" LOOPING 15; then
    kill -INT "$lock_pid" 2>/dev/null
    wait_for "$lock_out" interrupted 15 || true
fi
# ASK WHETHER THE CHILD IS ALIVE BEFORE TYPING AT IT. Writing to a prompt the
# signal has just killed raises SIGPIPE, which kills this SUITE -- silently,
# with no FAIL line and a green-looking scrollback above it, which is how the
# first version of this tier "passed" against a binary carrying the defect.
# run_http.sh and run_error_model.sh each record the same trap arriving by a
# different road; this is the third, and the shape is always the same: the
# check dies instead of failing.
trap '' PIPE
if kill -0 "$lock_pid" 2>/dev/null; then
    printf 'print "SURVIVED"\nprint kept\nquit\n' >&4 2>/dev/null || true
    lock_alive=1
else
    lock_alive=0
fi
exec 4>&- 2>/dev/null || true
trap - PIPE
( sleep 10; kill -KILL "$lock_pid" 2>/dev/null ) & lguard=$!
wait "$lock_pid" 2>/dev/null; lock_status=$?
kill "$lguard" 2>/dev/null; wait "$lguard" 2>/dev/null
lock_result="$(cat "$lock_out")"
contains "a lock does not disarm Ctrl-C: the loop ran" "LOOPING" "$lock_result"
# THE POSITIVE SIGNAL, and the one that does not need a live pipe to report:
# a killed prompt exits 130 (128 + SIGINT). Checked before anything is typed
# at it, so the tier states the failure instead of dying of it.
check "  and the prompt was NOT killed by the signal" "1" "$lock_alive"
lacks "  and did not exit 130" "exit-status-130" "exit-status-$lock_status"
contains "  it was interrupted, not killed" "interrupted" "$lock_result"
contains "  and the session survived a lock + Ctrl-C" "SURVIVED" "$lock_result"
contains "  with its variables intact" "7" "$lock_result"

# THE CONTROL. Interruption is the PROMPT's behaviour; a script's Ctrl-C still
# ends the process, which is what it has always meant and what anything running
# gbasic in a pipeline expects. Without this, "Ctrl-C is handled" would be
# satisfied by a change that made every gBASIC program ignore it.
printf 'print "LOOPING"\nwhile true\nend while\n' > "$work/loop.bas"
: > "$work/loop.out"
# --line-buffered so the marker reaches the file while the loop is still
# running; block-buffered, nothing arrives and the wait below measures a
# timeout rather than a running program.
"$GB" --line-buffered "$work/loop.bas" > "$work/loop.out" 2>&1 &
loop_pid=$!
wait_for "$work/loop.out" LOOPING 15 || true
kill -INT "$loop_pid" 2>/dev/null
wait "$loop_pid" 2>/dev/null
check "a script is still ended by the same signal" "130" "$?"
set +m
fi   # has_cap signals

echo
echo "== VALGRIND =="
# A session HOLDS every chunk's AST for its lifetime (a function declared on one
# line is called on the next), so the prompt is the one caller that must free
# ASTs by hand. It also meets failed parses constantly -- every question goes
# through one -- which is why the parser gained a %destructor.
if vg_available; then
    vg_script="$work/vg.in"
    printf 'x = 5\nfunction sq(n)\nreturn n*n\nend function\nprint sq(x)\nsq(3)\n1 + 2\nbadname\npritn "typo"\nfunction sq(n)\nreturn n\nend function\nlist\nrun\nvars\nsave "%s/vg.bas"\nnew\nload "%s/vg.bas"\nquit\n' "$work" "$work" > "$vg_script"
    # Compared against $VG_EXIT rather than "nonzero", because this fixture
    # DELIBERATELY fails: it feeds an undefined name and a typo, so the session
    # exits 1 by design. A bare `if vg_run ...` reads that as a valgrind
    # objection and reports the wrong cause -- which is what the first draft of
    # this tier did, naming valgrind over a report saying 0 errors.
    vg_run "$GB" --repl < "$vg_script" >/dev/null 2>"$work/vg.err"
    if [ "$?" = "$VG_EXIT" ]; then
        grep -E "definitely lost|Invalid|Open file descriptor" "$work/vg.err" | head -5
        printf 'FAIL valgrind\n'; fail=$((fail+1))
    else
        printf 'ok   no definite leak or invalid access\n'; pass=$((pass+1))
    fi
else
    printf 'ok   SKIP (valgrind unavailable)\n'; pass=$((pass+1))
fi

echo
echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
