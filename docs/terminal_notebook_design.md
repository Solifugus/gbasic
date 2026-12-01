# A terminal notebook: `gbasic --notebook`

Status: **Proposal, 2026-12-01; §5 ruled the same day (Esc stops, not F9).**
`source_sections` (§3.2) built. It records what
Matthew asked for, what exists to build it from, the proposal, and the
questions that are his to rule.

## 1. What was asked

Matthew, 2026-12-01, on whether the G-SQL console should be its own tool or a
revision of the prompt:

> In the 1980s, I remember the BASIC editor for the Tandy 1000 computer and it
> was nice the way it worked. Maybe we could do something somewhat that way
> but in notebook fashion.

and, once the direction was agreed:

> We should try to keep what affinities with can with Studio, too. There are
> no line numbers so enter to execute a line is the part we shouldn't do. F5
> is what many people expect.

What the Tandy 1000's screen editor got right, and what this keeps: **the
whole screen is the program**. You move anywhere on it, change what is
there, and the result appears where you are working, with a row of function
keys at the bottom saying what each does. What it did that gBASIC cannot:
Enter stored or ran a numbered line. gBASIC has no line numbers, so here
Enter is only a line break, and **F5 runs**.

The web console (docs/web_openapi_console_design.md §4) becomes the same
notebook served to a browser, behind the allowlist, login, second factor,
grants and audit log already ruled there.

## 2. What there is to build from

- **The live session**, `gbasic --kernel` (docs/kernel_design.md, increments
  1-3): one JSON request a line, chunks run against one scope, a bare
  expression's value answered, stdout and stderr framed apart, diagnostics at
  the document's line, `interrupt`, servers and timers alive between chunks,
  `vars`, spawn from a chunk. Studio runs its notebook on it.
- **Studio's notebook model** (gbasic-studio, `lib/studio_sections.bas`,
  docs/gbasic_execution_boundaries.md here): a section boundary sits only at
  a seam between top-level statements; a run of `''` comments is prose; a
  `'' ---` line is a **step break** (Matthew's design, 2026-11-30), written
  **in the file**, read by plain gBASIC as a comment and by Markdown as a
  rule. Studio's keys: Ctrl+Enter runs a section, Ctrl+Shift+Enter runs it
  and moves to the next. Results live outside the `.bas`.
- **The terminal**: the `term` module (src/term.c: keys including F1-F12 and
  their modifiers, mouse, paste, resize) and the `ui` terminal backend
  (src/modules/ui_tui*.c): a `window` in cells, a `source` editor with marks,
  undo, selection and KDE highlighting, menus on F10, dialogs, the file
  chooser, a status bar.
- **What the terminal lacks**: the `notebook` capability group (`ui.blocks`
  between a source's lines, `ui.fold`, the `markdown` part) is Qt's only
  (docs/tui_design.md §3.2). Studio draws results under sections with it.
- **SQL**: `sql ... end sql` blocks against a `database` declared in an
  earlier chunk already work in the kernel; `gbasic --gsql` is the plain
  line shell.

## 3. The proposal

### 3.1 One program on the `ui` module, not a second editor

`gbasic --notebook FILE.bas` runs `stdlib/notebook.bas` (as `--gsql` runs
`gsql_shell.bas`: a wrapper main.c places in the stdlib directory, so a
`notebook.bas` beside the user is never run in its place). It is a gBASIC
program: one `window` holding one `source` part, the file's text, with each
section's output drawn **between its lines** by `ui.blocks`, a menu bar on
F10, and a status bar that is the function-key row.

So the first increment is a platform one: **the `notebook` group on the
terminal backend**. A block is drawn as rows of cells between two lines of
the editor, which scroll with the text and are never part of it (as Qt's
are: undo, the modified flag and the caret untouched). `tone:` gives the
block its colour (output, error, note). Markdown is drawn as styled text
(headings bold, emphasis, code in the code colour, lists indented, links
underlined), with no pictures. That also lets **Studio's own notebook run
in a terminal**, and the notebook program run on Qt unchanged, which is the
affinity at its strongest: the same calls on both.

### 3.2 Sections are Studio's

The same rule, so a file shows the same sections in both:

- A section boundary only at a seam between top-level statements (or
  between statements of a `program` block's body); a compound statement is
  never split.
- A run of `''` comments is prose, drawn as Markdown in place when the
  caret is elsewhere, as text when it is on it.
- `'' ---` is a step break. **F8** puts one above the caret's statement
  or takes it out, as one undoable edit, as Studio's margin click does.
- A `function`, `shape` or `server` declaration is a section of its own; F5
  on it declares it again (the kernel replaces it, as the prompt does).

**Built 2026-12-01 as `source_sections(text)`** (Q2, ruled: the platform,
agreed with Studio's session), beside `source_outline`. Studio keeps section
identity, reattachment and persistence; the builtin is the derivation only.
`tests/run_source_sections.sh` holds it to 13 fixtures Studio generates from
its own derive (copied by hand), the tree's files, and 600 generated
documents whose sections Python works out from the rule. Twelve defects
planted: ten caught, once the generator wrote a trailing `''` and documents
that do not parse (prose past an error was green on the fixtures alone), and
two equivalent (a prose run cannot start on a statement's own line, and a
line beginning with code is never prose by the line test, so skipping
trailing comments is defence in depth).

### 3.3 Keys

The bottom row always shows these:

| key | does |
|---|---|
| **F5** | run the section the caret is in; its output appears under it |
| Shift+F5 | run every section from the top through this one, in a fresh session |
| F6 | run this section and move to the next (Studio's Ctrl+Shift+Enter) |
| F2 | save (`atomic_replace`); Ctrl+S too |
| F3 | find; Shift+F3 the previous match |
| F8 | step break above this statement, or take it out |
| F10 | menus: File, Edit, Run, View, Help |
| F1 | help: the keys, and `--doc` for the word under the caret |
| **Esc** | close an open menu, dialog or find bar first; else, while a section runs, stop it (a second Esc forces it); else the editor's own (Escape then Tab leaves it) |

**Ctrl+Enter and Ctrl+Shift+Enter run too**, as in Studio, on a terminal
that reports them. Most do not by default: xterm and its kind send Ctrl+Enter
as plain Enter unless `modifyOtherKeys` is on, so the notebook asks for it,
and F5 works everywhere. **Enter is a line break, always.**

**Ctrl+C only ever copies; Esc stops** (Matthew, 2026-12-01: Ctrl-C meaning
both cancel and copy "causes so many mistakes"). Studio made the same
choice the same day (its commit 238e690: Esc is the Run menu's Stop, a
second Esc forcing it; Ctrl+C copy). The worse mistake decides it: copy
taken as stop kills a run or, today, the notebook with unsaved edits, while
stop taken as copy does nothing and the key row says **Esc Stop**. Today a
terminal program dies by Ctrl-C (docs/tui_design.md §2.4: ISIG is left on),
so the notebook needs Ctrl-C delivered as a key instead (Q6), and the kernel
started in a process group of its own, interrupted only by request.

### 3.4 Running: the kernel, in a process of its own

The notebook starts `gbasic --kernel` as a child (`process.start`) and sends
it sections, as Studio does. So a program that crashes, exits or hangs never
takes the notebook with it; Esc interrupts it; a server a section declares
keeps serving between runs; and the protocol is one already tested, against
the same document lines (a diagnostic lands on the line of the file it is
about). Restart is a new kernel (Studio's answer too).

A section's output is kept with its source text as it was run. Editing the
section afterwards marks the output **stale** (dimmed, "edited since run"),
never silently wrong.

Output under a section: stdout, stderr in the error tone, a bare expression's
value, diagnostics in the error tone at their line (also as margin marks), and
the run's time. Records and frames are drawn as tables, cut to the screen's
width and 1000 rows, with a count of what was cut. Long output is folded to
its first lines with a key to open it.

### 3.5 SQL

A SQL section is an ordinary `sql` block:

```basic
database shop = gsql.connect("shop.gsql")
'' ---
sql shop
    select name, city from customer where active order by name
end sql
```

The result is drawn as a table under it. `gbasic --notebook FILE --gsql DB`
starts with that `database` already declared (not written into the file),
and **F7** inserts an empty `sql` block for the last database declared.
Typing SQL needs nothing more: the editor already colours SQL inside `sql`
blocks (d8a6d840).

### 3.6 What is saved

The `.bas` and only the `.bas`: plain gBASIC that `gbasic FILE.bas` runs top
to bottom, step breaks and all. Output is not saved in v1 (Q4). A file
written in the notebook opens in Studio as the same sections, and the
other way round.

### 3.7 The web console, later

The console (§4 of the OpenAPI design) is this model in a browser: the same
sections, the same kernel requests relayed by the server, the same output
records, drawn as HTML. The security belongs on the server side and in
G-SQL: read-only is the connection's grant, not something the page hides,
and every request is written to the audit log before it runs. Nothing in
§3.1-§3.6 is terminal-only except the drawing.

## 4. Increments

1. **The `notebook` group on the terminal backend**: `ui.blocks` (with
   `tone:`, `collapsed:`, table blocks), `ui.fold`, the `markdown` part.
   Every `run_ui_notebook` tier that is not Qt's own runs on it too
   (tests/ui_backend.sh's pass), plus screen goldens through a pty.
2. **`gbasic --notebook`**: open, edit, save, sections, F5/F6/Shift+F5, the
   kernel child, output under sections, stale marks, Esc, the key row.
3. **SQL**: tables, `--gsql DB`, F7.
4. **Prose as Markdown in place**, step breaks on F8, folding.
5. The web console's read-only half, on the OpenAPI design's increment 3.

Each held as the rest of the tree is: driven through a real pty
(tests/term/drive.py) and the backend's screen dump, perturbations planted
and caught.

## 5. Questions (Matthew's)

1. **The name.** `gbasic --notebook FILE`, or should a bare `gbasic FILE`
   in a terminal with no program block offer it? (proposed: the flag only;
   running a file must keep meaning running it)
2. **One section rule or two.** Move Studio's rule into the platform as
   `source_sections(text)`, which Studio would be asked to adopt, or keep it
   in each, held to shared fixtures? (proposed: the platform, since a third
   front end, the web console, needs it too)
3. **Ctrl+Enter.** Ask the terminal for `modifyOtherKeys` so Ctrl+Enter can
   run as in Studio, or leave the terminal's keys alone and use F5 only?
   (proposed: ask for it, restore it on exit as every other mode is
   restored)
4. **Output on disk.** Not saved (v1), or saved beside the file where Studio
   keeps its results, so reopening shows the last run? (proposed: not in
   v1; agree a format with Studio first)
5. **Autosave.** Save on every run, or only on F2? (proposed: F2 only, with
   the title marked modified, as an editor does)
6. **Ctrl-C as an event.** A program on the terminal backend that asks for
   it (a window option, `interrupt: "event"`) gets Ctrl-C as an event it
   handles, rather than dying by it; every other program is unchanged.
   (proposed: yes, in increment 2; the notebook cannot be safe without it)

## 6. Rulings (Matthew, 2026-12-01)

1. **`gbasic --notebook FILE`**, the flag only.
2. **One rule, in the platform**, coordinated with Studio's session: built
   the same day as `source_sections` (§3.2), Studio switching to it once its
   own tier agrees.
3. **Ask for `modifyOtherKeys`**, restored on exit; F5 runs everywhere.
4. **Output not saved in v1**; a format agreed with Studio first.
5. **F2 only**: autosave would save broken half-states.
6. **Ctrl-C only copies, Esc stops** (§3.3), and Studio does the same. The
   platform piece stands: a terminal program may take Ctrl-C as a key
   rather than die by it.
