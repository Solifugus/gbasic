' THE `source` WIDGET -- a code editor, which is the one piece Studio needs
' that this vocabulary had no word for (docs/qt_gui_design.md §0.14). Under
' QT_QPA_PLATFORM=offscreen: real Qt, real widgets, no display.
'
' SELF-CHECKING NOT GOLDEN AND FORCED HARDER THAN ANYWHERE ELSE IN THIS
' BACKEND, because the defect is INVISIBLE RATHER THAN PLAUSIBLE: an absent
' syntax definition still applies the theme's normal-text format to every
' line, so an editor highlighting NOTHING looks exactly like an editor
' highlighting correctly -- measured 2026-10-18 at 3 format ranges against 8.
' "Highlighting ran" is therefore a vacuous assertion, and a golden would
' record an unhighlighted editor as expected and defend it.
'
' A `source` IS A `memo` WITH FOUR DIFFERENCES, and that is how it is asserted
' -- each one against a `memo` in the same window rather than as a value,
' since every value check here also passes on a backend that built a plain
' memo and called it a source.
'
' WHAT THIS FIXTURE CANNOT SEE, stated rather than left to be assumed: gBASIC
' cannot read a QTextLayout's format ranges, so "the text is really coloured
' differently" is not assertable from here. It lives in tests/qt/source_probe.cpp,
' which the suite builds and runs as its own tier -- and which carries the
' control that an ABSENT definition gives FEWER ranges, the only check that
' separates highlighting from a highlighter merely being attached.

function check(what, got, want)
    if string(got) = string(want) then
        print "ok   " + what
    else
        print "MISMATCH " + what + ": got " + string(got) + ", want " + string(want)
    end if
end function

function ok(what, condition)
    if condition then
        print "ok   " + what
    else
        print "MISMATCH " + what + ": the condition did not hold"
    end if
end function

window ed( title: "Editor", width: 640, height: 420 )
    column( margin: 8 )
        ' THE SUBJECT, beside the `memo` it must differ from.
        source code( language: "gBASIC", theme: "dark" )
        memo   log( label: "" )
        ' A `source` WITH NO LANGUAGE IS A PLAIN CODE EDITOR and a legitimate
        ' thing to want -- an author editing something the engine has never
        ' heard of. It must therefore be silent rather than warn.
        source plain( hint: "no language here" )
        ' ANOTHER LANGUAGE ENTIRELY, which is what says the name is honoured:
        ' `*.bas` is claimed by "Another BASIC" too (tests/qt_source_other.xml,
        ' which the suite installs; it was KDE's FreeBASIC, which the terminal
        ' cannot read), so a backend that looked a definition up by EXTENSION
        ' could answer it for our own files with no error at all. Asking for
        ' it and GETTING it, beside asking for gBASIC and getting that, is the
        ' pair that pins by-name lookup.
        source other( language: "Another BASIC" )
    end column
end window

' BOUND IN A FORM, which a `source` must be: Studio's editor holds the text of
' whichever file is open, and that is a record field like any other.
window editor( title: "Bound", width: 520, height: 320 )
    form to edit doc
        field  title( label: "Name" )
        source body( language: "gBASIC" )
    end form
end window

window viewer( title: "Read only", width: 520, height: 320 )
    form to show doc
        source body( language: "gBASIC" )
    end form
end window

program main()
    if not ui.can_display() then
        print "SKIP no display"
        return
    end if

    print "-- the build's own answer, which is a question a program may ask"
    ' ANSWERS RATHER THAN REFUSING, like ui.can_display: a build without
    ' KSyntaxHighlighting still edits text, so a program needs to choose
    ' rather than be stopped.
    ok("ui.can_highlight answers a boolean",
       ui.can_highlight() = true or ui.can_highlight() = false)

    ui.open(ed)

    print "-- a source is a memo with four differences"
    ' (1) IT DOES NOT WRAP. The opposite default from `text`, and for the
    ' opposite reason: a wrapped line of code makes a line number stop
    ' matching the file, where an unwrapped paragraph truncates.
    check("the editor does not wrap", ui.read(ed, "code", "wrap"), false)
    check("and a memo still does", ui.read(ed, "log", "wrap"), true)
    ' (2) A NARROWER TAB. Asserted as a DIFFERENCE, never a value: the width
    ' is four spaces of the system's monospaced font, so the number is a fact
    ' about this machine's fonts and would make the check a transcript.
    ok("a tab is narrower than Qt's default",
       ui.read(ed, "code", "tab_width") <
       ui.read(ed, "log", "tab_width"))
    ' (3) A MONOSPACED FONT, asked of the system rather than named -- a
    ' hardcoded family is how a port acquires a fallback nobody chose.
    '
    ' AND NOT ASKABLE AT ALL UNDER WINDOWS' OFFSCREEN PLUGIN, which is a fact
    ' about the test environment and not about the editor. Measured with a Qt
    ' probe on win11 (2026-12-16): under the real platform
    ' QFontDatabase::systemFont(FixedFont) resolves to Courier New and
    ' QFontInfo::fixedPitch() is TRUE -- the editor is monospaced. Under
    ' QT_QPA_PLATFORM=offscreen the same call asks for the generic family
    ' "monospace" and Qt resolves it to ARIAL, reporting fixedPitch false,
    ' because that plugin has no font database to match against there. Linux's
    ' offscreen plugin resolves the same generic family properly through
    ' fontconfig, which is why this check has only ever failed on Windows.
    ' Naming a family (Consolas resolves correctly even offscreen) would make
    ' the check pass by changing the product to suit the harness, which is the
    ' fallback nobody chose that the comment above warns about.
    if default(env("OS"), "") = "Windows_NT" and
       default(env("QT_QPA_PLATFORM"), "") = "offscreen" then
        print("SKIP the editor's font has one width (Windows' offscreen plugin " +
              "resolves the generic monospace family to Arial, so the FONT was " +
              "not measured; the real platform gives Courier New, fixedPitch true)")
    else
        check("the editor's font has one width", ui.read(ed, "code", "fixed_width"),
              true)
    end if
    ' IN A TERMINAL EVERY FONT IS ONE WIDTH, the memo's too, so there the
    ' difference is not the backend's to have and its own answer is held.
    if ui.backend() = "tui" then
        check("and in a terminal the memo's is one width too",
              ui.read(ed, "log", "fixed_width"), true)
    else
        check("and the memo's does not", ui.read(ed, "log", "fixed_width"), false)
    end if
    ' (4) AND THE HIGHLIGHTER, which is the one thing here the by-name
    ' property route cannot reach, being an object rather than a property.
    ok("a memo has no highlighting at all",
       is_unknown(ui.highlighting(ed, "log")))

    print "-- what is actually highlighting it: the oracle"
    ' THE NAME IS THE ORACLE and the FILE is the half the name cannot be. A
    ' definition the user installed into their own home SHADOWS the one this
    ' repo ships and reports the IDENTICAL name -- measured, 7 format ranges
    ' against 8 -- so a check on the name alone cannot tell which file was
    ' read. Both are reported; the name is pinned and the file is asserted to
    ' be a real path, since which of the two wins is the machine's business.
    applied = ui.highlighting(ed, "code")
    check("the definition applied is the one asked for", applied.language,
          "gBASIC")
    ok("and it names the file it came from", len(applied.file) > 0)
    ok("which is an XML definition", ends_with(applied.file, ".xml"))

    print "-- the name is what is looked up, not the extension"
    ' WITHOUT THIS PAIR, every check above passes on a backend that resolves
    ' `*.bas` by extension -- which can answer another BASIC for gBASIC
    ' source, with no error, and highlights plausibly and wrongly.
    check("asking for Another BASIC gives Another BASIC",
          ui.highlighting(ed, "other").language, "Another BASIC")
    ok("so the two editors disagree about their language",
       ui.highlighting(ed, "code").language !=
       ui.highlighting(ed, "other").language)

    print "-- a source with no language is a plain editor, and is silent"
    check("nothing is applied", is_unknown(ui.highlighting(ed, "plain")), true)
    ' AND IT IS STILL AN EDITOR, which is the half that stops "no language"
    ' from being a broken widget.
    ui.write(ed, "plain", "anything at all")
    check("and it still holds text", ui.read(ed, "plain"), "anything at all")

    print "-- it is an editor: text goes in and comes back"
    ' BRACKETED, because a line break is only a continuation inside brackets.
    code = ("' a comment" + chr(10) + "print " + chr(34) + "hi" + chr(34) +
            chr(10) + "x = 42")
    ui.write(ed, "code", code)
    check("every byte survives, newlines included",
          ui.read(ed, "code"), code)
    check("including the line count", len(split(ui.read(ed, "code"), chr(10))),
          3)
    ' ONE WINDOW AT A TIME, which a terminal (no `windows` group) requires:
    ' what the later sections compare with is read now, and each window is
    ' closed before the next opens
    dark_code = ui.read(ed, "code", "colors")
    plain_colors = ui.read(ed, "plain", "colors")
    memo_caret = ui.read(ed, "log", "caret")
    window_caret = ui.read(ed, "ed", "caret")
    ui.stop()
    ui.close(ed)

    print "-- a source binds in a form, like any other value-bearing part"
    doc = { title: "hello.bas", body: "print " + chr(34) + "x" + chr(34) }
    ui.open(editor)
    check("the form populated it from the record",
          ui.read(editor, "body"), doc.body)
    check("and it is editable", ui.read(editor, "body", "read_only"), false)
    ' THE FOLD, which is what makes it a form part rather than a widget that
    ' happens to sit in one.
    ui.write(editor, "body", "edited")
    back = ui.subject(editor, "doc")
    check("and the record follows the widget", back.body, "edited")
    check("with the other field untouched", back.title, "hello.bas")
    ui.stop()
    ui.close(editor)

    print "-- `to show` makes it read-only, as it does a memo"
    ui.open(viewer)
    check("a shown source cannot be typed into",
          ui.read(viewer, "body", "read_only"), true)
    shown = ui.subject(viewer, "doc")
    ui.write(viewer, "body", "tampered")
    after = ui.subject(viewer, "doc")
    check("and its record does not follow", after.body, shown.body)
    ui.stop()
    ui.close(viewer)

    print "-- the builder: a source a program generates"
    ' §4's other door. A built record gets the declaration's own load-time
    ' rules through `ui.check`, so a generated editor cannot be built wrong
    ' more quietly than a written one.
    built = { kind: "window", name: "gen", options: { title: "Gen" },
              items: [ { kind: "container", word: "column", options: {},
                         items: [ { kind: "part", word: "source",
                                    name: "pane",
                                    options: { language: "gBASIC" } } ] } ] }
    check("a built source passes ui.check", ui.check(built), true)
    ui.open(built)
    check("and is highlighted the same way",
          ui.highlighting(built, "pane").language, "gBASIC")
    check("and does not wrap either",
          ui.read(built, "pane", "wrap"), false)
    ui.stop()
    ui.close(built)

    print "-- refusals, each beside its nearest legal neighbour"
    ' THE CONTROLS ARE THE POINT: `language` and `theme` are not Qt properties,
    ' so without a rule `setProperty` would store a dynamic property that
    ' NOTHING READS -- an option that silently does nothing, which is this
    ' backend's whole failure class.
    refuse("a language on a button",
           "only a `source` carries `language`")
    refuse("a theme that is not one", "is not a theme")
    refuse("a language that is not text", "needs the language's name as text")
    ' AND THE NEIGHBOUR, WHICH IS THE LOAD-BEARING HALF: the same two options
    ' on a real `source` are ACCEPTED. Without it every refusal above is
    ' satisfied by a backend that rejects `language:` and `theme:` outright,
    ' and the feature would be a set of error messages.
    legal = { kind: "window", name: "legal", options: { title: "Legal" },
              items: [ { kind: "container", word: "column", options: {},
                         items: [ { kind: "part", word: "source",
                                    name: "s",
                                    options: { language: "gBASIC",
                                               theme: "light" } } ] } ] }
    ui.open(legal)
    check("while a real source takes both language and theme",
          ui.highlighting(legal, "s").language, "gBASIC")
    ui.close(legal)

    print "-- a theme with no language: a themed plain editor"
    ' ASKED FOR BY gBASIC STUDIO: its editor for a file with no syntax (a .txt,
    ' a LICENSE) could not take a theme, so in a dark Studio it was the one
    ' light pane. A theme alone now gives the editor the theme's background and
    ' text and NO highlighter. The colours are read back with `colors`, what
    ' the part is DRAWN in, because a theme that did nothing would otherwise
    ' read back exactly like one that worked.
    themed = { kind: "window", name: "themed", options: { title: "Themed" },
               items: [ { kind: "container", word: "column", options: {},
                          items: [ { kind: "part", word: "source", name: "d",
                                     options: { theme: "dark" } },
                                   { kind: "part", word: "source", name: "l",
                                     options: { theme: "light" } } ] } ] }
    ui.open(themed)
    dark = ui.read(themed, "d", "colors")
    light = ui.read(themed, "l", "colors")
    check("a dark theme alone gives a dark background", brightness(base_of(dark)) < 384, true)
    check("with text lighter than it",
          brightness(text_of(dark)) > brightness(base_of(dark)), true)
    check("a light theme alone gives a light background", brightness(base_of(light)) > 384, true)
    check("the same colours a highlighted dark source gets",
          dark, dark_code)
    check("and no highlighter, since there is no language",
          is_unknown(ui.highlighting(themed, "d")), true)
    ' THE CONTROL: an editor asking for no theme keeps its own colours, or
    ' "a theme alone applies" is satisfied by colouring every source dark.
    check("while a source with no theme keeps its own background",
          base_of(plain_colors) = base_of(dark), false)
    ui.close(themed)
    ui.open(legal)

    ' ---- THE CARET (§0.32) ---------------------------------------------
    ' ASKED FOR BY THE CONSUMER WITH THE USE THAT JUSTIFIES IT: *"stopped at
    ' line 7 -- put the caret there to see why"*, which is the difference
    ' between an editor you can look at and one you can use.
    '
    ' IT NEEDS A VERB, measured: `textCursor` is neither a Q_PROPERTY nor
    ' invokable by name, both -1, because it answers a QTextCursor where the
    ' by-name route moves QVariants. So it is one of the genuinely unreachable
    ' things, like the highlighter and the margin.
    ui.write(legal, "s", join([ "function total(rows)", "    t = 0",
                                "    for each r in rows",
                                "        t = t + r.amount", "    end for",
                                "    return t", "end function" ], chr(10)))
    ' 1-BASED, WHICH IS §0.29's RULE RATHER THAN A FRESH CHOICE: Qt's own
    ' numbers are 0-based, and gBASIC's diagnostics, `source_outline` and a
    ' mark list are all 1-based -- so a diagnostic's `line:column` goes
    ' straight in and THERE IS NO CONVERSION AT THE CALL SITE.
    check("a fresh caret is at line 1 column 1",
          string(ui.read(legal, "s", "caret").line) + ":" +
          string(ui.read(legal, "s", "caret").column), "1:1")
    ui.set(legal, "s", "caret", { line: 4, column: 9 })
    here = ui.read(legal, "s", "caret")
    check("the caret goes where a diagnostic points",
          string(here.line) + ":" + string(here.column), "4:9")
    check("and reports no selection", string(here.selecting), "false")

    ' THE COLUMN CLAMPS TO ITS OWN LINE, WHERE THE LINE DOES NOT -- and the
    ' clamp is OURS, which this check corrected rather than confirmed:
    ' `movePosition(Right, n)` walks ACROSS block boundaries, so before the fix
    ' column 999 of line 2 landed on line 7 of a seven-line document. A
    ' plausible position in the wrong place, which is the class this backend is
    ' tested against.
    ui.set(legal, "s", "caret", { line: 2, column: 999 })
    far = ui.read(legal, "s", "caret")
    check("a column past the end of its line stays on that line",
          string(far.line), "2")
    ok("and lands one past the last character", far.column = 10)

    ' A `memo` HAS A CARET TOO, which is what says the verb is about a TEXT
    ' EDITOR rather than about `source` -- the same reasoning `ui.highlighting`
    ' rests on one widget along.
    ok("a memo has a caret as well",
       not is_unknown(memo_caret))
    ' AND A PART THAT IS NOT ONE ANSWERS AN ABSENCE rather than refusing:
    ' "where is the caret in this editor's language" has no answer, and
    ' `unknown` is the one that composes with `is_unknown` -- the shape
    ' `ui.dock`, `ui.pane` and `ui.scrolled` all take.
    ' A PART THAT EXISTS AND IS NOT AN EDITOR, which this check had to be
    ' corrected into: the first version named a part that is not there at all,
    ' which RAISES (and rightly -- an absent name is a mistake, where "that is
    ' not an editor" is an answer), and its `or true` made it vacuous besides.
    ' The window is a part of itself (§0.17), so it is the nearest thing to
    ' hand that has no caret.
    ok("a part that is not an editor answers unknown",
       is_unknown(window_caret))

    on error goto next
    ' A LINE PAST THE END IS REFUSED RATHER THAN CLAMPED, because a program
    ' putting the caret where a diagnostic said is working from a model of the
    ' document -- and if that model is stale, clamping puts the caret on the
    ' WRONG LINE and looks like it worked. The message carries the real length.
    ui.set(legal, "s", "caret", { line: 99, column: 1 })
    ok("a line past the end is refused, naming the real length",
       contains(error.message, "this editor holds 7"))
    error.clear()
    ' LINE 0 IS THE 0-BASED CALLER'S MISTAKE, refused by name the way
    ' `ui.mark`'s is, and the message says which numbering is meant.
    ui.set(legal, "s", "caret", { line: 0, column: 1 })
    ok("line 0 is refused and names the numbering",
       contains(error.message, "start at 1"))
    error.clear()
    ' THE CONTROL ON BOTH: a well-formed move is still taken, or the refusals
    ' are satisfied by a verb that refuses everything.
    took = ui.set(legal, "s", "caret", { line: 3, column: 2 })
    ok("and a well-formed move is still taken", took)
    error.clear()
    check("which took", string(ui.read(legal, "s", "caret").line), "3")

    ui.stop()
end program

' A REFUSAL, CAUGHT. Each case is a window built as a RECORD rather than
' declared, because a declaration cannot be written four ways in one file --
' and the rules are the same either way by construction, one checker serving
' both adapters (§0.9).
function refuse(what, needle)
    on error goto caught
    bad = refusal_window(what)
    ui.open(bad)
    print "MISMATCH " + what + " was ACCEPTED"
    return nothing
caught:
    if contains(error.message, needle) then
        print "ok   refused: " + what
    else
        print "MISMATCH " + what + ": the message was " + error.message
    end if
    error.clear()
    return nothing
end function

' "#rrggbb on #rrggbb": the text colour, then the background.
function text_of(c)
    return mid(c.fg, 1, 6)
end function

' a terminal leaves out a colour it does not know (its own background), so
' `none` stands for it
function base_of(c)
    return mid(default(c.base, "#none.."), 1, 6)
end function

function brightness(hex6)
    return (number("0x" + mid(hex6, 0, 2)) + number("0x" + mid(hex6, 2, 2)) +
            number("0x" + mid(hex6, 4, 2)))
end function

function refusal_window(what)
    opts = {}
    word = "source"
    if what = "a language on a button" then
        word = "button"
        opts = { label: "Go", language: "gBASIC" }
    end if
    if what = "a theme that is not one" then
        opts = { language: "gBASIC", theme: "Dark" }
    end if
    if what = "a language that is not text" then
        opts = { language: 42 }
    end if
    return { kind: "window", name: "bad_" + string(len(what)),
             options: { title: "Bad" },
             items: [ { kind: "container", word: "column", options: {},
                        items: [ { kind: "part", word: word, name: "s",
                                   options: opts } ] } ] }
end function
