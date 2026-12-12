#!/usr/bin/env bash
# ONE VOCABULARY (docs/ui_design.md §3, Matthew 2026-11-16: "I don't want to
# end up with two vocabularies"). The words a part's options, ui.read, ui.set,
# ui.invoke and a handler's event may use are listed once, in
# src/window_check.c; each backend maps them to its own means (Qt's map is in
# src/modules/qt_backend.cpp); docs/reference.md's *Words* documents them.
# Three lists that must agree, so this holds them to each other in both
# directions, with a planted word as the control. Then the refusals a program
# meets, at load time, which need no Qt and no display.
. "$(dirname "$0")/portable.sh"   # GNU-style tools where the system's are BSD, and TMPDIR as the PLATFORM spells it
cd "$(dirname "$0")/.."
export LC_ALL=C   # sort and comm must agree on one order
status=0
pass() { printf 'ok   %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; status=1; }
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# The words of one kind, read from the C array that lists them.
words_of() {   # $1 = file, $2 = array name
    sed -n "/static const char \*$2\[\] = {/,/};/p" "$1" \
        | grep -oE '"[a-z_]+"' | tr -d '"' | sort -u
}
# What the Qt backend can answer for a word: a row of its name tables, or a
# converter that tests the word by name.
qt_answers() {   # $1 = backend file
    { grep -oE '^\s*\{"[a-z_]+", "[A-Za-z*]+", "[A-Za-z]+"\}' "$1" | grep -oE '^\s*\{"[a-z_]+"' | grep -oE '[a-z_]+'
      grep -oE 'strcmp\((word|prop|signal), "[a-z_]+"\) == 0' "$1" | grep -oE '"[a-z_]+"' | tr -d '"'
    } | sort -u
}

printf 'TIER [N] tables: every word has a Qt mapping, and the map holds only words\n'
check_tables() {   # $1 = window_check.c, $2 = qt_backend.cpp; prints problems
    words_of "$1" ui_property_words > "$work/p"
    words_of "$1" ui_method_words > "$work/m"
    words_of "$1" ui_event_words > "$work/e"
    cat "$work/p" "$work/m" "$work/e" | sort -u > "$work/all"
    qt_answers "$2" > "$work/qt"
    comm -23 "$work/all" "$work/qt" | sed 's/^/unmapped: /'
    # A table row naming something that is not a word would be a word nobody
    # can say: the map's own first column, checked against the list.
    grep -oE '^\s*\{"[a-z_]+", "[A-Za-z*]+", "[A-Za-z]+"\}' "$2" \
        | grep -oE '^\s*\{"[a-z_]+"' | grep -oE '[a-z_]+' | sort -u \
        | comm -23 - "$work/all" | sed 's/^/not a word: /'
}
n=$(words_of src/window_check.c ui_property_words | wc -l)
if [ "$n" -lt 30 ]; then
    fail "read only $n property words -- the extraction is broken, not the vocabulary"
fi
problems=$(check_tables src/window_check.c src/modules/qt_backend.cpp)
if [ -z "$problems" ]; then
    pass "all $(wc -l < "$work/all") words map to Qt, and Qt's map names only words"
else
    printf '%s\n' "$problems" | sed 's/^/     /'
    fail "the vocabulary and the Qt map disagree"
fi
# THE CONTROL: a word added to the list with no mapping must be reported.
sed 's/    "pressed", "changed",/    "pressed", "squeezed", "changed",/' src/window_check.c > "$work/planted.c"
if check_tables "$work/planted.c" src/modules/qt_backend.cpp | grep -qx 'unmapped: squeezed'; then
    pass "CONTROL: a planted word with no mapping is reported"
else
    fail "CONTROL: a planted unmapped word went unseen"
fi

# The real lists again: the control above rewrote the scratch copies.
check_tables src/window_check.c src/modules/qt_backend.cpp > /dev/null

printf 'TIER [N] former names: every "write X instead" names a real word\n'
bad=""
while read -r qtname word; do
    if ! grep -qx "$word" "$work/all"; then
        bad="$bad $qtname->$word"
    fi
done < <(sed -n '/ui_former_names\[\]\[2\] = {/,/};/p' src/window_check.c \
             | grep -oE '\{"[A-Za-z]+", "[a-z_]+"\}' | tr -d '{}",' )
if [ -z "$bad" ]; then
    pass "each Qt name's refusal teaches a word that exists"
else
    fail "former names pointing at no word:$bad"
fi

printf 'TIER [N] reference: docs/reference.md documents every word\n'
words_section=$(sed -n '/^### Words$/,/^## /p' docs/reference.md)
missing=""
for w in $(cat "$work/all"); do
    grep -q "\`$w\`" <<<"$words_section" || missing="$missing $w"
done
if [ -n "$words_section" ] && [ -z "$missing" ]; then
    pass "the reference's *Words* names every word"
else
    fail "the reference's *Words* does not name:${missing:- (no Words section)}"
fi

printf 'TIER [N] refusals: at load time, with no Qt and no display\n'
refused() {   # $1 = name, $2 = window body lines, $3 = expected text
    printf 'window w( title: "W" )\n    column\n%s\n    end column\n%s\nend window\nprogram main()\n    print "RAN"\nend program\n' \
        "$2" "${4:-}" > "$work/$1.bas"
    out=$(./gbasic "$work/$1.bas" 2>&1)
    rc=$?
    if [ "$rc" -ne 0 ] && grep -qF -- "$3" <<<"$out" && ! grep -q RAN <<<"$out"; then
        pass "$1"
    else
        fail "$1: exit $rc, $(printf '%s' "$out" | head -2 | tr '\n' '|')"
    fi
}
refused "Qt's name for an option is refused, naming the word" \
    '        field a( placeholderText: "x" )' \
    'window: on `a`, `placeholderText` is Qt'"'"'s name, not ui'"'"'s -- write `hint`'
refused "a misspelled option is refused with the nearest word" \
    '        field a( hnit: "x" )' \
    '`hnit` is not a property ui knows -- did you mean `hint`?'
refused "Qt's name for an event is refused, naming the word" \
    '        button go( text: "Go" )' \
    '`on go.clicked`: `clicked` is Qt'"'"'s name, not ui'"'"'s -- write `pressed`' \
    '    on go.clicked
        print "x"
    end on'
# AND THE NEIGHBOUR: the same window in words loads and runs, or every refusal
# above is satisfied by refusing windows.
printf 'window w( title: "W" )\n    column\n        field a( hint: "x", max_length: 4, tip: "t" )\n        button go( text: "Go", default: true )\n    end column\n    on go.pressed\n        print "x"\n    end on\nend window\nprogram main()\n    print "RAN"\nend program\n' > "$work/ok.bas"
if [ "$(./gbasic "$work/ok.bas" 2>&1)" = "RAN" ]; then
    pass "CONTROL: the same window written in words loads and runs"
else
    fail "CONTROL: a window in words did not run: $(./gbasic "$work/ok.bas" 2>&1 | head -2 | tr '\n' '|')"
fi

printf 'TIER [N] seam: the front reaches a backend only through its table\n'
# docs/ui_design.md §8 step 4. include/ui_backend.h lists the members; each
# backend's table (src/modules/ui_<name>.c) must set every one, since a member
# left out is a NULL the front calls. The compiler checks each entry's TYPE;
# this checks that none is missing.
members_of() {   # the GbUiBackend members, from the header
    sed -n '/^typedef struct GbUiBackend {/,/^} GbUiBackend;/p' include/ui_backend.h \
        | grep -oE '\(\*[a-z_0-9]+\)\(' | tr -d '(*)' | sort -u
}
table_of() {     # $1 = a table file: the members it sets
    grep -oE '^\s*\.[a-z_0-9]+\s*=' "$1" | tr -d ' .=' | grep -vxE 'name|groups' | sort -u
}
members_of > "$work/members"
n=$(wc -l < "$work/members")
if [ "$n" -lt 100 ]; then
    fail "read only $n members from include/ui_backend.h -- the extraction is broken"
fi
tables=$(grep -l '^static const GbUiBackend ' src/modules/ui_*.c)
for t in $tables; do
    gaps=$(table_of "$t" | comm -3 "$work/members" - | tr -d '\t' | tr '\n' ' ')
    if [ -z "$gaps" ]; then
        pass "$t sets all $n members, and nothing else"
    else
        fail "$t and include/ui_backend.h disagree on: $gaps"
    fi
done
[ -n "$tables" ] || fail "no backend table found under src/modules/ui_*.c"
# THE CONTROL: a table with one entry taken out must be reported.
grep -v '^\s*\.tab_caption\s*=' src/modules/ui_qt.c > "$work/ui_short.c"
if table_of "$work/ui_short.c" | comm -3 "$work/members" - | grep -q tab_caption; then
    pass "CONTROL: a table missing one member is reported"
else
    fail "CONTROL: a table missing tab_caption went unseen"
fi
# AND THE FRONT CALLS NO BACKEND FUNCTION BY ITS OWN NAME: one that did would
# work on Qt and fail to link, or call the wrong toolkit, beside any other.
# Comment lines (` * ...`) may still name gb_qt_ functions, as documentation.
direct() { grep -nE '(^|[^_a-z])gb_qt_[a-z_0-9]+\s*\(' "$1" | grep -vE '^[0-9]+:\s*(\*|/\*)'; }
found=$(direct src/modules/ui.c)
if [ -z "$found" ]; then
    pass "src/modules/ui.c calls no gb_qt_ function directly"
else
    printf '%s\n' "$found" | head -5 | sed 's/^/     /'
    fail "src/modules/ui.c calls the Qt backend by name, around its table"
fi
sed 's/ui->retire_drain();/gb_qt_retire_drain();/' src/modules/ui.c > "$work/front.c"
if [ -n "$(direct "$work/front.c")" ]; then
    pass "CONTROL: a planted direct call is found"
else
    fail "CONTROL: a planted gb_qt_retire_drain() call went unseen"
fi
# GBASIC_UI NAMING A BACKEND THIS BUILD LACKS IS REFUSED, never quietly
# replaced by another (ruling Q6). With no backend at all the build's own
# sentence comes first. Either way nothing is constructed, so no display is
# needed. `ui.check` answers regardless: it is about the declaration.
printf 'window w( title: "W" )\n    column\n        field a( hint: "x" )\n    end column\nend window\nprogram main()\n    print ui.check(w)\n    print ui.can_display()\n    ui.open(w)\n    print "OPENED"\nend program\n' > "$work/be.bas"
out=$(GBASIC_UI=nonesuch ./gbasic "$work/be.bas" 2> "$work/be.err")
err=$(cat "$work/be.err")
if grep -q 'GBASIC_UI names `nonesuch`, and this build has no such backend -- it has: ' <<<"$err" \
   || grep -q 'Qt support is not available in this build' <<<"$err"; then
    if [ "$out" = "$(printf 'true\nfalse')" ]; then
        pass "GBASIC_UI=nonesuch: check and can_display answer, open is refused naming it"
    else
        fail "GBASIC_UI=nonesuch answered wrongly: $(printf '%s' "$out" | tr '\n' '|')"
    fi
else
    fail "GBASIC_UI=nonesuch was not refused: $(printf '%s' "$err" | tr '\n' '|')"
fi

printf 'TIER [C] groups: ui.can, ui.backend, and each missing group said, the program going on\n'
# docs/ui_design.md §6, step 5, and Matthew's ruling of 2026-12-01
# (docs/ui_widgets_1_0.md §6.3): a group a backend lacks NEVER STOPS THE
# PROGRAM. Its verbs answer unknown and call nothing; a window's parts,
# options and events are shown without it (markdown as its text, docks as
# boxes, a highlighter or a named icon left off), all said in one 2129 for
# the window. GBASIC_UI_WITHHOLD takes a group away; the same program with
# nothing withheld must say nothing, or the notices below are satisfied by
# saying it of everything.
if [ "$(printf 'program main()\n    print ui.backend()\nend program\n' > "$work/b.bas"; ./gbasic "$work/b.bas" 2>&1)" = "unknown" ]; then
    printf 'SKIP groups (this build has no GUI backend; ui.backend() answered unknown -- NOTHING about groups was measured)\n'
else
    export QT_QPA_PLATFORM=offscreen
    group_case() {   # $1 label, $2 group, $3 parts, $4 handlers, $5 main, $6 expected
        printf 'window w( title: "W" )\n    column body\n%s\n    end column\n%s\nend window\nwindow v( title: "V" )\n    column\n        field b()\n    end column\nend window\nprogram main()\n%s\n    print "RAN"\nend program\n' \
            "$3" "$4" "$5" > "$work/g.bas"
        local held free
        held=$(GBASIC_UI_WITHHOLD="$2" ./gbasic "$work/g.bas" 2>&1)
        free=$(./gbasic "$work/g.bas" 2>&1)
        # the item as said: a window's are listed after its name, a verb's whole
        local item="${6#window \`w\`: }"
        if ! grep -q '\[2129\]' <<<"$held" || ! grep -qF -- "$item" <<<"$held" ||
           ! grep -qF -e "needs \`$2\`" -e "(\`$2\`)" <<<"$held"; then
            fail "$1: withheld, not said as expected: $(printf '%s' "$held" | grep -v propagateSize | grep -v locale | head -2 | tr '\n' '|')"
        elif ! grep -q RAN <<<"$held"; then
            fail "$1: said, and the program did not go on: $(printf '%s' "$held" | grep -v locale | tail -2 | tr '\n' '|')"
        elif grep -q '\[2129\]' <<<"$free"; then
            fail "$1: said with nothing withheld: $(printf '%s' "$free" | head -2 | tr '\n' '|')"
        else
            pass "$1"
        fi
    }
    ok_parts='        field a()'
    group_case "a source's language: needs highlighting" highlighting \
        '        source ed( language: "gBASIC" )' '' '    ui.open(w)' \
        'window `w`: `ed`'"'"'s `language:`'
    group_case "ui.highlighting needs highlighting" highlighting "$ok_parts" '' \
        '    x = ui.highlighting(w, "a")' 'ui.highlighting'
    group_case "a docks declaration needs docking" docking "$ok_parts" \
        '    docks right
        dock side "Side"
            memo out()
        end dock
    end docks' '    ui.open(w)' 'window `w`: a `docks`'
    group_case "ui.dock needs docking" docking "$ok_parts" '' \
        '    ui.dock(w, "side")' 'ui.dock'
    group_case "ui.theme(text) needs stylesheet" stylesheet "$ok_parts" '' \
        '    ui.theme("#a { color: red; }")' \
        "ui.theme with a stylesheet (a theme record is every backend's)"
    # ...but THE EMPTY TEXT IS A CLEAR, and every backend's: Studio clears a
    # record with ui.theme("") and died at launch with `stylesheet` withheld
    # (2026-11-18). The record must read back, then nothing after the clear.
    printf 'program main()\n    ui.theme({ bg: "#000000", base: "#111111", ctl: "#222222", hi: "#333333", fg: "#ffffff", faint: "#888888", line: "#444444", sel: "#555555", on_sel: "#ffffff" })\n    print type(ui.theme())\n    ui.theme("")\n    print "[" + string(ui.theme()) + "]"\n    print "RAN"\nend program\n' > "$work/clear.bas"
    held=$(GBASIC_UI_WITHHOLD=stylesheet ./gbasic "$work/clear.bas" 2>&1 | tr '\n' '|')
    if [ "$held" = "record|[]|RAN|" ]; then
        pass "ui.theme(\"\") clears a record with stylesheet withheld"
    else
        fail "ui.theme(\"\") with stylesheet withheld: $held"
    fi
    group_case "ui.capture needs figures" figures "$ok_parts" '' \
        '    ui.open(w)
    ui.capture(w, "'"$work"'/w.png")' 'ui.capture'
    group_case "ui.render_svg needs figures" figures "$ok_parts" '' \
        '    x = ui.render_svg("<svg/>")' 'ui.render_svg'
    group_case "ui.choose_file needs file_dialogs" file_dialogs "$ok_parts" '' \
        '    x = ui.choose_file(w)' 'ui.choose_file'
    group_case "a markdown part needs notebook" notebook \
        '        markdown preview()' '' '    ui.open(w)' 'window `w`: a `markdown`'
    group_case "an on ed.block handler needs notebook" notebook \
        '        source ed()' '    on ed.block
        print "x"
    end on' '    ui.open(w)' 'window `w`: `on ed.block`'
    group_case "ui.fold needs notebook" notebook "$ok_parts" '' \
        '    x = ui.fold(w, "a")' 'ui.fold'
    group_case "a markdown part added by ui.refresh needs notebook" notebook \
        "$ok_parts" '' '    ui.open(w)
    ui.refresh(w, "body", [{ kind: "part", word: "markdown", name: "m" }])' \
        'window `w`: a `markdown`'
    group_case "an icon by name needs icons" icons \
        '        button ok( text: "OK", icon: "SP_DialogOkButton" )' '' \
        '    ui.open(w)' 'window `w`: `ok`'"'"'s icon `SP_DialogOkButton`, a name and not a file,'
    group_case "ui.set of an icon by name needs icons" icons \
        '        button ok( text: "OK" )' '' '    ui.open(w)
    ui.set(w, "ok", "icon", "SP_DialogOkButton")' \
        'ui.set of `ok`'"'"'s icon `SP_DialogOkButton`, a name and not a file,'
    group_case "a second window open at once needs windows" windows "$ok_parts" '' \
        '    ui.open(w)
    ui.open(v)' 'ui.open of `v` while `w` is open'
    # ...BUT A MODAL WINDOW OVER IT IS A DIALOG, not a second window: the
    # terminal, which lacks `windows`, draws it as a box (docs/tui_design.md
    # §3.2). The control beside the refusal above, answered by a timer.
    printf 'window w( title: "W" )\n    column\n        text t( label: "w" )\n    end column\nend window\nwindow v( title: "V" )\n    column\n        text t( label: "v" )\n    end column\nend window\nprogram main()\n    ui.open(w)\n    beat = timer.after(0.1)\n    watch(timer.ticks)\n        while count(timer.ticks) > 0\n            ev = take_first(timer.ticks)\n            x = ui.reject(v)\n        end while\n    end watch\n    print "modal " + string(ui.open_modal(v))\nend program\n' > "$work/mo.bas"
    held=$(GBASIC_UI_WITHHOLD=windows QT_QPA_PLATFORM=offscreen timeout 30 ./gbasic "$work/mo.bas" 2>"$work/mo.err" | tr '\n' '|')
    if [ "$held" = "modal false|" ]; then
        pass "CONTROL: open_modal over an open window runs with windows withheld"
    else
        fail "open_modal over a window with windows withheld: $held $(grep -v propagateSizeHints "$work/mo.err" | tail -2 | tr '\n' '|')"
    fi
    # AN ICON THAT IS A FILE is every backend's, so withholding `icons` must
    # not refuse it: the control that the walk asks about names, not icons.
    printf '%s' 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==' \
        | base64 -d > "$work/i.png"   # one pixel, a real PNG
    printf 'window w( title: "W" )\n    column\n        button ok( text: "OK", icon: "%s" )\n    end column\nend window\nprogram main()\n    ui.open(w)\n    print "RAN"\nend program\n' "$work/i.png" > "$work/f.bas"
    if GBASIC_UI_WITHHOLD=icons ./gbasic "$work/f.bas" 2>&1 | grep -q RAN; then
        pass "CONTROL: an icon that is a file opens with icons withheld"
    else
        fail "CONTROL: an icon file was refused with icons withheld: $(GBASIC_UI_WITHHOLD=icons ./gbasic "$work/f.bas" 2>&1 | head -2 | tr '\n' '|')"
    fi
    # ui.can answers from the same place the refusals ask.
    printf 'program main()\n    print ui.backend()\n    print ui.can("figures")\n    print ui.can("notebook")\nend program\n' > "$work/c.bas"
    a=$(./gbasic "$work/c.bas" 2>&1 | tr '\n' ' ')
    b=$(GBASIC_UI_WITHHOLD="notebook" ./gbasic "$work/c.bas" 2>&1 | tr '\n' ' ')
    if [ "$a" = "qt true true " ] && [ "$b" = "qt true false " ]; then
        pass "ui.can answers true, and false for the group withheld; ui.backend() is qt"
    else
        fail "ui.can answered [$a] and, notebook withheld, [$b]"
    fi
    printf 'program main()\n    x = ui.can("figurs")\nend program\n' > "$work/c.bas"
    if ./gbasic "$work/c.bas" 2>&1 | grep -qF 'ui.can: `figurs` is not a capability group -- did you mean `figures`?'; then
        pass "ui.can of a group that does not exist is refused, naming the nearest"
    else
        fail "ui.can(\"figurs\"): $(./gbasic "$work/c.bas" 2>&1 | head -1)"
    fi
    printf 'program main()\n    print ui.can("figures")\n    print ui.check(w)\nend program\nwindow w( title: "W" )\n    column\n        field a()\n    end column\nend window\n' > "$work/c.bas"
    out=$(GBASIC_UI_WITHHOLD=figurs ./gbasic "$work/c.bas" 2>&1 | tr '\n' ' ')
    if [ "$out" = "false true " ] && printf 'program main()\n    x = ui.backend()\n    ui.run()\nend program\n' > "$work/d.bas" \
       && GBASIC_UI_WITHHOLD=figurs ./gbasic "$work/d.bas" 2>&1 | grep -qF 'GBASIC_UI_WITHHOLD names `figurs`, which is not a capability group -- did you mean `figures`?'; then
        pass "GBASIC_UI_WITHHOLD naming no group: questions answer, a verb is refused naming it"
    else
        fail "GBASIC_UI_WITHHOLD=figurs answered [$out]"
    fi
    unset QT_QPA_PLATFORM
fi

printf 'TIER [N] classes: every GUI tier says whether a backend owes it\n'
# docs/ui_design.md §8 step 6 and tests/ui_backend.sh. A GUI suite's TIER line
# carries [N] (no backend), [C] (every backend with its groups), [Q] (Qt's
# own) or [T] (the terminal backend's own, docs/tui_design.md); a suite with a
# [C] tier runs once per backend and once with every group withheld
# (ui_each_backend); one with a [Q] tier asks ui_tier_qt, one with a [T] tier
# ui_tier_tui. This
# suite is the exception it names: its `groups` tier sets the variable
# itself, so it runs against the build's first backend alone.
classes_problems() {   # $@ = suite files; prints what is wrong
    local f
    for f in "$@"; do
        grep -n "^printf 'TIER " "$f" | grep -vE "^[0-9]+:printf 'TIER \[[NCQT]\] " \
            | sed "s|^|unclassed: $f:|"
        if grep -q "^printf 'TIER \[Q\]" "$f" && ! grep -q 'ui_tier_qt' "$f"; then
            printf 'Q without ui_tier_qt: %s\n' "$f"
        fi
        if grep -q "^printf 'TIER \[T\]" "$f" && ! grep -q 'ui_tier_tui' "$f"; then
            printf 'T without ui_tier_tui: %s\n' "$f"
        fi
        case "$f" in
            *run_ui_vocabulary.sh) ;;
            *) if grep -q "^printf 'TIER \[C\]" "$f" && ! grep -q '^ui_each_backend "$0" "$@"' "$f"; then
                   printf 'C without ui_each_backend: %s\n' "$f"
               fi ;;
        esac
    done
}
gui_suites=$(ls tests/run_ui_*.sh tests/run_qt_*.sh tests/run_window.sh)
problems=$(classes_problems $gui_suites)
counts=$(cat $gui_suites | grep -oE "^printf 'TIER \[[NCQT]\]" | grep -oE '[NCQT]' | sort | uniq -c | tr -s ' ' | tr '\n' ' ')
if [ -z "$problems" ]; then
    pass "every tier of $(printf '%s\n' $gui_suites | wc -l) GUI suites is classed:$counts"
else
    printf '%s\n' "$problems" | head -8 | sed 's/^/     /'
    fail "GUI tiers without their class or its machinery"
fi
# THE CONTROL: a planted tier line with no class, and a [C] suite that has
# lost its per-backend call, must both be reported.
sed "s/^printf 'TIER \[C\] semantics/printf 'TIER semantics/; s/^ui_each_backend \"\$0\" \"\$@\"/: /" \
    tests/run_ui_tree.sh > "$work/run_ui_planted.sh"
planted=$(classes_problems "$work/run_ui_planted.sh")
if grep -q '^unclassed: ' <<<"$planted" && grep -q '^C without ui_each_backend' <<<"$planted"; then
    pass "CONTROL: an unclassed tier and a lost per-backend call are reported"
else
    fail "CONTROL: the planted suite was not reported: [$planted]"
fi

[ "$status" = 0 ] && printf 'PASS tests/run_ui_vocabulary.sh\n'
exit "$status"
