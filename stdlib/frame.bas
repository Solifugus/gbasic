' SPDX-License-Identifier: Apache-2.0
' Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.

' frame.bas — the structural data-frame layer (statistics_design.md §4).
'
' A frame is a plain record whose fields are equal-length lists (column-major:
' a dict of columns). No new value kind — a frame is inspectable plain data, so
' a column is just a list and the whole univariate-stats surface is ordinary
' list functions: mean(df.age) already works. This module adds the structural
' layer — import, clean, reshape, group, join, inspect — each transform
' returning a NEW frame (PBI copy-on-write makes untouched columns shared).
'
' Missing data is `unknown` (gBASIC's native NA): an empty cell on import
' becomes unknown, and list stats skip it by convention. A frame read through
' a shape, or built from JSON or a database, holds `nothing` where a value was
' absent instead, so the verbs that look for a missing cell take both.
'
' A SHAPE types a frame (docs/shapes_design.md §6.4), as Pandas' `dtype=` or a
' pandera schema does: read_csv(path, invoice) reads each column as its field
' instead of guessing from the cells, to_rows(df, invoice) answers invoices,
' and conform(df, invoice) puts a frame from anywhere into the shape. Each
' converts by the shape's own lock (`r:shape = row`, the shape held in a
' variable), so a frame takes nothing a shaped variable would refuse.
library frame
    ' --- Representation helpers ---

    function _ncols(df)
        return len(keys(df))
    end function

    function _nrows(df)
        names = keys(df)
        if len(names) = 0 then
            return 0
        end if
        return len(df[names[0]])
    end function

    ' Build the row-record for row i (the list-of-records view of one row).
    function _row_at(df, i)
        names = keys(df)
        row = {}
        c = 0
        while c < len(names)
            row[names[c]] = df[names[c]][i]
            c = c + 1
        end while
        return row
    end function

    ' Missing, in either spelling: `unknown` from an untyped read, `nothing`
    ' from a shape, JSON or a database.
    function _absent(v)
        return is_unknown(v) or is_nothing(v)
    end function

    ' A shape's argument checked once, before any cell is read, so a plain
    ' record (or anything else) is refused by the verb that was given it.
    function _need_shape(verb, s)
        on error goto refused
        checked:s = nothing
        return s
    refused:
        error ("frame." + verb + " expects a shape, such as invoice from `shape invoice`; a plain record has no declared form to read by")
    end function

    ' A new frame with the same columns as df but empty.
    function _empty_like(df)
        names = keys(df)
        out = {}
        c = 0
        while c < len(names)
            out[names[c]] = []
            c = c + 1
        end while
        return out
    end function

    ' --- Inspect ---

    function columns(df)
        return keys(df)
    end function

    function shape(df)
        return [_nrows(df), _ncols(df)]
    end function

    ' Inferred type per column (from the first non-missing cell; "unknown" if a
    ' column is empty or all-missing).
    function dtypes(df)
        names = keys(df)
        out = {}
        c = 0
        while c < len(names)
            col = df[names[c]]
            t = "unknown"
            i = 0
            while i < len(col)
                if not _absent(col[i]) then
                    t = type(col[i])
                    break
                end if
                i = i + 1
            end while
            out[names[c]] = t
            c = c + 1
        end while
        return out
    end function

    ' The first n rows as a new frame.
    function head(df, n)
        names = keys(df)
        out = {}
        c = 0
        while c < len(names)
            col = df[names[c]]
            slice = []
            i = 0
            while i < n
                if i < len(col) then
                    append(slice, col[i])
                end if
                i = i + 1
            end while
            out[names[c]] = slice
            c = c + 1
        end while
        return out
    end function

    ' --- Conversions (exact inverses for a well-formed frame) ---

    ' One record per row; with a shape, each row converted into it as
    ' `r:invoice = row` would be: a column the shape lacks is dropped, a field
    ' with no column takes its default or is nothing (warned once each, 2126
    ' and 2127, however many rows follow), and a cell that does not convert is
    ' refused naming its row. Columns are matched to fields as a csv header is
    ' (csv.records(f, shape)): by name, then with case, spaces and `_`
    ' ignored, so `Invoice Date` fills invoice_date; two columns for one field,
    ' or one column for two, are refused (docs/compatibility_1_0.md §5.2
    ' question 4, ruled 2026-12-02: the same file lost a column on one path and
    ' not the other).
    function to_rows(df, shape = nothing)
        if not is_nothing(shape) then
            return _shaped_rows("to_rows", df, _need_shape("to_rows", shape))
        end if
        n = _nrows(df)
        rows = []
        i = 0
        while i < n
            append(rows, _row_at(df, i))
            i = i + 1
        end while
        return rows
    end function

    ' The columns are judged ONCE, before any row, by locking a record of
    ' them all to the shape: that is where 2126 and 2127 are said, even for
    ' a frame with no rows. Its result holds each field no column fills (its
    ' default, or nothing), and every row starts from it, so no row warns again.
    function _shaped_rows(verb, df, shape)
        df = _matched("frame." + verb, df, shape)
        judged = {}
        for each name in keys(df)
            judged[name] = nothing
        end for
        start:shape = judged
        filled = []
        for each name in keys(shape)
            if has(df, name) then
                append(filled, name)
            end if
        end for
        n = _nrows(df)
        rows = []
        i = 0
        while i < n
            append(rows, _shaped_row(verb, start, df, filled, i))
            i = i + 1
        end while
        return rows
    end function

    ' A column's name as a header's is matched the second time: case, spaces
    ' and `_` ignored (src/eval.c shape_column_like's rule).
    function _like(name)
        return lower(replace(replace(name, " ", ""), "_", ""))
    end function

    ' The frame with each column that matches a field only loosely renamed to
    ' the field. A name equal to a field is that field's first; a column left
    ' unmatched keeps its name (and is dropped, 2126, as before).
    function _matched(verb, df, shape)
        fields = keys(shape)
        names = keys(df)
        taken = {}
        for each f in fields
            if has(df, f) then
                taken[f] = f
            end if
        end for
        for each f in fields
            if has(df, f) then
                continue
            end if
            for each c in names
                ' a column named exactly as a field is that field's
                if has(shape, c) or _like(c) != _like(f) then
                    continue
                end if
                for each g in keys(taken)
                    if taken[g] = c then
                        error { message: verb + ": the column '" + c + "' matches both '" + g + "' and '" + f + "'", code: 1003, source: "frame" }
                    end if
                end for
                if has(taken, f) then
                    error { message: verb + ": columns '" + taken[f] + "' and '" + c + "' both match the field '" + f + "'", code: 1003, source: "frame" }
                end if
                taken[f] = c
            end for
        end for
        out = {}
        for each c in names
            renamed = c
            for each f in keys(taken)
                if taken[f] = c then
                    renamed = f
                end if
            end for
            out[renamed] = df[c]
        end for
        return out
    end function

    ' Row i's cells written into its fields, each converting as a write to the
    ' field does. A refusal names the row, counted from 1 as csv.write does.
    function _shaped_row(verb, row, df, filled, i)
        on error goto refused
        for each name in filled
            row[name] = df[name][i]
        end for
        return row
    refused:
        error { message: "frame." + verb + ": row " + string(i + 1) + ": " + error.message, code: error.code, source: error.source }
    end function

    ' The frame put into the shape: its columns the shape's fields in declared
    ' order, each cell converted (to_rows' rules), so a frame from xlsx, grid,
    ' a database or an untyped read_csv holds what the shape says.
    function conform(df, shape)
        rows = _shaped_rows("conform", df, _need_shape("conform", shape))
        out = {}
        for each name in keys(shape)
            out[name] = []
        end for
        for each r in rows
            for each name in keys(shape)
                append(out[name], r[name])
            end for
        end for
        return out
    end function

    function from_rows(rows)
        if len(rows) = 0 then
            return {}
        end if
        names = keys(rows[0])
        df = {}
        c = 0
        while c < len(names)
            df[names[c]] = []
            c = c + 1
        end while
        i = 0
        while i < len(rows)
            c = 0
            while c < len(names)
                append(df[names[c]], rows[i][names[c]])
                c = c + 1
            end while
            i = i + 1
        end while
        return df
    end function

    ' --- Select / reshape (each returns a new frame) ---

    ' Keep the named columns, in the order given.
    function select(df, cols)
        out = {}
        c = 0
        while c < len(cols)
            if has(df, cols[c]) then
                out[cols[c]] = df[cols[c]]
            end if
            c = c + 1
        end while
        return out
    end function

    ' Drop the named columns.
    function drop(df, cols)
        names = keys(df)
        out = {}
        c = 0
        while c < len(names)
            if not contains(cols, names[c]) then
                out[names[c]] = df[names[c]]
            end if
            c = c + 1
        end while
        return out
    end function

    ' Rename columns via a record mapping {old: new}; unlisted columns keep
    ' their names and order.
    function rename(df, mapping)
        names = keys(df)
        out = {}
        c = 0
        while c < len(names)
            nm = names[c]
            if has(mapping, nm) then
                out[mapping[nm]] = df[nm]
            else
                out[nm] = df[nm]
            end if
            c = c + 1
        end while
        return out
    end function

    ' Keep rows for which pred(row) is true. pred is a user function value
    ' taking a row-record and returning a boolean.
    function filter(df, pred)
        names = keys(df)
        n = _nrows(df)
        out = _empty_like(df)
        i = 0
        while i < n
            if pred(_row_at(df, i)) then
                c = 0
                while c < len(names)
                    append(out[names[c]], df[names[c]][i])
                    c = c + 1
                end while
            end if
            i = i + 1
        end while
        return out
    end function

    ' Add (or replace) a column computed per row by fn(row).
    function with_column(df, name, fn)
        n = _nrows(df)
        col = []
        i = 0
        while i < n
            append(col, fn(_row_at(df, i)))
            i = i + 1
        end while
        out = df
        out[name] = col
        return out
    end function

    ' Retype one column to "number" or "string". Missing cells stay as they were;
    ' values that cannot become numbers become unknown.
    function coerce(df, colname, typename)
        src = df[colname]
        newcol = []
        i = 0
        while i < len(src)
            v = src[i]
            if _absent(v) then
                append(newcol, v)
            else
                if typename = "number" then
                    if is_number(v) then
                        append(newcol, v)
                    else
                        s = trim(string(v))
                        if _looks_numeric(s) then
                            append(newcol, number(s))
                        else
                            append(newcol, unknown)
                        end if
                    end if
                else
                    append(newcol, string(v))
                end if
            end if
            i = i + 1
        end while
        out = df
        out[colname] = newcol
        return out
    end function

    ' Replace missing cells in one column with a fixed value.
    function fill_missing(df, colname, value)
        src = df[colname]
        newcol = []
        i = 0
        while i < len(src)
            if _absent(src[i]) then
                append(newcol, value)
            else
                append(newcol, src[i])
            end if
            i = i + 1
        end while
        out = df
        out[colname] = newcol
        return out
    end function

    ' Drop every row that has any missing cell.
    function drop_missing(df)
        names = keys(df)
        n = _nrows(df)
        out = _empty_like(df)
        i = 0
        while i < n
            ok = true
            c = 0
            while c < len(names)
                if _absent(df[names[c]][i]) then
                    ok = false
                    break
                end if
                c = c + 1
            end while
            if ok then
                c = 0
                while c < len(names)
                    append(out[names[c]], df[names[c]][i])
                    c = c + 1
                end while
            end if
            i = i + 1
        end while
        return out
    end function

    ' Drop duplicate rows, keeping first occurrence (compared by serialization).
    ' Core `unique`, which decides a duplicate with `=` -- the same question this
    ' used to ask by SERIALIZING each row to a binary blob and searching a growing
    ' list of blobs, an allocation per row. That shape existed only because `unique`
    ' REFUSED records, asking for orderability in order to decide equality; it takes
    ' them as of 0.6.0, so the hand-written version is gone. Same answer (deep
    ' equality, first occurrence kept) and no `serialize` in the path.
    function dedupe(df)
        if _nrows(df) = 0 then
            return _empty_like(df)
        end if
        return from_rows(unique(to_rows(df)))
    end function

    ' Order comparison that sends `unknown` to the end; otherwise the native
    ' `<` on numbers or strings.
    ' Core `sort` by the column, which is what the hand-written insertion sort here
    ' used to be. TWO THINGS MADE THE MIGRATION POSSIBLE, both in 0.6.0: `sort`
    ' learned to take a field, and core and this library AGREED about where an
    ' absence goes. They had disagreed -- this ranked an absence LAST and core
    ' ranked it FIRST -- which increment 2 found and PINNED rather than resolved,
    ' because `ORDER BY x ASC` puts NULLs last in PostgreSQL and Oracle and first in
    ' MySQL and SQLite, so there was no convention to appeal to. Matthew ruled LAST
    ' on 2026-10-07 and core moved.
    '
    ' AND IT FIXES A DEFECT THE OLD VERSION HAD: `_less` guarded `is_unknown`, and
    ' `is_unknown(nothing)` is FALSE, so a column holding `nothing` fell through to
    ' `a < b` and RAISED mid-sort ("unknown and nothing support only = and !="). A
    ' frame built from JSON, a database or `read_csv` holds `nothing` wherever a
    ' value was absent, so sorting such a column could not be done at all. Core
    ' `sort` treats both absences alike and puts both last.
    '
    ' Still stable, which core `sort` now guarantees for portability, so ties keep
    ' input order exactly as the insertion sort did.
    '
    ' frame.sort_by(df, by, options) (2026-11-28): `by` a column's name or a list
    ' of them, `options` { descending: true } or { descending: ["amount"] }, so
    ' the order is exactly sort(frame.to_rows(df), { by, descending })'s without
    ' a row made: frame.head(frame.sort_by(t, ["amount", "id"],
    ' { descending: ["amount"] }), 10) is a top ten.
    function sort_by(df, by, options = nothing)
        if _nrows(df) = 0 then
            return _empty_like(df)
        end if
        if type(by) = "text" and is_nothing(options) then
            if not has(df, by) then
                ' every row's key is missing, so a stable sort keeps the order
                return df
            end if
            ' the order by sort's own comparison and gate, computed in C and
            ' the rows taken by it (_frame.order, _frame.take; columnar §8.6)
            return _frame.take(df, _frame.order(df[by], by))
        end if
        return _frame.take(df, _frame.order_by(df, by, options))
    end function

    ' --- Numeric-string helpers (used by read_csv inference and coerce) ---

    ' True if s is a plain decimal number (optional sign, digits, at most one
    ' dot). Scientific notation is intentionally excluded so inference never
    ' hands number() a string it would reject.
    function _looks_numeric(s)
        t = trim(s)
        n = len(t)
        if n = 0 then
            return false
        end if
        i = 0
        c0 = code(mid(t, 0, 1))
        if c0 = 43 then
            i = 1
        end if
        if c0 = 45 then
            i = 1
        end if
        digits = 0
        dots = 0
        while i < n
            c = code(mid(t, i, 1))
            if c >= 48 then
                if c <= 57 then
                    digits = digits + 1
                else
                    if c = 46 then
                        dots = dots + 1
                        if dots > 1 then
                            return false
                        end if
                    else
                        return false
                    end if
                end if
            else
                if c = 46 then
                    dots = dots + 1
                    if dots > 1 then
                        return false
                    end if
                else
                    return false
                end if
            end if
            i = i + 1
        end while
        if digits = 0 then
            return false
        end if
        return true
    end function

    ' True if s is an integer that would lose precision as a double: a leading
    ' zero (zip/account codes) or more than 15 digits. Such columns are kept as
    ' strings on import (statistics_design.md §4.1).
    function _is_id_like(s)
        t = trim(s)
        n = len(t)
        if n = 0 then
            return false
        end if
        start = 0
        c0 = code(mid(t, 0, 1))
        if c0 = 43 then
            start = 1
        end if
        if c0 = 45 then
            start = 1
        end if
        i = start
        while i < n
            c = code(mid(t, i, 1))
            if c < 48 then
                return false
            end if
            if c > 57 then
                return false
            end if
            i = i + 1
        end while
        digits = n - start
        if digits = 0 then
            return false
        end if
        if digits > 1 then
            if code(mid(t, start, 1)) = 48 then
                return true
            end if
        end if
        if digits > 15 then
            return true
        end if
        return false
    end function

    ' A grouping signature, for grouping and join keys: equal keys have equal
    ' signatures, so a record keyed by one is their hash map. `serialize` records whether a number is EXACT since
    ' version 3, and `=` does not ask: an exact 3 and a computed 3.0 are equal
    ' and must be one group. So a number the double holds without loss is
    ' signed by its double, and one it cannot hold (an exact integer past 2^53)
    ' keeps its exact form, which is what `=` decides too. A number nested
    ' inside a record or array key is signed as it is. `1e0`, not `1.0`: since
    ' exact decimals `1.0` is exact, and `v * 1.0` would keep 2^53 + 1 exact and
    ' sign it as 2^53 (run_serialize's frame tier, measured).
    function _sig(v)
        if type(v) = "number" then
            if v * 1e0 = v then return serialize(v * 1e0)
        end if
        return serialize(v)
    end function

    ' --- Group / summarize (split-apply-combine) ---
    '
    ' Split df into per-group sub-frames by the `by` column, apply each
    ' aggregator to its sub-frame, and combine into a new frame. `aggs` is a
    ' record {out_name: fn(group_frame) -> value}; each fn is a user function
    ' value (e.g. function avg_age(g) return mean(g.age) end function). The
    ' result has the `by` column (one row per distinct value, in first-seen
    ' order) plus one column per aggregator.
    function summarize(df, by, aggs)
        ' The groups are found and each group's rows taken in C
        ' (_frame.group, _frame.take; columnar_analytics_design §8.6): keys
        ' in first-seen order, two keys one group exactly when _sig says so,
        ' each sub-frame's fields the kind they were. It was a scan of every
        ' row per group in gBASIC, 4.4 s at a million rows.
        aggnames = keys(aggs)
        out = {}
        out[by] = []
        for each a in aggnames
            out[a] = []
        next
        if _nrows(df) = 0 then
            return out
        end if
        grp = _frame.group(df[by])
        for each groupkey, g in grp.keys
            sub = _frame.take(df, grp.rows[g])
            append(out[by], groupkey)
            for each a in aggnames
                fn = aggs[a]
                append(out[a], fn(sub))
            next
        next
        return out
    end function

    ' --- Join ---
    '
    ' Inner join of two frames on a shared key column. Output is all of left's
    ' columns followed by right's non-key columns; a right column whose name
    ' collides with a left column is suffixed "_right". Every matching pair of
    ' rows produces one output row.
    function join(left, right, key)
        lnames = keys(left)
        rnames = keys(right)

        out = {}
        c = 0
        while c < len(lnames)
            out[lnames[c]] = []
            c = c + 1
        end while

        ' Output name for each right column ("" marks the key, which is skipped).
        routnames = []
        c = 0
        while c < len(rnames)
            rn = rnames[c]
            if rn = key then
                append(routnames, "")
            else
                oname = rn
                if has(out, rn) then
                    oname = rn + "_right"
                end if
                out[oname] = []
                append(routnames, oname)
            end if
            c = c + 1
        end while

        ' The matches are found by hash and the joined rows gathered in C
        ' (_frame.join_index, _frame.take; columnar §8.6): left order, each
        ' left row's matches in right order, as the pairwise scan gave them.
        if _nrows(left) = 0 or _nrows(right) = 0 then
            return out
        end if
        pairs = _frame.join_index(left[key], right[key])
        lt = _frame.take(left, pairs.left)
        rt = _frame.take(right, pairs.right)
        for each nm in lnames
            out[nm] = lt[nm]
        next
        for each rn, c in rnames
            if rn != key then
                out[routnames[c]] = rt[rn]
            end if
        next
        return out
    end function

    ' --- CSV import / export ---
    '
    ' read_csv(path, shape) reads each column as the shape's field, through
    ' csv.records(f, shape): the header matched once, by name and then with
    ' case, spaces and `_` ignored; a column no field matches dropped and a
    ' field no column matches its default or nothing, each warned once; a cell
    ' that does not convert refused naming its line and column; an empty cell
    ' `nothing` outside a text field. The columns are the shape's fields, in
    ' declared order, whatever order the file had them in.
    '
    ' Without a shape, read_csv infers each column's type: a column becomes numeric only when
    ' every non-empty cell is a plain decimal AND none is ID-like (leading zero
    ' or > 15 digits — kept as strings to avoid silent precision loss, §4.1).
    ' Empty cells become `unknown`. Fields are read by `csv.records`, so a quoted
    ' comma, a quoted line break and a doubled quote are one field, and a record
    ' whose field count differs from the header's raises naming its line rather
    ' than being padded or dropped (docs/csv_design.md).
    function read_csv(path, shape = nothing)
        if not is_nothing(shape) then
            return _read_csv_shaped(path, _need_shape("read_csv", shape))
        end if
        source{file}= path

        ' Header -> trimmed column names, in order; then raw text cells per column.
        names = []
        raw = []
        ncol = 0
        first = true
        for each cells, at in csv.records(source, { header: false })
            if first then
                for each h in cells
                    append(names, trim(h))
                    append(raw, [])
                end for
                ncol = count(names)
                first = false
            else
                if count(cells) != ncol then
                    error ("frame.read_csv: line " + string(at.line) + " of " + string(path) + " has " + string(count(cells)) + " fields where the header has " + string(ncol))
                end if
                c = 0
                while c < ncol
                    append(raw[c], cells[c])
                    c = c + 1
                end while
            end if
        end for
        if first then
            return {}
        end if

        ' Infer per column, then build the typed column.
        df = {}
        c = 0
        while c < ncol
            col = raw[c]
            numeric = true
            anyval = false
            i = 0
            while i < len(col)
                cell = trim(col[i])
                if len(cell) > 0 then
                    anyval = true
                    if not _looks_numeric(cell) then
                        numeric = false
                    end if
                    if _is_id_like(cell) then
                        numeric = false
                    end if
                end if
                i = i + 1
            end while
            if not anyval then
                numeric = false
            end if

            out = []
            i = 0
            while i < len(col)
                cell = trim(col[i])
                if len(cell) = 0 then
                    append(out, unknown)
                else
                    if numeric then
                        append(out, number(cell))
                    else
                        append(out, col[i])
                    end if
                end if
                i = i + 1
            end while
            df[names[c]] = out
            c = c + 1
        end while
        return df
    end function

    function _read_csv_shaped(path, shape)
        source{file}= path
        names = keys(shape)
        df = {}
        for each name in names
            df[name] = []
        end for
        for each r in csv.records(source, shape)
            for each name in names
                append(df[name], r[name])
            end for
        end for
        return df
    end function

    ' Write a frame to CSV. Missing cells are written as empty fields, and a
    ' field is quoted when it holds a comma, a quote or a line break, so the
    ' file reads back as it was written (csv.write, docs/csv_design.md §6).
    function write_csv(df, path)
        names = keys(df)
        n = _nrows(df)
        rows = []
        i = 0
        while i < n
            row = []
            for each name in names
                append(row, df[name][i])
            end for
            append(rows, row)
            i = i + 1
        end while
        sink{file}= path
        csv.write(sink, rows, { names: names })
        return path
    end function

    ' --- Pretty-print ---

    function _cell_str(v)
        if _absent(v) then
            return ""
        end if
        return string(v)
    end function

    function _pad(s, w)
        out = s
        while len(out) < w
            out = out + " "
        end while
        return out
    end function

    ' Print df as an aligned text table (header, dashed rule, rows). Returns the
    ' frame so it can be chained.
    function show(df)
        names = keys(df)
        n = _nrows(df)

        ' Column widths: max of header and every cell.
        widths = []
        c = 0
        while c < len(names)
            w = len(names[c])
            i = 0
            while i < n
                cw = len(_cell_str(df[names[c]][i]))
                if cw > w then
                    w = cw
                end if
                i = i + 1
            end while
            append(widths, w)
            c = c + 1
        end while

        ' Header.
        line = ""
        c = 0
        while c < len(names)
            if c > 0 then
                line = line + "  "
            end if
            line = line + _pad(names[c], widths[c])
            c = c + 1
        end while
        print(line)

        ' Rule.
        line = ""
        c = 0
        while c < len(names)
            if c > 0 then
                line = line + "  "
            end if
            d = 0
            while d < widths[c]
                line = line + "-"
                d = d + 1
            end while
            c = c + 1
        end while
        print(line)

        ' Rows.
        i = 0
        while i < n
            line = ""
            c = 0
            while c < len(names)
                if c > 0 then
                    line = line + "  "
                end if
                line = line + _pad(_cell_str(df[names[c]][i]), widths[c])
                c = c + 1
            end while
            print(line)
            i = i + 1
        end while
        return df
    end function
end library
