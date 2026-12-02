# Every common widget, before 1.0

Status: **Proposal, 2026-12-01; Matthew's answers the same day in §6.
#1 radio buttons BUILT the same day (tests/run_ui_radios.sh); #2 date, time and
datetime entry the same day (tests/run_ui_dates.sh), the terminal's calendar
opened by F4 (a press on a ▾ to open it is still to do); #3 the calendar
the same day (tests/run_ui_calendar.sh); #6 progress the same day
(tests/run_ui_progress.sh); #4 number stepping and #5 the slider the same day
(tests/run_ui_steps.sh; a stepped money field is still to do); #7 the list
choosing many the same day (tests/run_ui_chosen.sh), with scifi-writer's
checklist: check cells, typed cells, a program's put, a table's `changed`
(on the terminal a text cell of a `to edit` table still takes no typing);
#8 the editable choice the same day (tests/run_ui_combo.sh); #13 the switch
2026-12-02 (tests/run_ui_switch.sh; the terminal draws `[ ON]`/`[OFF]`); #10
the collapsible group the same day (tests/run_ui_collapse.sh; its head
`group extra "Extra"( collapsible: true )`); #12 the search field the same day
(tests/run_ui_search.sh; Escape empties one holding text on both); #11 the
masked field the same day (tests/run_ui_mask.sh; the terminal reads Qt's mask
language as a probe of Qt 6 measured it); #14 `ui.ask` the same day
(tests/run_ui_ask_text.sh); #17 `ui.notify` the same day (tests/run_ui_notify.sh); #15 and #16 the colour
and font choosers the same day (tests/run_ui_pickers.sh; a ninth capability
group, `pickers`, which a terminal has not: there each answers unknown and
says so once, as §6 answer 3 rules); #9 the picture the same day
(tests/run_ui_picture.sh; the `figures` group's, a placeholder on the
terminal).** What the `ui` vocabulary lacks against what
a GUI toolkit is expected to give, and how each is to be spelled and drawn.

## 1. What was asked

Matthew, 2026-12-01, after Studio asked for radio buttons:

> We should not be waiting until they are asked for because then we will
> require a new release any time we need a new widget. We need to have all
> the common widget types one would expect for developing GUI applications.
> This was an oversight that will need to be taken care of before the 1.0
> release.

So the list is made from what toolkits give, not from what has been asked:
Qt's widgets, the Windows common controls, HTML's form controls and Tk's,
taking what all or most of them have.

## 2. What there is

| kind | parts and verbs |
|---|---|
| layout | `row`, `column`, `form`, `cells` (a grid), `group` (a framed box), `split`, `scroll`, `tabs`/`tab`, `stretch`, `separator` |
| text in | `field` (one line; `secret`, `hint`, `max_length`, `type:` converting), `memo` (many lines), `source` (a code editor) |
| choosing | `check`, `choice` (a drop-down), `button` |
| showing | `text` (a label), `markdown` (formatted, with links), `table`, `tree` |
| window | `menu`, `popup`, `toolbar`, `status`, `docks`/`dock`, modal windows |
| dialogs | `ui.inform`, `ui.confirm`, `ui.choose_file`, `ui.choose_save`, `ui.choose_folder` |
| other | `tip:` (a tooltip), icons, the clipboard, `ui.capture` |

## 3. What is missing, and the proposal for each

The rule for spelling is Matthew's (less to remember): **an option on a part
that already exists** where the new thing is that part drawn differently, and
**a new word** only for a new kind of thing. Every one is drawn on Qt **and**
on the terminal backend; where a terminal cannot draw it, the application
goes on (§6.3): a placeholder saying so, never a refusal.

| # | widget | spelling | Qt | terminal |
|---|---|---|---|---|
| 1 | **radio buttons** (one of several, all shown) | `choice mode( options: [...], radios: true )`, across; `down: true` stacks | a QComboBox subclass drawing QRadioButtons, so every choice path holds | `(•) Normal  ( ) Extended`, ←/→ and a click |
| 2 | **date, time and datetime entry** | a `field` whose `type:` is `{date}`, `{time}` or `{datetime}` gets the picker itself | QDateEdit / QTimeEdit / QDateTimeEdit with the calendar popup | the field, and F4 or a click opens a month grid |
| 3 | **calendar** (a month always shown) | `calendar due( label: "Due" )`, a new word: it is a different thing on the screen | QCalendarWidget | a month grid of cells |
| 4 | **number stepping** (spin box) | a `field` with `type: {number}` (or money) and `step:`, with `min:`/`max:` | QSpinBox / QDoubleSpinBox | the field with ▲▼, ↑/↓ step |
| 5 | **slider** | the same field with `slider: true` | QSlider | `├────●────┤`, ←/→ step |
| 6 | **progress bar** | `progress load( max: 100 )`, a new word; no `max` for "working, length unknown" | QProgressBar | `[█████░░░░░] 52%` |
| 7 | **a list, one or many chosen** | `table` with `multi: true` for many; a table with one column and `headings: false` is the plain list | the table's selection mode | Space marks a row |
| 8 | **editable choice** (pick or type) | `choice ... editable: true` | QComboBox setEditable | the field with ▼ opening the list |
| 9 | **picture** | `picture logo( file: "logo.png" )` or SVG text (a chart's) | QLabel with a pixmap / the SVG renderer | a placeholder: `[picture logo.png: not shown in a terminal]` |
| 10 | **collapsible section** | `group ... collapsible: true` (`collapsed: true` to start shut) | a checkable group whose contents hide | `▸ Title` / `▾ Title`, Enter toggles |
| 11 | **masked input** (a phone, an account number) | `field ... mask: "999-99-9999"` | QLineEdit inputMask, Qt's mask letters | the mask drawn, only fitting keys taken |
| 12 | **search field** (with a clear button) | `field ... clearable: true` | setClearButtonEnabled | `×` at the end, Escape clears |
| 13 | **toggle switch** | `check ... switch: true` | a check drawn as a switch (style) | `[ ON]` / `[OFF ]` |
| 14 | **ask for a value** (an input dialog) | `ui.ask(win, "Name?", default)` answering the text or unknown | QInputDialog | a modal box with a field |
| 15 | **colour chooser** | `ui.choose_color(win, default)` answering `#rrggbb` or unknown | QColorDialog | answers unknown, saying a colour cannot be chosen in a terminal |
| 16 | **font chooser** | `ui.choose_font(win, default)` answering `{ family, size, bold, italic }` | QFontDialog | answers unknown, saying a terminal has one font |
| 17 | **busy notice** (toast, non-modal message) | `ui.notify(win, text, seconds)` | a transient label at the window's foot | the status line for that long |
| 18 | **rich-text editor** | to be discussed (Matthew: "we will need a rich editor"): what it edits (Markdown, or formatted text kept as a document), and what it saves | QTextEdit | to be decided |

**Left out, on purpose** (each rare in business applications, or made from
the parts above): a dial/knob (a slider), an LCD number (a `text`), a wizard
(tabs, or windows in turn), breadcrumbs and pagination (buttons in a row),
audio and video, a system-tray icon (platform-specific).

## 4. Order

1. Radio buttons (Studio is waiting; it settles the pattern: a part drawn
   differently is an option, and every backend draws it).
2. Date/time entry and the calendar.
3. Progress, number stepping, slider.
4. Multi-select list, editable choice, collapsible group, toggle switch.
5. Masked input, search field.
6. `ui.ask`, `ui.notify`, colour and font choosers.
7. Picture.

Each increment: the vocabulary (src/window_check.c's lists, the reference's
*Words*, run_ui_vocabulary's both-ways check), Qt's map, the terminal's
drawing and keys, the builder (`ui.check`), the form binding where it holds a
value, and its tiers on both backends (tests/ui_backend.sh), perturbations
planted.

## 5. Questions (Matthew's)

1. **The list.** Anything to add, or to drop from §3's seventeen? (proposed:
   as written)
2. **New words.** Three: `calendar`, `progress`, `picture`. Everything else
   is an option on a part that exists. (proposed: these three)
3. **The terminal.** Pictures, colour and font choosers are refused there
   by capability group rather than imitated. (proposed: yes)

## 6. Matthew's answers (2026-12-01)

1. **The list is good, and a rich editor is needed** (item 18), to be
   talked through before it is designed.
2. **The new words are window words**, as every part's is: `calendar`,
   `progress` and `picture` mean something inside a `window` declaration and
   are ordinary names everywhere else (measured: `progress = 2` runs today).
3. **A feature a terminal cannot have does not stop the application**: the
   user is told it is unavailable there. So on the terminal backend a part
   it cannot draw is a placeholder that says so, a verb it cannot do answers
   `unknown` with the same notice, and a warning is said once; `ui.can(...)`
   still answers false, for a program that wants to choose for itself. This
   replaces the capability groups' refusal for every group, not only the new
   parts: today a withheld group stops the program by name.
4. **Whisker builds an analog of every one.** Whisker is its own project
   (~/development/whisker) and a second backend for the same `window`
   declarations; §7 is what each analog must do, so its session can build
   them from this note.

## 7. For Whisker: what each analog must do

The contract is gBASIC's vocabulary, not a toolkit's: a part's options, the
words `ui.read`/`ui.set` take, its events, and what a form binding reads and
writes. Each row of §3 adds, for every backend:

| # | the value it holds (`ui.read` "text"/"index"/"checked") | its event | bound by `form to edit` as |
|---|---|---|---|
| 1 | the chosen item's text; `index` | `changed` | text |
| 2 | the date/time as text in gBASIC's form | `changed` | the field's `type:` |
| 3 | the chosen date | `changed` | date |
| 4, 5 | the number | `changed` | number (or money) |
| 6 | the value (`max` unset: none) | none | not bound |
| 7 | the chosen rows (`ui.selected` answering a list) | `changed` | not bound |
| 8 | the text, typed or chosen | `changed` | text |
| 10 | `collapsed` | `changed` | not bound |
| 11, 12 | the text as typed (the mask's literals kept) | `changed` | text |
| 13 | `checked` | `changed` | boolean |
| 9 | none | `pressed` | not bound |
| 14-17 | the dialog's answer, or unknown when cancelled | none | none |
| 18 | to be designed | | |

Each analog is held by the same tiers as Qt's and the terminal's
(tests/ui_backend.sh runs every GUI suite once per built backend), so a
Whisker backend built into gBASIC is checked by them unchanged.

