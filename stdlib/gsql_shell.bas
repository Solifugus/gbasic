' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.

' gsql_shell: a SQL prompt on a G-SQL database, what `gbasic --gsql PATH`
' runs. Statements end with `;` (outside quotes and comments) and may span
' lines; a line starting with `.` is a command (.help). BEGIN, COMMIT and
' ROLLBACK are the connection's begin, commit and rollback, since G-SQL takes
' them by its protocol and not as SQL text.
'
' Who may use it is the operating system's: a database's directory is 0700,
' so only the user that owns it reaches its owner. A person at a terminal gets
' the prompt's line editing and its own history; a pipe gets no prompt, and
' the first error ends the run with exit status 1, so a script cannot go on
' past a statement that failed.
'
' usage: gbasic --gsql DATABASE [--create]

library gsql_shell
    load gsql

    ' args: [database, --create?]; answers the exit status
    function run(args)
        if count(args) < 1 then
            print to error "usage: gbasic --gsql DATABASE [--create]"
            return 2
        end if
        path = args[0]
        create = false
        for each a, i in args
            if i > 0 then
                if a = "--create" then
                    create = true
                else
                    print to error "gbasic --gsql: unknown option '" + a + "' (the option is: --create)"
                    return 2
                end if
            end if
        next
        db = _open(path, create)
        if is_unknown(db) then
            return 1
        end if
        interactive = _cli.interactive()
        hist = _history_path()
        if interactive then
            print "G-SQL " + path + ". A statement ends with ';'; .help for the commands, .quit to leave."
        end if
        st = { db: db, interactive: interactive, in_txn: false, status: 0, quit: false }
        buffer = ""
        while not st.quit
            prompt = "gsql> "
            if st.in_txn then
                prompt = "gsql*> "
            end if
            if trim(buffer) != "" then
                prompt = "  ...> "
            end if
            line = _cli.read_line(prompt, hist)
            if is_unknown(line) then
                if trim(_strip_comments(buffer)) != "" then
                    st = _failed(st, "the input ended inside a statement with no ';': " + _brief(buffer))
                end if
                st.quit = true
            else if trim(buffer) = "" and starts_with(trim(line), ".") then
                st = _command(st, trim(line))
            else
                buffer = buffer + line + "\n"
                parts = _split_statements(buffer)
                buffer = parts.rest
                for each sql in parts.statements
                    if not st.quit then
                        st = _statement(st, sql)
                    end if
                next
            end if
        end while
        if st.in_txn then
            st.db.rollback()
            print to error "the open transaction was rolled back"
        end if
        st.db.close()
        return st.status
    end function

    function _open(path, create)
        on error goto next
        db = gsql.connect(path, { create: create })
        if error then
            print to error "gbasic --gsql: " + error.message
            if not create and contains(error.message, "NOT_FOUND") then
                print to error "  (--create makes a new database there)"
            end if
            return unknown
        end if
        return db
    end function

    ' where the history is kept: GBASIC_GSQL_HISTORY ("" for none), else
    ' beside the platform's other per-user data
    function _history_path()
        e = env("GBASIC_GSQL_HISTORY")
        if not is_unknown(e) then
            return e
        end if
        d = user_data_dir("gbasic")
        if is_unknown(d) then
            return ""
        end if
        on error goto next
        if not exists(d) then
            make_dir(d, { parents: true })
        end if
        if error then
            return ""
        end if
        return join_path(d, "gsql_history")
    end function

    ' a statement that failed: said on stderr; a pipe ends there
    function _failed(st, message)
        print to error "error: " + message
        st.status = 1
        if not st.interactive then
            st.quit = true
        end if
        return st
    end function

    function _brief(sql)
        one = trim(replace(sql, "\n", " "))
        if len(one) > 60 then
            return left(one, 57) + "..."
        end if
        return one
    end function

    ' The statements in `text` that are complete, each without its `;` (an
    ' empty one left out), what follows the last `;`, how many `;` ended
    ' something, and the quote or comment still open at the end ("" for none):
    ' a `;` counts outside 'text', "names" and comments (-- to the end of the
    ' line, /* to */). The text is ended, as SQLite's sqlite3_complete has it,
    ' when one `;` was found, nothing but comments follows, and nothing but a
    ' -- comment is open (the oracle in tests/run_gsql_shell.sh is SQLite's).
    function _split_statements(text)
        out = []
        start = 0
        ends = 0
        quote = ""
        i = 0
        n = len(text)
        while i < n
            c = mid(text, i, 1)
            if quote = "--" then
                if c = "\n" then
                    quote = ""
                end if
            else if quote = "/*" then
                if c = "*" and mid(text, i + 1, 1) = "/" then
                    quote = ""
                    i = i + 1
                end if
            else if quote != "" then
                if c = quote then
                    quote = ""
                end if
            else if c = "'" or c = "\"" then
                quote = c
            else if c = "-" and mid(text, i + 1, 1) = "-" then
                quote = "--"
                i = i + 1
            else if c = "/" and mid(text, i + 1, 1) = "*" then
                quote = "/*"
                i = i + 1
            else if c = ";" then
                ends = ends + 1
                one = mid(text, start, i - start)
                if trim(_strip_comments(one)) != "" then
                    append(out, one)
                end if
                start = i + 1
            end if
            i = i + 1
        end while
        if quote = "--" then
            quote = ""
        end if
        return { statements: out, rest: mid(text, start), ends: ends, open: quote }
    end function

    ' whether `text` is ended, as split_statements says it
    function _is_ended(text)
        p = _split_statements(text)
        return p.ends > 0 and p.open = "" and trim(_strip_comments(p.rest)) = ""
    end function

    ' text with its SQL comments removed (quotes kept), to tell an empty
    ' statement from one that is only a comment
    function _strip_comments(text)
        out = ""
        quote = ""
        i = 0
        n = len(text)
        while i < n
            c = mid(text, i, 1)
            if quote = "--" then
                if c = "\n" then
                    quote = ""
                    out = out + c
                end if
            else if quote = "/*" then
                if c = "*" and mid(text, i + 1, 1) = "/" then
                    quote = ""
                    i = i + 1
                end if
            else
                if quote != "" then
                    if c = quote then
                        quote = ""
                    end if
                else if c = "'" or c = "\"" then
                    quote = c
                else if c = "-" and mid(text, i + 1, 1) = "-" then
                    quote = "--"
                    i = i + 1
                    c = ""
                else if c = "/" and mid(text, i + 1, 1) = "*" then
                    quote = "/*"
                    i = i + 1
                    c = ""
                end if
                out = out + c
            end if
            i = i + 1
        end while
        return out
    end function

    ' BEGIN, COMMIT and ROLLBACK, which G-SQL takes by its protocol
    function _transaction_word(sql)
        w = lower(trim(_strip_comments(sql)))
        w = replace(replace(w, "\n", " "), "\t", " ")
        if contains(["begin", "begin transaction", "start transaction", "begin work"], w) then
            return "begin"
        else if contains(["begin read", "begin read only", "start transaction read only"], w) then
            return "begin read"
        else if contains(["commit", "commit transaction", "commit work", "end", "end transaction"], w) then
            return "commit"
        else if contains(["rollback", "rollback transaction", "rollback work", "abort"], w) then
            return "rollback"
        end if
        return ""
    end function

    function _statement(st, sql)
        on error goto next
        word = _transaction_word(sql)
        if word = "begin" or word = "begin read" then
            if st.in_txn then
                return _failed(st, "a transaction is already open; COMMIT or ROLLBACK it first")
            end if
            if word = "begin read" then
                st.db.begin("read")
            else
                st.db.begin()
            end if
            if error then
                return _failed(st, error.message)
            end if
            st.in_txn = true
            print "BEGIN"
            return st
        else if word = "commit" or word = "rollback" then
            if not st.in_txn then
                return _failed(st, "no transaction is open")
            end if
            if word = "commit" then
                st.db.commit()
            else
                st.db.rollback()
            end if
            st.in_txn = false
            if error then
                return _failed(st, error.message)
            end if
            print upper(word)
            return st
        end if
        r = st.db.exec(sql)
        if error then
            return _failed(st, error.message)
        end if
        if has(r, "rows") then
            names = []
            if count(r.rows) > 0 then
                names = keys(r.rows[0])
            else
                for each c in st.db.columns(sql)
                    append(names, c.name)
                next
            end if
            for each l in _table_lines(names, r.rows)
                print l
            next
        else if is_unknown(r.rows_affected) or is_nothing(r.rows_affected) then
            print r.command
        else
            print r.command + " " + string(r.rows_affected)
        end if
        return st
    end function

    ' a value as a cell shows it: NULL for an absence, text as it is
    function _cell(v)
        if is_unknown(v) or is_nothing(v) then
            return "NULL"
        end if
        return string(v)
    end function

    ' The rows as an aligned table, a header and a rule above, the count below:
    ' numbers and money to the right, the rest to the left. Widths count
    ' characters.
    function _table_lines(names, rows)
        widths = []
        right_aligned = []
        for each nm in names
            append(widths, len(nm))
            append(right_aligned, count(rows) > 0)
        next
        cells = []
        for each row in rows
            line = []
            for each nm, k in names
                v = row[nm]
                t = _cell(v)
                if len(t) > widths[k] then
                    widths[k] = len(t)
                end if
                if not (is_unknown(v) or is_nothing(v) or type(v) = "number" or type(v) = "money") then
                    right_aligned[k] = false
                end if
                append(line, t)
            next
            append(cells, line)
        next
        out = []
        head = []
        rule = []
        last = count(names) - 1
        for each nm, k in names
            if k = last then
                append(head, nm)
            else
                append(head, _pad(nm, widths[k], false))
            end if
            append(rule, repeat("-", widths[k]))
        next
        append(out, join(head, " | "))
        append(out, join(rule, "-+-"))
        for each line in cells
            shown = []
            for each t, k in line
                if k = last and not right_aligned[k] then
                    append(shown, t)
                else
                    append(shown, _pad(t, widths[k], right_aligned[k]))
                end if
            next
            append(out, join(shown, " | "))
        next
        if count(rows) = 1 then
            append(out, "(1 row)")
        else
            append(out, "(" + string(count(rows)) + " rows)")
        end if
        return out
    end function

    function _pad(t, width, at_right)
        if at_right then
            return repeat(" ", width - len(t)) + t
        end if
        return t + repeat(" ", width - len(t))
    end function

    function _command(st, line)
        words = split(line)
        cmd = lower(words[0])
        if cmd = ".quit" or cmd = ".exit" or cmd = ".q" then
            st.quit = true
        else if cmd = ".help" then
            print "  a statement ends with ';' and may span lines"
            print "  BEGIN [READ], COMMIT, ROLLBACK   a transaction (the prompt shows gsql*>)"
            print "  .tables                          the tables and views"
            print "  .schema [NAME]                   CREATE statements, all or NAME's"
            print "  .quit                            leave (also end of input, Ctrl-D)"
        else if cmd = ".tables" then
            for each t in _schema_items(st.db)
                if t.kind = "table" or t.kind = "view" then
                    print t.kind + " " + t.name
                end if
            next
        else if cmd = ".schema" then
            want = ""
            if count(words) > 1 then
                want = lower(words[1])
            end if
            found = false
            for each t in _schema_items(st.db)
                if want = "" or lower(t.name) = want or lower(t.of) = want then
                    print t.sql
                    found = true
                end if
            next
            if not found and want != "" then
                st = _failed(st, "no table or view named " + words[1])
            end if
        else
            st = _failed(st, "unknown command " + words[0] + " (.help lists them)")
        end if
        return st
    end function

    ' The schema's statements as { kind, name, of, sql }, read from a
    ' schema-only dump: `of` is the table an index or constraint belongs to.
    function _schema_items(db)
        f = temp_file()
        db.dump(string(f), { schema_only: true })
        text = read(f)
        delete(f)
        items = []
        for each one in _split_statements(text).statements
            sql = trim(_strip_comments(one))
            if sql != "" then
                w = split(replace(sql, "\n", " "))
                kind = lower(w[1])
                name = w[2]
                of = name
                if kind = "unique" and count(w) > 5 then
                    kind = "index"
                    name = w[3]
                    of = w[5]
                else if kind = "index" and count(w) > 4 then
                    of = w[4]
                else if kind = "table" and lower(w[0]) = "alter" then
                    kind = "constraint"
                    of = w[2]
                    name = w[5]
                end if
                append(items, { kind: kind, name: name, of: of, sql: sql + ";" })
            end if
        next
        return items
    end function
end library
