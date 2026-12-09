/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
 *
 * THE `ui` MODULE'S FRONT -- every backend's gBASIC-facing half. What draws
 * is behind one `GbUiBackend` table (include/ui_backend.h, which also states
 * the event-loop contract a backend owes); Qt's is src/modules/ui_qt.c over
 * src/modules/qt_backend.cpp. This file is `#include`d into `src/eval.c` the
 * way every other module is, and is compiled into every build, with or
 * without a backend.
 *
 * WHAT THIS FILE OWNS: walking the `window` record. A window block binds an
 * introspectable record (docs/qt_gui_design.md §0.2) and a `Value` can only be
 * read here, so the tree walk is on this side and the C++ side takes one
 * widget at a time. The alternative -- handing C++ a `Value` -- would put the
 * record's representation in two languages, and the record is the thing most
 * likely to grow.
 *
 * NO `load` IS REQUIRED, which matches the declaration's own rule: a `window`
 * block implies no import, so neither does rendering one. `timer` and
 * `process` set the precedent for a module with no `load`; and `load qt` on a
 * build without Qt would raise at the IMPORT, taking the whole program with
 * it, which is the shrink run_discovery.sh's note argues against.
 *
 * THE ADDRESS OF A WINDOW IS ITS DECLARATION, not a handle. `ui.open(customer)`
 * takes the record the block bound and `ui.read(customer, "name")` takes the
 * same thing -- exactly as `web.routes(app)` takes a server record. So there is
 * no 28th value kind, which would owe answers for rendering, `encode`,
 * comparison and copying (PLAT-EQ's lesson: a new kind silently opted into the
 * numeric coercion, and was found by ADDING one).
 *
 * `type:` on a field or a column is read where a value is folded back
 * (`type: {USD}` reads back as money) or a field is built (a date, time or
 * datetime entry). `show:` and `edit:` are not a part's options: the window
 * checker refuses them, since a part is bound by its form or table
 * (docs/compatibility_1_0.md §5.2 question 22).
 */

#define QT_ERROR_CODE 6201

#include "ui_backend.h"
#if HAVE_QT
#include "ui_qt.c"
#endif
#if GBASIC_TERM
#include "ui_tui.c"
#endif
/* <windows.h>, which src/eval.c reaches on Windows, defines `near` (and `far`)
 * as empty macros from 16-bit days; this file names variables `near`. */
#ifdef near
#undef near
#endif

static void qt_raise(const char *message) {
    runtime_error_raise(message, QT_ERROR_CODE, "ui");
}

static const char *qt_record_text(Value *record, const char *field) {
    RecordField *f = record_find(record, field);
    if (!f || !f->value || f->value->kind != VALUE_STRING) {
        return NULL;
    }
    return f->value->as.string;
}

/* THE BACKEND, CHOSEN ONCE PER PROCESS (docs/ui_design.md §8 step 4, ruling
 * Q6): the build says which exist, GBASIC_UI says which of them to use, and a
 * program never names one. Everything below that draws goes through `ui`,
 * so this file is compiled into every build, Qt or not -- its checks and
 * refusals are the same whichever backend is behind it, and on a build with
 * none they still answer.
 *
 * NULL WHEN NONE CAN BE HAD, and then `ui_be_problem` says why: no backend in
 * this build (the sentence a program has always met there), or GBASIC_UI
 * naming one this build does not have, which is refused rather than quietly
 * replaced -- a person who asked for a backend and got another would be
 * measuring the wrong thing. */
static const GbUiBackend *const ui_backends[] = {
#if HAVE_QT
    &ui_qt_backend,
#endif
#if GBASIC_TERM
    &ui_tui_backend,
#endif
    NULL
};

/* WHAT THE PROGRAM'S DECLARED WINDOWS NEED (docs/tui_design.md §8.1, Q5):
 * the union of every `window` declaration's `needs:`, noted as each becomes
 * a value, which is before `main` runs. The automatic choice below skips a
 * backend lacking any of them. A window a program BUILDS at run time is
 * held to its own `needs:` when it opens, against whichever backend is
 * already chosen. */
static char ui_declared_needs[256];

static void ui_note_needs(const char *group) {
    if (!group || !*group || strlen(ui_declared_needs) + strlen(group) + 2 >= sizeof ui_declared_needs) {
        return;
    }
    size_t n = strlen(group);
    for (const char *p = ui_declared_needs; (p = strstr(p, group)); p += n) {
        if ((p == ui_declared_needs || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0)) {
            return;
        }
    }
    if (*ui_declared_needs) {
        strcat(ui_declared_needs, " ");
    }
    strcat(ui_declared_needs, group);
}

static int ui_word_in(const char *list, const char *word);

/* Whether a backend has every group in a space-separated list. */
static int ui_be_has_all(const GbUiBackend *be, const char *needs, const char **missing) {
    static char one[64];
    for (const char *p = needs; p && *p; ) {
        while (*p == ' ') {
            p++;
        }
        size_t len = strcspn(p, " ");
        if (len) {
            snprintf(one, sizeof one, "%.*s", (int)len, p);
            if (!ui_word_in(be->groups, one)) {
                if (missing) {
                    *missing = one;
                }
                return 0;
            }
        }
        p += len;
    }
    return 1;
}
static const GbUiBackend *ui = NULL;
static int ui_be_chosen = 0;
static char ui_be_problem[256];

static const GbUiBackend *ui_be_find(void) {
    const char *want = getenv("GBASIC_UI");
    if (!ui_backends[0]) {
        snprintf(ui_be_problem, sizeof(ui_be_problem),
                 "Qt support is not available in this build");
        return NULL;
    }
    if (!want || !*want) {
        /* THE SELECTION RULE (docs/tui_design.md §4, Matthew 2026-11-19: "The
         * terminal is a nice fallback"): the first backend that can draw here
         * -- Qt when a display is reachable, the terminal when stdin and
         * stdout are one -- and has every group the declared windows need.
         * When none can, the first is kept, so the refusal a program meets is
         * the one it always met ("no display is available ..."). */
        const char *missing = NULL;
        int any_drawable = 0;
        for (size_t i = 0; ui_backends[i]; i++) {
            if (!ui_backends[i]->can_display()) {
                continue;
            }
            any_drawable = 1;
            if (ui_be_has_all(ui_backends[i], ui_declared_needs, &missing)) {
                ui = ui_backends[i];
                return ui;
            }
        }
        if (any_drawable && missing) {
            char have[128] = "";
            for (size_t i = 0; ui_backends[i]; i++) {
                if (ui_word_in(ui_backends[i]->groups, missing)) {
                    size_t used = strlen(have);
                    snprintf(have + used, sizeof(have) - used, "%s%s", used ? ", " : "",
                             ui_backends[i]->name);
                }
            }
            snprintf(ui_be_problem, sizeof(ui_be_problem),
                     "this program's windows need `%s`, and no backend that can draw here has it%s%s",
                     missing, *have ? " -- it is " : "", *have ? have : "");
            if (*have) {
                size_t used = strlen(ui_be_problem);
                snprintf(ui_be_problem + used, sizeof(ui_be_problem) - used,
                         "'s, which cannot draw here");
            }
            return NULL;
        }
        ui = ui_backends[0];
        return ui;
    }
    char have[128] = "";
    for (size_t i = 0; ui_backends[i]; i++) {
        if (strcmp(ui_backends[i]->name, want) == 0) {
            ui = ui_backends[i];
            return ui;
        }
        size_t used = strlen(have);
        snprintf(have + used, sizeof(have) - used, "%s%s", i ? ", " : "",
                 ui_backends[i]->name);
    }
    snprintf(ui_be_problem, sizeof(ui_be_problem),
             "GBASIC_UI names `%.40s`, and this build has no such backend -- "
             "it has: %s", want, have);
    return NULL;
}

/* CAPABILITY GROUPS (docs/ui_design.md §6): what one backend has and another
 * may not, asked with `ui.can` and refused BY NAME, never by a part that
 * silently does nothing. A group is all or nothing per backend, so a program
 * asks once. The verbs of each are below; the parts, options and events of
 * each are in `ui_group_walk`, and `stylesheet` is `ui.theme(text)`.
 * `ui.can_display` and `ui.can_highlight` are not groups: they ask about the
 * machine, not the backend. */
static const char *const ui_groups[] = {
    "highlighting", "docking", "stylesheet", "figures", "file_dialogs",
    "notebook", "icons", "windows", "pickers", NULL
};
static const struct { const char *verb, *group; } ui_group_verbs[] = {
    {"highlighting", "highlighting"},
    {"dock", "docking"}, {"layout", "docking"}, {"restore_layout", "docking"},
    {"render_svg", "figures"}, {"capture", "figures"},
    {"choose_file", "file_dialogs"}, {"choose_save", "file_dialogs"},
    {"choose_folder", "file_dialogs"}, {"dialog", "file_dialogs"},
    {"blocks", "notebook"}, {"fold", "notebook"}, {"block_press", "notebook"},
    {"link_press", "notebook"},   /* ui.event() answers a block or link in any backend */
    {"hover", "notebook"}, {"tip", "notebook"},
    {"has_icon", "icons"},
    {"choose_color", "pickers"}, {"choose_font", "pickers"},
    {NULL, NULL}
};

/* GBASIC_UI_WITHHOLD takes groups away from the chosen backend, so a program
 * can be run against a smaller backend than the build's -- its `ui.can`
 * answers and its refusals -- before that backend exists. Space- or
 * comma-separated group names; one that is not a group is refused, as
 * GBASIC_UI naming no backend is. */
static char ui_withheld[256];

static int ui_word_in(const char *list, const char *word) {
    size_t n = strlen(word);
    for (const char *p = list; p && *p; ) {
        while (*p == ' ' || *p == ',') {
            p++;
        }
        size_t len = strcspn(p, " ,");
        if (len == n && n && strncmp(p, word, n) == 0) {
            return 1;
        }
        p += len;
    }
    return 0;
}

static int ui_group_known(const char *group) {
    for (size_t i = 0; ui_groups[i]; i++) {
        if (strcmp(ui_groups[i], group) == 0) {
            return 1;
        }
    }
    return 0;
}

static const GbUiBackend *ui_be_choose(void) {
    if (ui_be_chosen) {
        return ui;
    }
    ui_be_chosen = 1;
    if (!ui_be_find()) {
        return NULL;
    }
    const char *hold = getenv("GBASIC_UI_WITHHOLD");
    snprintf(ui_withheld, sizeof(ui_withheld), "%s", hold ? hold : "");
    for (const char *p = ui_withheld; *p; ) {
        while (*p == ' ' || *p == ',') {
            p++;
        }
        size_t len = strcspn(p, " ,");
        if (len) {
            char word[64];
            snprintf(word, sizeof(word), "%.*s", (int)len, p);
            if (!ui_group_known(word)) {
                const char *near = gb_nearest_word(word, ui_groups);
                snprintf(ui_be_problem, sizeof(ui_be_problem),
                         "GBASIC_UI_WITHHOLD names `%.40s`, which is not a "
                         "capability group%s%s%s", word,
                         near ? " -- did you mean `" : "", near ? near : "",
                         near ? "`?" : "");
                ui = NULL;
                return NULL;
            }
        }
        p += len;
    }
    return ui;
}

/* Has the chosen backend this group? Only asked once one is chosen. */
static int ui_has(const char *group) {
    return ui && ui_word_in(ui->groups, group) &&
           !ui_word_in(ui_withheld, group);
}


/* A FEATURE THIS BACKEND CANNOT HAVE DOES NOT STOP THE PROGRAM (Matthew,
 * 2026-12-01: "we don't want to stop the application in such cases but just
 * let the user know the feature is unavailable"). It is left out -- a part
 * drawn as the nearest thing the backend has, a verb answering unknown -- and
 * said once a site (2129). `ui.can` still answers false, for a program that
 * wants to choose for itself, and a window's `needs:` still refuses, since
 * there the program asked to be refused. */
static void ui_group_unavailable(const char *what, const char *group) {
    warn_fmt(2129, "unavailable",
             "%s needs `%s`, which the %s backend does not have, so the program "
             "goes on without it (ui.can(\"%s\") says so beforehand)",
             what, group, ui ? ui->name : "", group);
}

/* THE PARTS, OPTIONS AND EVENTS OF A GROUP, over a window's items before any
 * of them is built: at `ui.open` (nothing constructed yet) and at
 * `ui.refresh` with new children. Answers 1, or 0 with the refusal in `out`.
 * An icon NAMED (Qt's SP_ standard pixmaps, a theme's names) needs `icons`;
 * an icon that is a file every backend can draw. */
/* what a window's walk gathered, said as one 2129 */
static void ui_group_said(const char *window, const char *gathered) {
    if (gathered && *gathered) {
        warn_fmt(2129, "unavailable",
                 "window `%s` uses what the %s backend does not have -- %s -- so it "
                 "is shown without them and the program goes on (ui.can says so "
                 "beforehand)", window ? window : "", ui ? ui->name : "", gathered);
    }
}

static int ui_group_walk(Value *items, const char *window, char *out,
                         size_t cap) {
    if (!items || items->kind != VALUE_ARRAY) {
        return 1;
    }
    char what[192];
    for (size_t i = 0; i < items->as.array.store->count; i++) {
        Value *it = &items->as.array.store->items[i];
        if (it->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(it, "kind");
        const char *word = qt_record_text(it, "word");
        const char *name = qt_record_text(it, "name");
        const char *group = NULL;
        what[0] = '\0';
        if (kind && strcmp(kind, "handler") == 0) {
            const char *ev = qt_record_text(it, "event");
            const char *target = qt_record_text(it, "target");
            if (ev && (strcmp(ev, "block") == 0 || strcmp(ev, "link") == 0 || strcmp(ev, "hover") == 0)) {
                group = "notebook";
                snprintf(what, sizeof(what), "window `%s`: `on %s.%s`",
                         window, target ? target : "?", ev);
            }
        } else if (word && (strcmp(word, "docks") == 0 ||
                            strcmp(word, "dock") == 0)) {
            group = "docking";
        } else if (word && strcmp(word, "markdown") == 0) {
            group = "notebook";
        } else if (word && strcmp(word, "picture") == 0) {
            group = "figures";   /* a placeholder saying so where there are none */
        }
        RecordField *of = record_find(it, "options");
        Value *opts = (of && of->value && of->value->kind == VALUE_RECORD)
                          ? of->value : NULL;
        if (!group && opts && word && strcmp(word, "source") == 0 &&
            (record_find(opts, "language") || record_find(opts, "theme"))) {
            group = "highlighting";
            snprintf(what, sizeof(what), "window `%s`: `%s`'s `%s:`", window,
                     name ? name : word,
                     record_find(opts, "language") ? "language" : "theme");
        }
        const char *icon = opts ? qt_record_text(opts, "icon") : NULL;
        if (!icon) {
            icon = qt_record_text(it, "icon");
        }
        if (!group && icon && *icon && access(icon, R_OK) != 0) {
            group = "icons";
            snprintf(what, sizeof(what),
                     "window `%s`: `%s`'s icon `%.60s`, a name and not a "
                     "file,", window, name ? name : (word ? word : "?"), icon);
        }
        if (group && !ui_has(group)) {
            if (!what[0]) {
                snprintf(what, sizeof(what), "window `%s`: a `%s`", window,
                         word ? word : "?");
            }
            /* GATHERED, then said once for the window (ui_group_said): a
               warning is said once a site, and every item here shares the
               site of the ui.open that walks it */
            /* each item without the window's name, said once in front */
            const char *item = what;
            if (strncmp(item, "window `", 8) == 0 && strstr(item, "`: ")) {
                item = strstr(item, "`: ") + 3;
            }
            size_t used = strlen(out);
            if (!strstr(out, item) && used + strlen(item) + 32 < cap) {
                snprintf(out + used, cap - used, "%s%s (`%s`)", used ? ", " : "", item, group);
            }
        }
        RecordField *sub = record_find(it, "items");
        if (sub && sub->value &&
            !ui_group_walk(sub->value, window, out, cap)) {
            return 0;
        }
    }
    return 1;
}

/* ---- `ui.check`: the declaration's own rules, over a window a program BUILT
 *
 * §4 of docs/qt_gui_design.md says the block is SUGAR OVER A BUILDER, because
 * a declaration cannot contain a loop and so cannot generate a row per
 * invoice. MEASURED 2026-10-18, THAT DOOR WAS ALREADY OPEN AND NOBODY KNEW:
 * `ui.open` reads the record the declaration binds and asks only that `kind`
 * is `"window"`, so a record a program builds opens, renders, reads back and
 * fires handlers exactly as a declared one. The builder needed no verb.
 *
 * WHAT IT NEEDED WAS THIS. A declared window is validated at LOAD time and a
 * built one was validated not at all -- which is not a missing nicety but the
 * defect `web.configure` was built to close, where the record could already be
 * written directly and that path checked nothing, so `app.options.workesr = 4`
 * was accepted in silence. Measured here before a line was written:
 *
 *   a part with NO NAME               opened quietly, unaddressable forever
 *   TWO PARTS SHARING A NAME          opened quietly, the second shadowing
 *   `word: "feild"`                   refused, by the BACKEND, for having no
 *                                     widget wired -- never "did you mean
 *                                     'field'?"
 *   `item` in a `column`              same: the right refusal, wrong sentence
 *   a handler naming nothing          refused for carrying no function, never
 *                                     "there is nothing called `nobody`"
 *
 * The last is the one load-time validation exists for, so a builder without it
 * is a builder whose mistakes surface as a window that looks fine.
 *
 * THE RULES ARE NOT COPIED HERE. They live in src/window_check.c and this is
 * an adapter over a record; src/frontend.c has one over the AST. See
 * include/window_check.h for the argument, which is `would`/`execute`'s:
 * if the two could disagree, a check would describe a different window from
 * the one that opens.
 *
 * IT NEEDS NO QT AND NO DISPLAY, and that is deliberate rather than
 * incidental -- it is the `web.routes` property, the same one that let the
 * whole declaration ship before any Qt existed. So it answers before a
 * backend is asked for at all, and on a build with none.
 *
 * AND THE FIELD NAMES ARE CLOSED, which the vocabulary rules cannot cover
 * because they are about the REPRESENTATION rather than about windows:
 * `{ kind: "part", word: "field", nmae: "x" }` is a part with no name and a
 * stray key, and reporting only the first would send a reader looking for a
 * name they can see they wrote. */

typedef struct {
    char message[512];
    int count;
    int reported;          /* 1 once `message` holds the first problem */
    const char *path[16];  /* where we are, for a record with no line */
    size_t depth;
} QtCheckSink;

static QtCheckSink *qt_check_sink = NULL;

typedef struct {
    Value *value;
    size_t depth;
    char where[192];
} QtCheckItem;

/* A RECORD HAS NO LINE, so what locates a problem is the PATH to it. A
 * declaration's refusal sends a reader to the line they must edit; the
 * nearest honest equivalent here names the chain of words that got us there,
 * which is what a reader of the building code has in front of them. */
static void qt_check_path(char *out, size_t cap, const char *parent,
                          const char *word, const char *name, size_t index) {
    char leaf[96];
    if (name && *name) {
        snprintf(leaf, sizeof(leaf), "%s %s", word ? word : "?", name);
    } else if (word && *word) {
        snprintf(leaf, sizeof(leaf), "%s[%zu]", word, index);
    } else {
        snprintf(leaf, sizeof(leaf), "items[%zu]", index);
    }
    if (parent && *parent) {
        snprintf(out, cap, "%s > %s", parent, leaf);
    } else {
        snprintf(out, cap, "%s", leaf);
    }
}

static int qr_kind(const void *p) {
    const QtCheckItem *it = (const QtCheckItem *)p;
    const char *kind = qt_record_text(it->value, "kind");
    if (kind && strcmp(kind, "handler") == 0) {
        return GB_WIN_HANDLER;
    }
    if (kind && strcmp(kind, "container") == 0) {
        return GB_WIN_CONTAINER;
    }
    return GB_WIN_LEAF;
}

static const char *qr_field(const void *p, const char *field) {
    const QtCheckItem *it = (const QtCheckItem *)p;
    return qt_record_text(it->value, field);
}
static const char *qr_word(const void *p)      { return qr_field(p, "word"); }
static const char *qr_name(const void *p)      { return qr_field(p, "name"); }
static const char *qr_label(const void *p)     { return qr_field(p, "label"); }
static const char *qr_subject(const void *p)   { return qr_field(p, "subject"); }
static const char *qr_direction(const void *p) { return qr_field(p, "direction"); }
static const char *qr_target(const void *p)    { return qr_field(p, "target"); }
static const char *qr_signal(const void *p)    { return qr_field(p, "event"); }

/* A RECORD HAS NO `end` WORD, there being no source to close, so this is
 * always absent -- which the shared checker reads as "nothing to disagree
 * with" rather than as an empty closer. */
static const char *qr_close_word(const void *p) {
    (void)p;
    return NULL;
}

/* THE RECORD SIDE OF THE SAME QUESTION: an option is a field of the item's
 * `options` record, and only a literal `true` counts -- a BUILT window may put
 * anything there, and a rule can only rest on what the record says. */
static int qr_option_true(const void *p, const char *option) {
    const QtCheckItem *it = (const QtCheckItem *)p;
    RecordField *opts = record_find(it->value, "options");
    if (!opts || !opts->value || opts->value->kind != VALUE_RECORD) {
        return 0;
    }
    RecordField *f = record_find(opts->value, option);
    return (f && f->value && f->value->kind == VALUE_BOOL &&
            f->value->as.boolean) ? 1 : 0;
}

static size_t qr_option_count(const void *p) {
    RecordField *f = record_find(((const QtCheckItem *)p)->value, "options");
    if (!f || !f->value || f->value->kind != VALUE_RECORD) {
        return 0;
    }
    return f->value->as.record.count;
}
static const char *qr_option_name(const void *p, size_t i) {
    RecordField *f = record_find(((const QtCheckItem *)p)->value, "options");
    return f->value->as.record.fields[i].name;
}
static const char *qr_option_text(const void *p, const char *option) {
    const QtCheckItem *it = (const QtCheckItem *)p;
    RecordField *opts = record_find(it->value, "options");
    if (!opts || !opts->value || opts->value->kind != VALUE_RECORD) {
        return NULL;
    }
    RecordField *f = record_find(opts->value, option);
    return (f && f->value && f->value->kind == VALUE_STRING)
               ? f->value->as.string : NULL;
}

static int qr_handler_callable(const void *p) {
    const QtCheckItem *it = (const QtCheckItem *)p;
    RecordField *f = record_find(it->value, "handler");
    return (f && f->value && f->value->kind == VALUE_FUNCTION) ? 1 : 0;
}

/* A CHILD IS MATERIALISED ON DEMAND, because the model hands back a pointer
 * the checker keeps for the length of one call and a record field is a
 * `Value *` with no view struct of its own. ONE SLOT PER DEPTH, which is what
 * the checker's lifetime actually requires: it holds a PARENT across the loop
 * over that parent's children and a CHILD during one call, so slots must
 * outlive siblings and may be reused only when the walk leaves a level.
 *
 * MY FIRST VERSION WAS A RING OF SIXTEEN with a comment claiming the checker
 * "holds at most a parent and a child at any moment". THAT WAS FALSE and the
 * sixteen was the giveaway: at the seventeenth SIBLING the ring recycled the
 * PARENT'S slot while the walk was still iterating it, so `qr_entry` read a
 * path out of a slot that had become a different item. It SEGFAULTED at
 * nineteen generated parts -- which the fixture had, §2.4's rejected keypad
 * being nineteen buttons -- and a crash takes block-buffered stdout with it,
 * so the run printed everything up to the tier and nothing after it, reading
 * exactly like a hang. The same shape §0.3 of the design describes for a
 * display-less Qt abort, arriving from my own code.
 *
 * THE DEPTH IS BOUNDED AND THAT IS NOT CAUTION. A DECLARED window's nesting is
 * bounded by its source, and a BUILT one is bounded by nothing -- a loop can
 * nest a container inside itself a million deep, and `gb_window_check`
 * recurses, so the refusal is in front of a C stack overflow rather than in
 * front of a slot overflow. It is checked in the SHAPE walk, which runs first
 * and recurses the same way, so by the time the rules run no depth beyond the
 * cap exists.
 *
 * THE MARGIN IS MEASURED, not assumed, which is the standard `rules` set for
 * its own cap: with the cap lifted this walk survives 5,000 and SEGFAULTS at
 * 10,000, so 64 sits some 80x short of the crash it stands in front of. The
 * CONTROL is what makes that a statement about this code rather than about
 * gBASIC -- building the same 10,000-deep record and NOT checking it exits 0,
 * where a nested value around 22,000 deep is separately known to kill the
 * interpreter at teardown. 64 nested containers is already far past any
 * layout, so the cap is cheap; the margin is what says a reader who raises it
 * is trading something real. */
#define QT_CHECK_MAX_DEPTH 64
static QtCheckItem qt_check_slots[QT_CHECK_MAX_DEPTH + 2];

static const void *qt_check_wrap(const QtCheckItem *parent, Value *v,
                                 size_t index) {
    size_t depth = parent ? parent->depth + 1 : 1;
    if (depth > QT_CHECK_MAX_DEPTH + 1) {
        depth = QT_CHECK_MAX_DEPTH + 1;   /* unreachable: the shape walk refused */
    }
    QtCheckItem *slot = &qt_check_slots[depth];
    slot->value = v;
    slot->depth = depth;
    qt_check_path(slot->where, sizeof(slot->where),
                  parent ? parent->where : NULL,
                  qt_record_text(v, "word"), qt_record_text(v, "name"), index);
    return slot;
}

static size_t qr_items_of(Value *v) {
    RecordField *f = record_find(v, "items");
    if (!f || !f->value || f->value->kind != VALUE_ARRAY) {
        return 0;
    }
    return f->value->as.array.store->count;
}

static const void *qr_item_of(const QtCheckItem *owner, size_t i) {
    RecordField *f = record_find(owner->value, "items");
    return qt_check_wrap(owner->depth == 0 ? NULL : owner,
                         &f->value->as.array.store->items[i], i);
}

static size_t qr_entry_count(const void *p) {
    return qr_items_of(((const QtCheckItem *)p)->value);
}
static const void *qr_entry(const void *p, size_t i) {
    return qr_item_of((const QtCheckItem *)p, i);
}

static size_t qr_win_item_count(const void *p) {
    return qr_items_of(((const QtCheckItem *)p)->value);
}
static const void *qr_win_item(const void *p, size_t i) {
    return qr_item_of((const QtCheckItem *)p, i);
}

static size_t qr_win_option_count(const void *p) {
    RecordField *f = record_find(((const QtCheckItem *)p)->value, "options");
    if (!f || !f->value || f->value->kind != VALUE_RECORD) {
        return 0;
    }
    return f->value->as.record.count;
}
static const char *qr_win_option_name(const void *p, size_t i) {
    RecordField *f = record_find(((const QtCheckItem *)p)->value, "options");
    return f->value->as.record.fields[i].name;
}

static void qr_report(void *ctx, const void *win, const void *item,
                      const char *message) {
    QtCheckSink *sink = (QtCheckSink *)ctx;
    (void)win;
    sink->count++;
    if (sink->reported) {
        return;
    }
    const QtCheckItem *it = (const QtCheckItem *)item;
    if (it && it->where[0]) {
        snprintf(sink->message, sizeof(sink->message), "%s (at %s)", message,
                 it->where);
    } else {
        snprintf(sink->message, sizeof(sink->message), "%s", message);
    }
    sink->reported = 1;
}

/* THE FIELD NAMES A RECORD MAY CARRY, per kind. Unknown ones are refused BY
 * NAME, the rule `webserver.listen` and `reasoning.check_context` already
 * follow -- and the reason is the same one `web.configure` measured: without
 * it, a misspelled key leaves an author believing they asked for something. */
static const char *qt_check_keys(const char *kind) {
    if (kind && strcmp(kind, "handler") == 0) {
        return "kind target event handler";
    }
    if (kind && strcmp(kind, "container") == 0) {
        return "kind word name label subject direction options items";
    }
    return "kind word name label options";
}

static int qt_check_key_known(const char *allowed, const char *name) {
    size_t len = strlen(name);
    const char *p = allowed;
    while (*p) {
        const char *end = p;
        while (*end && *end != ' ') { end++; }
        if ((size_t)(end - p) == len && strncmp(p, name, len) == 0) {
            return 1;
        }
        p = (*end == ' ') ? end + 1 : end;
    }
    return 0;
}

/* The representation walk, kept SEPARATE from the rules: this says whether
 * the record is a window-shaped record at all, and gb_window_check says
 * whether the window is a legal window. Confusing the two is how a reader
 * ends up being told about a missing name when what they wrote was a typo'd
 * key. */
static int qt_check_shape(Value *v, const char *where, size_t depth,
                          QtCheckSink *sink) {
    if (depth > QT_CHECK_MAX_DEPTH) {
        sink->count++;
        if (!sink->reported) {
            snprintf(sink->message, sizeof(sink->message),
                     "window: containers are nested more than %d deep (at %s) "
                     "-- a layout that deep is a loop that built itself",
                     QT_CHECK_MAX_DEPTH, where && *where ? where : "items");
            sink->reported = 1;
        }
        return 0;
    }
    if (v->kind != VALUE_RECORD) {
        sink->count++;
        if (!sink->reported) {
            snprintf(sink->message, sizeof(sink->message),
                     "window: this is a %s, not an item record (at %s)",
                     value_kind_name(v->kind), where && *where ? where : "items");
            sink->reported = 1;
        }
        return 0;
    }
    const char *kind = qt_record_text(v, "kind");
    if (!kind || (strcmp(kind, "container") != 0 && strcmp(kind, "part") != 0 &&
                  strcmp(kind, "handler") != 0)) {
        sink->count++;
        if (!sink->reported) {
            snprintf(sink->message, sizeof(sink->message),
                     "window: every item needs `kind:` -- \"container\", "
                     "\"part\" or \"handler\" -- and this one says %s%s%s "
                     "(at %s)",
                     kind ? "\"" : "", kind ? kind : "nothing", kind ? "\"" : "",
                     where && *where ? where : "items");
            sink->reported = 1;
        }
        return 0;
    }
    const char *allowed = qt_check_keys(kind);
    for (size_t i = 0; i < v->as.record.count; i++) {
        const char *fname = v->as.record.fields[i].name;
        if (!qt_check_key_known(allowed, fname)) {
            sink->count++;
            if (!sink->reported && strcmp(kind, "handler") == 0 &&
                strcmp(fname, "signal") == 0) {
                snprintf(sink->message, sizeof(sink->message),
                         "window: a handler's `signal:` is called `event:` "
                         "since 0.12.0 (at %s)",
                         where && *where ? where : "items");
                sink->reported = 1;
            }
            if (!sink->reported) {
                snprintf(sink->message, sizeof(sink->message),
                         "window: a %s carries no '%s' (the fields are %s) "
                         "(at %s)", kind, fname, allowed,
                         where && *where ? where : "items");
                sink->reported = 1;
            }
            return 0;
        }
    }
    if (strcmp(kind, "container") == 0) {
        RecordField *f = record_find(v, "items");
        if (f && f->value && f->value->kind == VALUE_ARRAY) {
            char child[192];
            for (size_t i = 0; i < f->value->as.array.store->count; i++) {
                Value *c = &f->value->as.array.store->items[i];
                qt_check_path(child, sizeof(child), where,
                              c->kind == VALUE_RECORD ? qt_record_text(c, "word") : NULL,
                              c->kind == VALUE_RECORD ? qt_record_text(c, "name") : NULL,
                              i);
                if (!qt_check_shape(c, child, depth + 1, sink)) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

/* Returns the number of problems; `message` holds the first. ONE PROBLEM AND
 * NOT ALL OF THEM, deliberately and unlike `rules.validate`: this reports by
 * RAISING, and a raise carries one sentence. The count travels with it so the
 * caller is told there are more. */
static int qt_check_window_record(Value *win, char *message, size_t cap) {
    static const GbWinModel model = {
        qr_name, qr_subject, qr_direction, qr_close_word,
        qr_win_option_count, qr_win_option_name, qr_win_item_count,
        qr_win_item,
        qr_kind, qr_word, qr_name, qr_label, qr_subject, qr_direction,
        qr_close_word, qr_target, qr_signal, qr_handler_callable,
        qr_option_true, qr_option_count, qr_option_name, qr_option_text,
        qr_entry_count, qr_entry,
        qr_report, NULL
    };
    QtCheckSink sink;
    sink.message[0] = '\0';
    sink.count = 0;
    sink.reported = 0;
    sink.depth = 0;
    qt_check_sink = &sink;

    QtCheckItem root;
    root.value = win;
    root.depth = 0;
    root.where[0] = '\0';

    /* THE SHAPE FIRST, THEN THE RULES. A record that is not item-shaped
     * cannot be judged against window rules at all, and judging it anyway is
     * how a reader gets told their part has no name when what they wrote was
     * a string. */
    RecordField *items = record_find(win, "items");
    if (items && items->value && items->value->kind == VALUE_ARRAY) {
        char child[192];
        for (size_t i = 0; i < items->value->as.array.store->count; i++) {
            Value *c = &items->value->as.array.store->items[i];
            qt_check_path(child, sizeof(child), NULL,
                          c->kind == VALUE_RECORD ? qt_record_text(c, "word") : NULL,
                          c->kind == VALUE_RECORD ? qt_record_text(c, "name") : NULL,
                          i);
            if (!qt_check_shape(c, child, 1, &sink)) {
                snprintf(message, cap, "%s", sink.message);
                qt_check_sink = NULL;
                return sink.count;
            }
        }
    }

    GbWinModel m = model;
    m.ctx = &sink;
    gb_window_check(&m, &root);
    if (sink.count > 0) {
        snprintf(message, cap, "%s", sink.message);
    }
    qt_check_sink = NULL;
    return sink.count;
}


/* ONE OPEN WINDOW PER DECLARED NAME. A declaration's name is unique in its
 * scope by construction, so it is a key that cannot collide -- which is what
 * lets the record be the address. */
/* WHAT A FORM CAPTURED WHEN THE WINDOW OPENED. The declaration names the
 * subject (`form to edit cust` records subject "cust"), and its VALUE is read
 * from the frame that called `ui.open` -- which is what §0.2 means by "a place
 * to read in the frame where the subject lives", that frame being exactly the
 * one doing the asking.
 *
 * THE RECORD IS KEPT RATHER THAN RE-READ, and that is forced rather than
 * preferred. §2.2 proposed "a watcher per field in each direction"; the first
 * direction works that way and THE SECOND CANNOT, because a widget's signal
 * fires inside QApplication::exec() beneath `ui.run()`, so the frame current
 * at signal time is whichever one called `ui.run` and not reliably the one
 * that called `ui.open`. There is no frame to write back into.
 *
 * What replaces it is smaller than a watcher, and it is the language's own
 * rule: a record is a VALUE, so `ui.subject` reads the widgets AT THE MOMENT
 * IT IS ASKED and folds them into this capture. Nothing has to be tracked
 * between the two, which also means no change signal can be missed. */
typedef struct {
    char *subject;
    char *direction;   /* "show" or "edit" */
    Value record;      /* the value read at open */
} QtBinding;

typedef struct {
    char *name;
    void *node;      /* the backend's window node */
    QtBinding *bindings;
    size_t binding_count;
} QtOpenWindow;

static QtOpenWindow *qt_windows = NULL;
static size_t qt_window_count = 0;
static int qt_begun = 0;
static int qt_callbacks_set = 0;

static void *qt_window_find(const char *name) {
    for (size_t i = 0; i < qt_window_count; i++) {
        if (strcmp(qt_windows[i].name, name) == 0) {
            return qt_windows[i].node;
        }
    }
    return NULL;
}

static void qt_window_remember(const char *name, void *node) {
    QtOpenWindow *grown = realloc(qt_windows,
                                  sizeof(*qt_windows) * (qt_window_count + 1));
    if (!grown) {
        abort();
    }
    qt_windows = grown;
    qt_windows[qt_window_count].name = copy_string(name);
    qt_windows[qt_window_count].node = node;
    qt_windows[qt_window_count].bindings = NULL;
    qt_windows[qt_window_count].binding_count = 0;
    qt_window_count++;
}

/* UNREMEMBER A WINDOW whose open did not finish. Binding needs the registry
 * entry (that is where a form's capture lives), so the entry is made before
 * the last step that can fail -- and a declaration left registered after a
 * failed open would meet the author's retry with "already open", which is a
 * second message about the first mistake. */
static void qt_window_forget(const char *name) {
    for (size_t i = 0; i < qt_window_count; i++) {
        if (strcmp(qt_windows[i].name, name) != 0) {
            continue;
        }
        free(qt_windows[i].name);
        for (size_t b = 0; b < qt_windows[i].binding_count; b++) {
            free(qt_windows[i].bindings[b].subject);
            free(qt_windows[i].bindings[b].direction);
            value_free(qt_windows[i].bindings[b].record);
        }
        free(qt_windows[i].bindings);
        for (size_t j = i + 1; j < qt_window_count; j++) {
            qt_windows[j - 1] = qt_windows[j];
        }
        qt_window_count--;
        return;
    }
}

static QtOpenWindow *qt_window_entry(const char *name) {
    for (size_t i = 0; i < qt_window_count; i++) {
        if (strcmp(qt_windows[i].name, name) == 0) {
            return &qt_windows[i];
        }
    }
    return NULL;
}

/* THE WINDOW HAS CLOSED, and this is the whole of gBASIC's side of it: the
 * entry goes, so every verb that needs an open window refuses by name and
 * `ui.open` will build a fresh one.
 *
 * BY NODE RATHER THAN BY NAME because the backend has no names of its own --
 * it was handed one for the by-name table and holds no record of which
 * declaration a window came from, which is exactly the split this seam keeps
 * (docs/qt_gui_design.md: the C side walks the declaration, C++ takes one
 * widget at a time).
 *
 * THE HANDLER HAS ALREADY RUN by the time this is called, which is the
 * ordering that makes `on app.closed` the place to read a form: see
 * `GbQtCloser::eventFilter`. */
/* THE REGISTRY'S NAME FOR A NODE, which is also the authority on whether the
 * window is still open at all: `ui.open_modal` needs to close the window it
 * opened, and after the X button ended the modal loop the entry is already
 * gone -- so asking the registry is how the two endings are told apart without
 * the backend having to report which one happened. */
static const char *qt_window_name_of(void *node) {
    for (size_t i = 0; i < qt_window_count; i++) {
        if (qt_windows[i].node == node) {
            return qt_windows[i].name;
        }
    }
    return NULL;
}

static void qt_window_closed(void *node) {
    for (size_t i = 0; i < qt_window_count; i++) {
        if (qt_windows[i].node == node) {
            char *name = copy_string(qt_windows[i].name);
            qt_window_forget(name);
            free(name);
            return;
        }
    }
}

/* WHICH WORDS BIND. `field` and `check` carry a value a person can change;
 * `button` and `stretch` do not, so a button named `save` inside a form is not
 * a binding that failed to find a field -- it is a button. Without this
 * distinction the refusal below would fire on the commonest form there is. */
/* WHICH PARTS A FORM BINDS. THE RULE IS "IT HOLDS A VALUE A PERSON CAN
 * CHANGE", which is what decides the two new words rather than taste.
 *
 * A `memo` and a `choice` are bound: a description and a chosen value are both
 * data, and BAG's area editor wants exactly those -- `area.description` in a
 * memo and `area.north` in a dropdown. ADDING THEM TO THE VOCABULARY WITHOUT
 * ADDING THEM HERE LEFT THEM HALF-WIRED, rendering perfectly and binding not
 * at all, which is a window that looks right and a record that never fills:
 * found by folding one back and getting an empty string out of a widget that
 * plainly showed a value.
 *
 * A `text` IS NOT BOUND, and that is a decision rather than an omission: it
 * carries no value a person can change, so folding it is meaningless, and
 * populating it alone would make `to edit` and `to show` mean different things
 * depending on the word. A form wanting WRAPPED PROSE from its subject uses a
 * `memo` with `readOnly: true`, which binds and wraps -- the read-only `field`
 * §0.10 ruled out could do neither. */
static int qt_bindable_word(const char *word) {
    return word && (strcmp(word, "field") == 0 || strcmp(word, "check") == 0 ||
                    strcmp(word, "memo") == 0 || strcmp(word, "choice") == 0 ||
                    strcmp(word, "source") == 0 || strcmp(word, "calendar") == 0);
}

/* THE SUBJECT, WITHOUT RAISING. `env_get` raises `undefined variable: cust`,
 * which is true and says nothing about the form that wanted it -- so the walk
 * is done here and the message names the declaration. */
static Value *qt_subject_slot_one(const char *name) {
    for (Env *env = current_env; env; env = env->parent) {
        Symbol *symbol = env_find_in_frame(env, name);
        if (symbol) {
            return &symbol->value;
        }
    }
    return NULL;
}

/* A SUBJECT MAY BE A FIELD (`g.rows`, docs/compatibility_1_0.md §5.2 question
 * 35): the variable, then each field in turn; a step that is not a record, or
 * a field it lacks, is no subject, which the callers already say by name.
 * Read only: every caller copies what it finds. */
static Value *qt_subject_slot(const char *name) {
    const char *dot = name ? strchr(name, '.') : NULL;
    if (!dot) {
        return qt_subject_slot_one(name);
    }
    char head[256];
    size_t n = (size_t)(dot - name);
    if (n == 0 || n >= sizeof head) {
        return NULL;
    }
    memcpy(head, name, n);
    head[n] = '\0';
    Value *v = qt_subject_slot_one(head);
    const char *step = dot + 1;
    while (v && *step) {
        if (v->kind != VALUE_RECORD) {
            return NULL;
        }
        const char *next = strchr(step, '.');
        size_t len = next ? (size_t)(next - step) : strlen(step);
        char field[256];
        if (len == 0 || len >= sizeof field) {
            return NULL;
        }
        memcpy(field, step, len);
        field[len] = '\0';
        RecordField *f = record_find(v, field);
        v = f ? f->value : NULL;
        step = next ? next + 1 : step + len;
    }
    return v;
}

/* A FIELD'S TYPE IS gBASIC'S OWN MODIFIER (§2.3), recorded by the declaration
 * as the modifier's NAME -- `type: {USD}` arrives as the text "USD" -- so
 * applying it is one call into the machinery an assignment clause already
 * uses. Nothing here reimplements parsing or validation, which is the whole
 * argument for `type:` being a modifier rather than a string. */
/* WHETHER A TABLE CHOOSES MANY (`multi: true`, docs/ui_widgets_1_0.md §3
 * #7), asked of the backend rather than of the declaration, since `ui.set`
 * may have turned it since. */
static int qt_table_is_multi(void *root, const char *name) {
    char kind = 't';
    double num = 0.0;
    char *text = NULL;
    char err[256];
    int ok = ui->get(root, name, "multi", &kind, &num, &text, err, sizeof(err));
    free(text);
    return ok && kind == 'b' && num != 0.0;
}

static Value qt_apply_type(const char *modifier_name, Value value) {
    AstModifierUse use;
    memset(&use, 0, sizeof(use));
    use.name = (char *)modifier_name;
    return apply_assignment_modifier(use, value);
}

/* RE-ENTRY INTO THE EVALUATOR FROM A NATIVE SIGNAL. This is the pattern
 * `gi_signal_marshal` has shipped for GTK, moved to a Qt relay: resolve the
 * handler the declaration registered, call it, and -- the part that matters --
 * CONTAIN A RAISE, because the frame that pumped this handler is Qt's and
 * there is no armed gBASIC frame on the path. Reported rather than swallowed
 * (the old error model reported at raise time, so silence here would be a
 * regression), then the flight is cleared and Qt's loop is asked to stop,
 * which is what `gi_main_loop_quit` does one toolkit over. */
/* WHAT IS IN ONE CELL, asked of gBASIC by the model behind an asking table.
 *
 * IT NEEDED NO NEW SEAM, which is a correction to §0.25's first assessment:
 * `invoke_function` already takes arguments and returns a Value -- the handler
 * path simply passes `NULL, 0, NULL` because handlers take none. The args are
 * heap-allocated and ownership passes to the callee, which is the convention
 * every other caller in eval.c follows.
 *
 * A RAISE DRAWS AN EMPTY CELL AND STOPS THE LOOP rather than propagating,
 * because `data()` is called during a PAINT with Qt's own frames in between --
 * there is nowhere to unwind to. It is reported the way a handler's raise is
 * (`raise_report_contained`), so it is not silent; what it cannot be is
 * recoverable in place. */
static int qt_cell_text(const char *fn, int row, int column, const char *block, char **text) {
    if (text) {
        *text = NULL;
    }
    /* a table part names a function of the program; a block's `ask` may be a
       library's, "lib.name" */
    FunctionDef *def = NULL;
    const char *dot = strchr(fn, '.');
    if (dot) {
        char lib[256];
        snprintf(lib, sizeof lib, "%.*s", (int)(dot - fn), fn);
        def = function_resolve(lib, dot + 1);
    } else {
        def = function_value_resolve(NULL, fn);
    }
    if (!def || !def->stmt) {
        return 0;
    }
    int saved_stopped = runtime_stopped;
    int saved_line = current_line;
    int saved_column = current_column;
    int before_gen = error_generation;

    /* a column below 0 asks a row's name, of a function taking the row; a
       block's id follows, for a function declaring one parameter more */
    int asked = column < 0 ? 1 : 2;
    int with_block = block && (int)def->stmt->as.function.params.count == asked + 1;
    Value *args = malloc(sizeof(Value) * 3);
    if (!args) {
        abort();
    }
    args[0] = value_number(row);
    args[1] = value_number(column);
    if (with_block) {
        args[asked] = value_string(block);
    }
    Value result = invoke_function(def->stmt, args, asked + with_block, NULL);

    int ok = 1;
    if (runtime_stopped || error_generation != before_gen) {
        if (raise_in_flight) {
            raise_report_contained();
        }
        runtime_stopped = saved_stopped;
        error_clear_state();
        ui->stop();
        ok = 0;
    } else {
        /* THROUGH THE ONE RENDERER (PLAT-RENDER), so a date, money or a
         * duration reaches a cell in the words the language itself uses --
         * rather than this module growing a second opinion about how a value
         * looks, which is the rule `ui.write` already follows. */
        Value as_text = builtin_string_value(result);
        if (as_text.kind == VALUE_STRING && as_text.as.string && text) {
            *text = copy_string(as_text.as.string);
        }
        value_free(as_text);
        result = value_null();   /* consumed by builtin_string_value */
    }
    value_free(result);
    current_line = saved_line;
    current_column = saved_column;
    return ok;
}

/* HOW DEEP A HANDLER MAY RE-ENTER ITSELF (§0.31). MEASURED RATHER THAN CHOSEN:
 * across every Qt fixture, example and cookbook recipe in the tree the deepest
 * legitimate nesting is TWO -- a handler that opens a modal window whose own
 * button handler runs -- and every other one is one. So 16 is eight times the
 * real maximum, the margin §0.28's tree-depth cap uses, and nothing anybody
 * has written comes near it.
 *
 * WHY THERE IS A CAP AT ALL, which the use-after-free was hiding: a selection
 * handler that calls `ui.refresh` CHANGES THE SELECTION, which calls the
 * handler again -- a true feedback loop in the program rather than a Qt fault,
 * since every round genuinely alters the selection. Before the lifetime fix
 * the loop terminated by corrupting memory (it "fired 8 times" and answered
 * `unknown` for a row just selected); with the items kept alive it recursed
 * until the stack ran out. So the crash was masking a second defect, and
 * fixing the first exposed it -- which is why both are in one increment.
 *
 * A WARNING AND NOT A RAISE, which is forced rather than preferred: this runs
 * inside a Qt call with Qt's own frames between it and anything that could
 * unwind, the position §0.25 records for a cell callback ("there is nothing
 * sensible to unwind into"). Breaking the loop and SAYING SO turns an
 * unbounded crash into a located sentence, which is this backend's rule from
 * §0.3 onwards. */
#define QT_HANDLER_MAX_DEPTH 16

static void qt_invoke_handler(const char *handler) {
    FunctionDef *def = function_value_resolve(NULL, handler);
    if (!def || !def->stmt) {
        return;   /* the handler function disappeared; nothing to call */
    }
    if (ui->handler_depth() > QT_HANDLER_MAX_DEPTH) {
        /* NOT CALLED, which is what breaks the loop. The message names the
         * handler and the shape, because "too deep" alone leaves an author
         * looking for a bug in the handler's body rather than at the fact that
         * it triggers itself. */
        warn_fmt(2117, "handler recursion",
                 "window: `%s` has re-entered itself %d deep and was not "
                 "called again -- a handler that changes what it is watching "
                 "calls itself, and a selection handler that refreshes is the "
                 "usual way in", handler, QT_HANDLER_MAX_DEPTH);
        return;
    }
    int saved_stopped = runtime_stopped;
    int saved_line = current_line;
    int saved_column = current_column;
    int before_gen = error_generation;

    Value result = invoke_function(def->stmt, NULL, 0, NULL);

    if (runtime_stopped || error_generation != before_gen) {
        if (raise_in_flight) {
            raise_report_contained();
        }
        runtime_stopped = saved_stopped;
        error_clear_state();
        ui->stop();
    }
    value_free(result);
    current_line = saved_line;
    current_column = saved_column;
}

/* ONE NON-BLOCKING ITERATION OF gBASIC'S OWN LOOP, driven by a Qt timer.
 *
 * Qt owns the wait (§5.1 direction A, measured), so gBASIC's sources cannot
 * have a `poll()` of their own. A Qt timer is serviced inside a NESTED Qt
 * event loop exactly as a QSocketNotifier is, which is the property that makes
 * direction A survive a modal dialog -- and it DRAINS BY CONSTRUCTION, running
 * the real loop body, which is the contract §5.1 had to state after a probe
 * that did not read its pipe fired 545,066 times for one byte.
 *
 * Returns 0 to ask Qt's loop to stop, which is what a raise inside a gBASIC
 * source means. */
static int qt_pump_gbasic(void) {
    if (!webserver_any_active() && !aux_loop_sources_active()) {
        return 1;   /* nothing of ours to service; Qt keeps the window up */
    }
    if (!webserver_run_event_loop_once()) {
        return 0;
    }
    return 1;
}

/* --- walking the declaration -------------------------------------------- */

#define QT_ERRBUF 256

/* FILL A `choice`'S LIST FROM AN ARRAY. ONE PIECE OF CODE for both doors --
 * the declared `options:` literal and the run-time `ui.options` -- because a
 * choice filled one way and refilled the other must hold the same thing, which
 * is the rule `qt_populate_table` follows for a table's rows.
 *
 * EVERY ITEM GOES THROUGH THE ONE RENDERER (PLAT-RENDER), so a list of numbers,
 * dates or money reads as a person would see it printed rather than as whatever
 * a bare cast produced. */
static int qt_fill_choice(void *root, const char *name, Value *list,
                          const char *whose) {
    char err[QT_ERRBUF];
    char message[512];
    err[0] = '\0';
    if (!ui->choice_clear(root, name, err, sizeof(err))) {
        snprintf(message, sizeof(message), "%s: %s", whose,
                 err[0] ? err : "that list could not be cleared");
        qt_raise(message);
        return 0;
    }
    size_t n = list->as.array.store ? list->as.array.store->count : 0;
    for (size_t i = 0; i < n; i++) {
        Value text = builtin_string_value(value_copy(list->as.array.store->items[i]));
        const char *shown = (text.kind == VALUE_STRING) ? text.as.string : "";
        err[0] = '\0';
        int ok = ui->choice_add(root, name, shown, err, sizeof(err));
        value_free(text);
        if (!ok) {
            snprintf(message, sizeof(message), "%s: %s", whose,
                     err[0] ? err : "that choice could not be added");
            qt_raise(message);
            return 0;
        }
    }
    return 1;
}

/* `named` IS THE PART'S OWN NAME, carried so a refusal and a note can say WHICH
 * one. `word` alone is the vocabulary word -- so a window with three buttons
 * got "on `button`", which identifies nothing a reader can go and edit. Found
 * by reading warning 2116's own output, not by a check: the assertions on
 * these messages all match a wildcard prefix, so the shortcoming was invisible
 * to the suite. */
static const char **qt_text_list(Value *arr, size_t *count, char *err,
                                 size_t err_size);

/* A SIZE IN CHARACTERS (docs/tui_design.md §8.1, Q3): `40 columns` and
 * `12 rows` reach here as the records `{ columns: 40 }` and `{ rows: 12 }`,
 * and become this backend's pixels by its `cell_size`, so Qt holds that many
 * characters of its font and the terminal that many cells. A bare number is
 * pixels, as it always was. 1 and *px for a size record, 0 for any other
 * value (left to the caller), -1 with `err` for a size that is wrong: on a
 * word that is no size, or columns for a height. */
static int ui_size_pixels(const char *word, Value *v, double *px, char *err,
                          size_t err_size) {
    if (!v || v->kind != VALUE_RECORD || v->as.record.count != 1) {
        return 0;
    }
    const char *unit = v->as.record.fields[0].name;
    Value *n = v->as.record.fields[0].value;
    int columns = strcmp(unit, "columns") == 0;
    if ((!columns && strcmp(unit, "rows") != 0) || !n || n->kind != VALUE_NUMBER) {
        return 0;
    }
    static const char *const across[] = { "width", "min_width", "max_width", "x", NULL };
    static const char *const down[] = { "height", "min_height", "max_height", "y", NULL };
    int is_across = 0, is_down = 0;
    for (size_t i = 0; across[i]; i++) {
        is_across |= strcmp(word, across[i]) == 0;
        is_down |= strcmp(word, down[i]) == 0;
    }
    if (!is_across && !is_down) {
        snprintf(err, err_size, "`%s:` is not a size, so it takes no %s", word, unit);
        return -1;
    }
    if (is_across != columns) {
        snprintf(err, err_size, "`%s:` is measured %s, so it takes %s, not %s", word,
                 is_across ? "across" : "down", is_across ? "columns" : "rows", unit);
        return -1;
    }
    int cw = 8, ch = 16;
    ui->cell_size(&cw, &ch);
    *px = n->as.num.value * (columns ? cw : ch);
    return 1;
}

static int qt_apply_options(void *node, Value *options, const char *word,
                            const char *named, int is_container) {
    char err[QT_ERRBUF];
    char message[512];
    if (!options || options->kind != VALUE_RECORD) {
        return 1;
    }
    for (size_t i = 0; i < options->as.record.count; i++) {
        RecordField *f = &options->as.record.fields[i];
        /* A RecordField holds a Value POINTER, not a Value. */
        Value *v = f->value;
        err[0] = '\0';
        if (strcmp(f->name, "label") == 0) {
            continue;   /* consumed at construction: where it goes is the parent's decision */
        }
        if (strcmp(f->name, "icon") == 0 && v->kind == VALUE_STRING && *v->as.string &&
            access(v->as.string, R_OK) != 0 && !ui_has("icons")) {
            continue;   /* a name, not a file: left out, as ui_group_walk said */
        }
        if (strcmp(f->name, "type") == 0) {
            continue;   /* read where a value is folded or a field built */
        }
        if (is_container && strcmp(f->name, "collapsed") == 0 && strcmp(word, "group") == 0) {
            continue;   /* set once the group's parts are built (qt_build_item) */
        }
        if (strcmp(f->name, "margin") == 0 || strcmp(f->name, "spacing") == 0) {
            if (v->kind != VALUE_NUMBER) {
                snprintf(message, sizeof(message),
                         "window: `%s:` on `%s` must be a number", f->name, word);
                qt_raise(message);
                return 0;
            }
            if (!ui->layout_number(node, f->name, (long)v->as.num.value, err,
                                     sizeof(err))) {
                snprintf(message, sizeof(message), "window: %s", err);
                qt_raise(message);
                return 0;
            }
            continue;
        }
        if (strcmp(f->name, "grow") == 0) {
            long weight = 1;
            if (v->kind == VALUE_NUMBER) {
                weight = (long)v->as.num.value;
            } else if (v->kind != VALUE_BOOL) {
                snprintf(message, sizeof(message),
                         "window: `grow:` must be a number or true");
                qt_raise(message);
                return 0;
            }
            if (!ui->grow(node, weight, err, sizeof(err))) {
                snprintf(message, sizeof(message), "window: %s", err);
                qt_raise(message);
                return 0;
            }
            continue;
        }
        if (strcmp(f->name, "across") == 0 || strcmp(f->name, "down") == 0) {
            /* HANDLED TOGETHER, so `across: 2, down: 2` is one call rather
             * than two re-adds -- and so the second does not have to undo the
             * first. Whichever name arrives first reads the other out of the
             * same options record. */
            RecordField *af = record_find(options, "across");
            RecordField *df = record_find(options, "down");
            long across = 1, down = 1;
            if (af && af->value && af->value->kind == VALUE_NUMBER) {
                across = (long)af->value->as.num.value;
            } else if (af) {
                qt_raise("window: `across:` must be a number of columns");
                return 0;
            }
            if (df && df->value && df->value->kind == VALUE_NUMBER) {
                down = (long)df->value->as.num.value;
            } else if (df) {
                qt_raise("window: `down:` must be a number of rows");
                return 0;
            }
            if (strcmp(f->name, "across") == 0 || !af) {
                if (!ui->span(node, across, down, err, sizeof(err))) {
                    snprintf(message, sizeof(message), "window: %s",
                             err[0] ? err : "that span was refused");
                    qt_raise(message);
                    return 0;
                }
            }
            continue;
        }
        if (gb_ui_option_structural(f->name)) {
            continue;
        }
        /* BY NAME, THROUGH QMetaObject. A property the widget does not carry
         * is refused rather than stored as a dynamic one nothing reads --
         * which is an option silently doing nothing, the defect the window
         * block's closed vocabulary exists to prevent one level up. */
        int ok = 0;
        double px = 0;
        int size = ui_size_pixels(f->name, v, &px, err, sizeof(err));
        if (size == 1) {
            ok = ui->set_number(node, f->name, px, err, sizeof(err));
        } else if (size == -1) {
            ok = 0;
        } else
        switch (v->kind) {
        case VALUE_STRING:
            ok = ui->set_text(node, f->name, v->as.string, err, sizeof(err));
            break;
        case VALUE_NUMBER:
            ok = ui->set_number(node, f->name, v->as.num.value, err, sizeof(err));
            break;
        case VALUE_BOOL:
            ok = ui->set_bool(node, f->name, v->as.boolean, err, sizeof(err));
            break;
        case VALUE_ARRAY: {
            size_t n = 0;
            const char **texts = qt_text_list(v, &n, err, sizeof(err));
            if (texts) {
                ok = ui->set_text_list(node, f->name, texts, n, err,
                                         sizeof(err));
                free(texts);
            }
            break;
        }
        default:
            snprintf(err, sizeof(err),
                     "`%s:` must be text, a number, true/false or a list of "
                     "texts", f->name);
            break;
        }
        if (!ok) {
            snprintf(message, sizeof(message), "window: on `%s`, %s",
                     (named && *named) ? named : word,
                     err[0] ? err : "that option was refused");
            qt_raise(message);
            return 0;
        }
        if (ok == 2) {
            /* SET, BUT NOT FOUND -- today that is only an `icon:` naming
             * something this machine's icon theme does not have. A WARNING and
             * not a raise, the position §0.14 takes for a missing syntax
             * definition and for the same reason: the program is perfectly
             * usable without the picture, and the failure is otherwise
             * INVISIBLE, a button with no icon looking exactly like one that
             * was never meant to have one. Refusing would make a program
             * unrunnable on a machine whose theme lacks one name -- and
             * measured, a headless machine has NO theme at all, which is the
             * release's own target. */
            warn_fmt(2116, "icon", "window: on `%s`, %s",
                     (named && *named) ? named : word, err);
        }
    }
    (void)is_container;
    return 1;
}

static int qt_build_items(void *parent, Value *items, void *root);

/* AN ARRAY OF TEXTS AS A C LIST, borrowing the strings. A property that
 * takes several values (today only `shortcut`) is given a list; anything
 * else in the list is refused here rather than passed on as an empty text. */
static const char **qt_text_list(Value *arr, size_t *count, char *err,
                                 size_t err_size) {
    size_t n = arr->as.array.store ? arr->as.array.store->count : 0;
    const char **out = malloc(sizeof(char *) * (n ? n : 1));
    if (!out) {
        abort();
    }
    for (size_t i = 0; i < n; i++) {
        Value *e = &arr->as.array.store->items[i];
        if (e->kind != VALUE_STRING) {
            snprintf(err, err_size, "a list of values must hold only text");
            free(out);
            return NULL;
        }
        out[i] = e->as.string;
    }
    *count = n;
    return out;
}
static int qt_build_menu(void *root, void *parent_menu, Value *menu);

/* A MENU IS BUILT BY ITS OWN WALK, because it is not laid out: its children are
 * actions and submenus rather than widgets in a box, and handing them to
 * `gb_qt_part` -- which maps a word to a widget -- has nothing to map. A
 * submenu recurses here, which is why `menu "Recent"` inside `menu "File"`
 * needed no vocabulary of its own. */
/* THE ENTRIES OF A MENU, from a node that has already been made. ONE WALK for
 * a bar menu, a submenu AND a `popup`, because two copies of it are two things
 * that can drift -- and the way they would drift is that a popup's items stop
 * agreeing with a bar menu's about what `shortcut:` or a submenu means, which
 * is the rule `would`/`execute` already follow in `automation`. The only thing
 * the three differ in is how the QMenu itself is made. */
static int qt_fill_menu(void *root, void *node, Value *menu) {
    char err[QT_ERRBUF];
    char message[512];
    RecordField *entries = record_find(menu, "items");
    if (!entries || !entries->value || entries->value->kind != VALUE_ARRAY) {
        return 1;
    }
    size_t count = entries->value->as.array.store
                       ? entries->value->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *part = &entries->value->as.array.store->items[i];
        if (part->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(part, "kind");
        const char *word = qt_record_text(part, "word");
        if (kind && strcmp(kind, "handler") == 0) {
            continue;   /* connected in the second pass, like every other */
        }
        if (!word) {
            continue;
        }
        if (strcmp(word, "menu") == 0) {
            if (!qt_build_menu(root, node, part)) {
                return 0;
            }
            continue;
        }
        if (strcmp(word, "separator") == 0) {
            err[0] = '\0';
            if (!ui->menu_separator(node, err, sizeof(err))) {
                snprintf(message, sizeof(message), "window: %s",
                         err[0] ? err : "that separator could not be added");
                qt_raise(message);
                return 0;
            }
            continue;
        }
        /* AN ITEM. Its `label:` is the text a person reads, consumed at
         * construction like a button's; everything else -- `shortcut:`,
         * `enabled:`, `checkable:` -- goes to the QAction's own QMetaObject by
         * name, which is the by-name route reaching a class nothing
         * anticipated. */
        const char *name = qt_record_text(part, "name");
        RecordField *opts = record_find(part, "options");
        const char *label = NULL;
        if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
            label = qt_record_text(opts->value, "label");
        }
        err[0] = '\0';
        void *act = ui->menu_item(root, node, name ? name : "",
                                    label ? label : "", err, sizeof(err));
        if (!act) {
            snprintf(message, sizeof(message), "window: %s",
                     err[0] ? err : "that item could not be added");
            qt_raise(message);
            return 0;
        }
        if (!qt_apply_options(act, opts ? opts->value : NULL, "item",
                              name, 0)) {
            return 0;
        }
    }
    return 1;
}

static int qt_build_menu(void *root, void *parent_menu, Value *menu) {
    char err[QT_ERRBUF];
    char message[512];
    const char *title = qt_record_text(menu, "label");
    err[0] = '\0';
    void *node = ui->menu(root, parent_menu, title ? title : "", err,
                            sizeof(err));
    if (!node) {
        snprintf(message, sizeof(message), "window: %s",
                 err[0] ? err : "that menu could not be built");
        qt_raise(message);
        return 0;
    }
    return qt_fill_menu(root, node, menu);
}

/* A `popup` -- the same entries, a different owner. It is registered by NAME
 * where a bar menu is captioned, which is §0.8's one-slot rule spent the other
 * way round, and it is parented to the WINDOW rather than added to the bar. */
static int qt_build_popup(void *root, Value *menu) {
    char err[QT_ERRBUF];
    char message[512];
    const char *name = qt_record_text(menu, "name");
    err[0] = '\0';
    void *node = ui->popup_menu(root, name ? name : "", err, sizeof(err));
    if (!node) {
        snprintf(message, sizeof(message), "window: %s",
                 err[0] ? err : "that popup menu could not be built");
        qt_raise(message);
        return 0;
    }
    return qt_fill_menu(root, node, menu);
}

static int qt_build_item(void *parent, Value *item, void *root) {
    char err[QT_ERRBUF];
    char message[512];
    const char *kind = qt_record_text(item, "kind");
    if (!kind) {
        qt_raise("window: this declaration is not a window record");
        return 0;
    }
    if (strcmp(kind, "handler") == 0) {
        return 1;   /* connected in a second pass, once every name exists */
    }
    const char *word = qt_record_text(item, "word");
    const char *name = qt_record_text(item, "name");
    RecordField *opts = record_find(item, "options");
    /* THE CAPTION IS IN `options` FOR A LEAF AND AT THE TOP LEVEL FOR A
     * LABELLED CONTAINER, and reading only the second meant `label:` REACHED
     * NOTHING -- shipped in the first backend commit and alive through four
     * increments. `field who( label: "Customer" )` in a form got
     * `addRow(QString(), w)`, an EMPTY label, and `check hold( label: "On
     * hold" )` rendered with no text at all. Nothing caught it because every
     * check in every fixture read a VALUE or some other property, and an
     * unlabelled widget raises nothing.
     *
     * THE SAME DEFECT WAS FOUND AND FIXED LOCALLY FOR A TABLE'S COLUMN
     * HEADERS an hour earlier, and I did not sweep -- which is PLAT-NUL's
     * standing lesson, that a defect found in one place is evidence about
     * every place that reads the same thing. One lookup here now serves every
     * word, and the menu and table paths read the same way. */
    const char *label = NULL;
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        label = qt_record_text(opts->value, "label");
    }
    if (!label) {
        label = qt_record_text(item, "label");
    }
    err[0] = '\0';

    if (strcmp(kind, "container") == 0 && word && strcmp(word, "popup") == 0) {
        /* THE ROOT, like a bar menu and for the same reason: a QMenu is placed
         * by nothing, so the container the declaration sits in is irrelevant
         * -- and the load-time pass has already refused one anywhere a layout
         * would have been asked to place it. */
        return qt_build_popup(root, item);
    }

    if (strcmp(kind, "container") == 0 && word &&
        (strcmp(word, "docks") == 0 || strcmp(word, "toolbar") == 0 ||
         strcmp(word, "status") == 0)) {
        /* THE ROOT, NOT THE PARENT (§0.30) -- the window's own furniture,
         * which is the `menu` rule for the identical measured reason: a
         * QMainWindow places its dock areas, its status bar and its tool bars
         * around the central widget, so the container a declaration happens to
         * sit in is irrelevant, and the load-time pass has already refused one
         * anywhere a layout would have been asked to place it.
         *
         * THE AREA RIDES IN `title`, which is where a `split`'s direction
         * already rides: the declaration's one free slot carries a word, and
         * the record puts a bare word in `name`, so it is handed over as the
         * title the backend reads. */
        /* THE ONE SLOT MEANS DIFFERENT THINGS, so it is handed over
         * differently: a `docks` block spends it on the AREA (the `split
         * across` arrangement, §0.19) where a `toolbar` spends it on its NAME
         * -- which is what `ui.set(win, "main", "movable", ...)` reaches and
         * what Qt keys a saved layout by. A `status` spends it on neither,
         * there being one bar per window. */
        const char *slot = qt_record_text(item, "name");
        int is_docks = strcmp(word, "docks") == 0;
        err[0] = '\0';
        /* a dock area where there is no docking (2129): a column on the
           window, each dock in it a group with its title (below) */
        int plain_docks = is_docks && !ui_has("docking");
        void *node = plain_docks
            ? ui->container(root, "column", NULL, NULL, err, sizeof(err))
            : ui->container(root, word, is_docks ? NULL : slot, is_docks ? slot : NULL,
                            err, sizeof(err));
        if (!node) {
            snprintf(message, sizeof(message), "window: %s",
                     err[0] ? err : "that furniture could not be built");
            qt_raise(message);
            return 0;
        }
        /* A TOOLBAR'S ENTRIES GO THROUGH THE MENU WALK, not the widget walk,
         * and that is the whole reason a toolbar needed no new part kind:
         * measured, a QToolBar's entries ARE QActions -- the same objects
         * §0.7 already builds -- so `qt_fill_menu` serves it unchanged and an
         * `item` means the same thing in both places by construction. Handing
         * them to `gb_qt_part` instead would map a word to a widget and find
         * nothing to map. */
        if (strcmp(word, "toolbar") == 0) {
            return qt_fill_menu(root, node, item);
        }
        RecordField *kids = record_find(item, "items");
        if (kids && kids->value && kids->value->kind == VALUE_ARRAY) {
            return qt_build_items(node, kids->value, root);
        }
        return 1;
    }

    if (strcmp(kind, "container") == 0 && word && strcmp(word, "menu") == 0) {
        /* THE ROOT, NOT THE PARENT, because a menu bar belongs to the window
         * and not to whatever container the declaration happens to sit in --
         * the load-time pass already refused a menu anywhere a layout would
         * have placed it. */
        return qt_build_menu(root, NULL, item);
    }

    if (strcmp(kind, "container") == 0 && word &&
        (strcmp(word, "table") == 0 || strcmp(word, "tree") == 0)) {
        /* A TABLE'S PARTS ARE COLUMNS, so it is built from its WHOLE field
         * list in one call and its children are NOT walked as widgets -- each
         * would otherwise become a QLineEdit standing in for a heading. The
         * caption is the column's `label:`, falling back to its name, which is
         * the same rule a form's row label follows. */
        RecordField *cols = record_find(item, "items");
        size_t ncols = (cols && cols->value && cols->value->kind == VALUE_ARRAY &&
                        cols->value->as.array.store)
                           ? cols->value->as.array.store->count : 0;
        const char **headers = ncols ? calloc(ncols, sizeof(char *)) : NULL;
        const char **aligns = ncols ? calloc(ncols, sizeof(char *)) : NULL;
        if (ncols && (!headers || !aligns)) {
            abort();
        }
        size_t at = 0;
        for (size_t i = 0; i < ncols; i++) {
            Value *col = &cols->value->as.array.store->items[i];
            if (col->kind != VALUE_RECORD) {
                continue;
            }
            /* THE CAPTION IS IN `options`, which is where a LEAF's
             * `label:` lives -- the top-level `label` field carries the
             * `group "Credit"` string form instead. Reading the wrong one
             * fell back to the field's NAME and produced a table captioned
             * `placed`/`who`/`total` rather than `Date`/`Customer`/`Total`:
             * a perfectly plausible header row, and every other check in the
             * fixture passed. The mapping oracle caught it on its first run,
             * which is the whole reason that tier exists. */
            RecordField *copts = record_find(col, "options");
            const char *cap = NULL;
            if (copts && copts->value && copts->value->kind == VALUE_RECORD) {
                /* A TREE'S DEPTH COLUMN IS DECLARED AND NOT DRAWN (§0.28), so
                 * it takes no header and no width. Skipped here rather than
                 * filtered afterwards, so the column indices a cell read uses
                 * are the drawn ones from the start. */
                RecordField *dep = record_find(copts->value, "depth");
                if (dep && dep->value && dep->value->kind == VALUE_BOOL &&
                    dep->value->as.boolean) {
                    continue;
                }
                cap = qt_record_text(copts->value, "label");
            }
            if (!cap) {
                cap = qt_record_text(col, "label");
            }
            if (!cap) {
                cap = qt_record_text(col, "name");
            }
            aligns[at] = (copts && copts->value &&
                          copts->value->kind == VALUE_RECORD)
                             ? qt_record_text(copts->value, "align") : NULL;
            headers[at++] = cap ? cap : "";
        }
        /* `to ask` BUILDS A DIFFERENT WIDGET, and it has to be decided HERE
         * rather than switched later: a QTableWidget IS its own model, so a
         * table cannot become model-backed after it is made. The declaration
         * is the only place that can say. */
        const char *tdir = qt_record_text(item, "direction");
        void *tnode;
        if (strcmp(word, "tree") == 0) {
            tnode = ui->tree(parent, name ? name : "", headers, (int)at,
                               err, sizeof(err));
        } else if (tdir && strcmp(tdir, "ask") == 0) {
            const char *cellfn = qt_record_text(item, "subject");
            tnode = ui->virtual_table(parent, name ? name : "", headers,
                                        (int)at, cellfn ? cellfn : "", err,
                                        sizeof(err));
        } else {
            tnode = ui->table(parent, name ? name : "", headers, (int)at,
                                err, sizeof(err));
        }
        free((void *)headers);
        if (!tnode) {
            free((void *)aligns);
            snprintf(message, sizeof(message), "window: %s",
                     err[0] ? err : "that table could not be built");
            qt_raise(message);
            return 0;
        }
        /* A COLUMN'S `align:`, set before the table is populated so every
         * cell is made with it. The value was checked at load (window_check). */
        for (size_t c = 0; c < at; c++) {
            if (aligns[c] && !ui->column_align(tnode, (int)c, aligns[c], err,
                                                 sizeof(err))) {
                free((void *)aligns);
                snprintf(message, sizeof(message), "window: %s", err);
                qt_raise(message);
                return 0;
            }
        }
        free((void *)aligns);
        /* `multi:` IS TRUE OR FALSE (§3 #7), refused here as `slider:` is,
         * so no backend has to say it in its own words */
        RecordField *mf = (opts && opts->value && opts->value->kind == VALUE_RECORD)
                              ? record_find(opts->value, "multi") : NULL;
        if (mf && mf->value && mf->value->kind != VALUE_BOOL) {
            snprintf(message, sizeof(message),
                     "window: on `%s`, `multi:` is true or false", name ? name : word);
            qt_raise(message);
            return 0;
        }
        return qt_apply_options(tnode, opts ? opts->value : NULL, word, name, 1);
    }

    if (strcmp(kind, "container") == 0) {
        /* A `split`'S SLOT IS ITS DIRECTION, NOT A NAME. The declaration has
         * one free slot (§0.8: a container carries a name OR options, never
         * both) and a splitter spends it on `across` or `down` -- so the word
         * is handed over as the construction string and the NAME is withheld,
         * which also keeps the splitter out of the by-name parts table where
         * it would have registered itself as "across". The load-time pass has
         * already refused anything but the two words. */
        const char *cword = word ? word : "";
        const char *cname = name;
        const char *clabel = label;
        /* DOCKS WHERE THERE IS NO DOCKING (2129, said by ui_group_walk): the
           area a column, each dock a group with its title, so what is in them
           is still there to use */
        if (!ui_has("docking")) {
            if (strcmp(cword, "docks") == 0) {
                cword = "column";
                cname = NULL;
            } else if (strcmp(cword, "dock") == 0) {
                cword = "group";
            }
        }
        if (strcmp(cword, "split") == 0) {
            clabel = name;
            cname = NULL;
        }
        void *node = ui->container(parent, cword, cname, clabel, err,
                                     sizeof(err));
        if (!node) {
            snprintf(message, sizeof(message), "window: %s",
                     err[0] ? err : "that container could not be built");
            qt_raise(message);
            return 0;
        }
        /* A COLLAPSIBLE GROUP (docs/ui_widgets_1_0.md §3 #10), made so before
         * any other option, since `collapsed:` needs it whichever is written
         * first */
        RecordField *cf = (opts && opts->value && opts->value->kind == VALUE_RECORD)
                              ? record_find(opts->value, "collapsible") : NULL;
        if (cf && cf->value) {
            if (strcmp(cword, "group") != 0) {
                snprintf(message, sizeof(message),
                         "window: `collapsible:` lets a group open and shut, and this is a `%s`",
                         cword);
                qt_raise(message);
                return 0;
            }
            if (cf->value->kind != VALUE_BOOL) {
                snprintf(message, sizeof(message),
                         "window: group `%s`: collapsible is true or false", cname ? cname : "");
                qt_raise(message);
                return 0;
            }
            err[0] = '\0';
            if (cf->value->as.boolean &&
                !ui->set_bool(node, "collapsible", 1, err, sizeof(err))) {
                snprintf(message, sizeof(message), "window: %s", err);
                qt_raise(message);
                return 0;
            }
        }
        if (!qt_apply_options(node, opts ? opts->value : NULL,
                              word ? word : "", name, 1)) {
            return 0;
        }
        RecordField *entries = record_find(item, "items");
        if (entries && entries->value && entries->value->kind == VALUE_ARRAY &&
            !qt_build_items(node, entries->value, root)) {
            return 0;
        }
        /* A GROUP SHUT FROM THE START is shut once it holds its parts, so
         * they are what is hidden; refused, as any option, off a group not
         * declared collapsible */
        RecordField *shut = (strcmp(cword, "group") == 0 && opts && opts->value &&
                             opts->value->kind == VALUE_RECORD)
                                ? record_find(opts->value, "collapsed") : NULL;
        if (shut && shut->value) {
            err[0] = '\0';
            if (shut->value->kind != VALUE_BOOL) {
                snprintf(message, sizeof(message),
                         "window: group `%s`: collapsed is true or false", cname ? cname : "");
                qt_raise(message);
                return 0;
            }
            if (!ui->set_bool(node, "collapsed", shut->value->as.boolean, err, sizeof(err))) {
                snprintf(message, sizeof(message), "window: on `%s`, %s", cname ? cname : "group",
                         err);
                qt_raise(message);
                return 0;
            }
        }
        return 1;
    }

    /* RADIOS (docs/ui_widgets_1_0.md §3 #1): a `choice` declaring
     * `radios: true` (or "across", or "down") is asked of the backend as the
     * part `radios`, then given its direction; everything else about it is a
     * choice's. Checked here, where `options:` is: on a choice only. */
    const char *radios = NULL;
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        RecordField *rf = record_find(opts->value, "radios");
        if (rf && rf->value) {
            if (!word || strcmp(word, "choice") != 0) {
                snprintf(message, sizeof(message),
                         "window: `radios:` draws a choice as radio buttons, and `%s` is a %s",
                         name ? name : "this", word ? word : "part");
                qt_raise(message);
                return 0;
            }
            Value *rv = rf->value;
            if (rv->kind == VALUE_BOOL) {
                radios = rv->as.boolean ? "across" : NULL;
            } else if (rv->kind == VALUE_STRING &&
                       (strcmp(rv->as.string, "across") == 0 || strcmp(rv->as.string, "down") == 0)) {
                radios = rv->as.string;
            } else {
                snprintf(message, sizeof(message),
                         "window: choice `%s`: radios is true, \"across\" or \"down\"",
                         name ? name : "");
                qt_raise(message);
                return 0;
            }
        }
    }
    /* AN EDITABLE CHOICE (docs/ui_widgets_1_0.md §3 #8): a `choice` declaring
     * `editable: true` takes typing as well as a pick from its list, and is
     * asked of the backend as the part `combo`; its text is what is typed
     * or picked, whether or not the list holds it. */
    int combo = 0;
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        RecordField *ef = record_find(opts->value, "editable");
        if (ef && ef->value) {
            if (!word || strcmp(word, "choice") != 0) {
                snprintf(message, sizeof(message),
                         "window: `editable:` lets a choice take typing, and `%s` is a %s",
                         name ? name : "this", word ? word : "part");
                qt_raise(message);
                return 0;
            }
            if (ef->value->kind != VALUE_BOOL) {
                snprintf(message, sizeof(message),
                         "window: choice `%s`: editable is true or false", name ? name : "");
                qt_raise(message);
                return 0;
            }
            combo = ef->value->as.boolean;
            if (combo && radios) {
                snprintf(message, sizeof(message),
                         "window: choice `%s` is drawn as radios, which take no typing -- "
                         "drop `radios:` or `editable:`", name ? name : "");
                qt_raise(message);
                return 0;
            }
        }
    }
    /* A SWITCH (docs/ui_widgets_1_0.md §3 #13): a `check` declaring
     * `switch: true` is drawn as an on/off switch, a check in every other
     * way, and asked of the backend as the part `switch`. */
    int switched = 0;
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        RecordField *sf = record_find(opts->value, "switch");
        if (sf && sf->value) {
            if (!word || strcmp(word, "check") != 0) {
                snprintf(message, sizeof(message),
                         "window: `switch:` draws a check as a switch, and `%s` is a %s",
                         name ? name : "this", word ? word : "part");
                qt_raise(message);
                return 0;
            }
            if (sf->value->kind != VALUE_BOOL) {
                snprintf(message, sizeof(message),
                         "window: check `%s`: switch is true or false", name ? name : "");
                qt_raise(message);
                return 0;
            }
            switched = sf->value->as.boolean;
        }
    }
    /* A DATE, TIME OR DATETIME FIELD (docs/ui_widgets_1_0.md §3 #2): a `field`
     * whose `type:` is one of those is asked of the backend as that word,
     * the toolkit's own entry with a calendar; it reads and writes gBASIC's
     * text for the kind, so its binding is a typed field's. */
    const char *typed_word = NULL;
    if (word && strcmp(word, "field") == 0 && opts && opts->value &&
        opts->value->kind == VALUE_RECORD) {
        const char *declared = qt_record_text(opts->value, "type");
        if (declared && (strcmp(declared, "date") == 0 || strcmp(declared, "time") == 0 ||
                         strcmp(declared, "datetime") == 0)) {
            typed_word = declared;
        }
    }
    /* A NUMBER STEPPED OR SLID (docs/ui_widgets_1_0.md §3 #4, #5): a `field`
     * declaring `step:` is asked of the backend as `spin`, one declaring
     * `slider: true` as `slider`, each holding a number between `min` and
     * `max` (a slider 0 to 100 and a spin box any number until told), shown
     * to as many decimals as the step, `min` or `max` was written with. */
    const char *stepper = NULL;
    int stepper_decimals = 0;
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        RecordField *sf = record_find(opts->value, "slider");
        RecordField *pf = record_find(opts->value, "step");
        if (sf && sf->value && (sf->value->kind != VALUE_BOOL)) {
            snprintf(message, sizeof(message), "window: `%s`'s slider: is true or false", name ? name : "");
            qt_raise(message);
            return 0;
        }
        int sliding = sf && sf->value && sf->value->as.boolean;
        if ((sliding || pf) && (!word || strcmp(word, "field") != 0)) {
            snprintf(message, sizeof(message),
                     "window: `%s:` steps a `field` holding a number, and `%s` is a %s",
                     sliding ? "slider" : "step", name ? name : "this", word ? word : "part");
            qt_raise(message);
            return 0;
        }
        if (sliding || pf) {
            const char *declared = qt_record_text(opts->value, "type");
            /* MONEY STEPPED (§3 #4's last piece): a spin box typed with a
               currency holds an amount of it, shown to its minor unit at
               least, and the form binds it as that money */
            unsigned char minor = 0;
            int money = declared && currency_find_alpha(declared, NULL, &minor, NULL);
            if (money && sliding) {
                snprintf(message, sizeof(message),
                         "window: field `%s` is typed {%s}, and a slider holds a plain number -- "
                         "step money with `step:`", name ? name : "", declared);
                qt_raise(message);
                return 0;
            }
            if (declared && strcmp(declared, "number") != 0 && !money) {
                snprintf(message, sizeof(message),
                         "window: field `%s` steps a number or an amount of money, and is typed {%s}",
                         name ? name : "", declared);
                qt_raise(message);
                return 0;
            }

            static const char *const bounds[] = { "step", "min", "max" };
            double at[3] = { 1, 0, 0 };
            int given[3] = { 0, 0, 0 };
            for (int b = 0; b < 3; b++) {
                RecordField *bf = record_find(opts->value, bounds[b]);
                if (!bf || !bf->value) {
                    continue;
                }
                if (bf->value->kind != VALUE_NUMBER || !isfinite(bf->value->as.num.value)) {
                    snprintf(message, sizeof(message), "window: field `%s`'s %s: is a number",
                             name ? name : "", bounds[b]);
                    qt_raise(message);
                    return 0;
                }
                given[b] = 1;
                at[b] = bf->value->as.num.value;
                Value shown = builtin_string_value(value_copy(*bf->value));
                const char *dot = shown.kind == VALUE_STRING ? strchr(shown.as.string, '.') : NULL;
                int d = dot ? (int)strlen(dot + 1) : 0;
                if (d > stepper_decimals) {
                    stepper_decimals = d > 6 ? 6 : d;
                }
                value_free(shown);
            }
            if (money && stepper_decimals > minor) {
                snprintf(message, sizeof(message),
                         "window: field `%s`'s step, min or max is finer than a {%s}'s %d decimal%s",
                         name ? name : "", declared, minor, minor == 1 ? "" : "s");
                qt_raise(message);
                return 0;
            }
            if (money) {
                stepper_decimals = minor;
            }
            if (given[0] && !(at[0] > 0)) {
                snprintf(message, sizeof(message), "window: field `%s`'s step: is a number above 0", name ? name : "");
                qt_raise(message);
                return 0;
            }
            if (given[1] && given[2] && at[1] > at[2]) {
                snprintf(message, sizeof(message), "window: field `%s`'s min: is above its max:", name ? name : "");
                qt_raise(message);
                return 0;
            }
            stepper = sliding ? "slider" : "spin";
        }
    }
    /* `edits: true` (Studio, 2026-12-01): a source or memo keeps a log of
     * its edits for ui.edits. Off by default, since the removed text needs a
     * copy of the buffer. Checked here, where `radios:` is. */
    int keeps_edits = 0;
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        RecordField *ef = record_find(opts->value, "edits");
        if (ef && ef->value) {
            if (!word || (strcmp(word, "source") != 0 && strcmp(word, "memo") != 0)) {
                snprintf(message, sizeof(message),
                         "window: `edits:` keeps the edits of a `source` or a `memo`, and `%s` is a %s",
                         name ? name : "this", word ? word : "part");
                qt_raise(message);
                return 0;
            }
            if (ef->value->kind != VALUE_BOOL) {
                snprintf(message, sizeof(message), "window: `%s`'s edits: is true or false", name ? name : "");
                qt_raise(message);
                return 0;
            }
            keeps_edits = ef->value->as.boolean;
        }
    }
    /* MARKDOWN WHERE THERE IS NO NOTEBOOK (2129, said by ui_group_walk): its
       text, as written, in a read-only memo */
    int markdown_stand_in = word && strcmp(word, "markdown") == 0 && !ui_has("notebook");
    void *node = ui->part(parent, radios ? "radios" : combo ? "combo" : switched ? "switch" : stepper ? stepper : typed_word ? typed_word
                                  : (markdown_stand_in ? "memo" : (word ? word : "")),
                          name, markdown_stand_in ? NULL : label, err, sizeof(err));
    if (node && markdown_stand_in) {
        if (!ui->set_bool(node, "read_only", 1, err, sizeof(err)) ||
            (label && *label && !ui->set_text(node, "text", label, err, sizeof(err)))) {
            node = NULL;
        }
    }
    if (node && radios && !ui->set_text(node, "radios", radios, err, sizeof(err))) {
        node = NULL;
    }
    /* the decimals before `min`, `max` and `step` are set, so none is
       rounded to a whole number on its way in */
    if (node && stepper && !ui->set_number(node, "decimals", stepper_decimals, err, sizeof(err))) {
        node = NULL;
    }
    if (node && keeps_edits && !ui->set_bool(node, "edits", 1, err, sizeof(err))) {
        node = NULL;
    }
    if (!node) {
        snprintf(message, sizeof(message), "window: %s",
                 err[0] ? err : "that part could not be built");
        qt_raise(message);
        return 0;
    }
    if (!qt_apply_options(node, opts ? opts->value : NULL, word ? word : "",
                          name, 0)) {
        return 0;
    }
    /* A DECLARED `options:` LIST, for the fixed case -- a direction, a status,
     * a currency -- where typing them out is the honest thing. The data-driven
     * case is `ui.options`, and BAG's editor needs both in one program: the
     * directions are fixed and the areas are not, which is the measurement
     * that said support both rather than one.
     *
     * AFTER the property pass, because `options` is a STRUCTURAL option (it is
     * no Qt property, a QComboBox's items not being one) and so was skipped
     * there; and refused on anything that is not a `choice`, since a list of
     * items means nothing to a field or a button. */
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        RecordField *list = record_find(opts->value, "options");
        if (list && list->value) {
            if (!word || strcmp(word, "choice") != 0) {
                snprintf(message, sizeof(message),
                         "window: only a `choice` holds a list of options, not "
                         "'%s'", word ? word : "?");
                qt_raise(message);
                return 0;
            }
            if (list->value->kind != VALUE_ARRAY) {
                snprintf(message, sizeof(message),
                         "window: `choice %s( options: ... )` needs a list, and "
                         "it holds %s", name ? name : "?",
                         value_kind_name(list->value->kind));
                qt_raise(message);
                return 0;
            }
            if (!qt_fill_choice(root, name, list->value, "window")) {
                return 0;
            }
        }
    }

    /* THE HIGHLIGHTER, which is the one thing in this vocabulary the by-name
     * property route cannot reach: it is an OBJECT attached to a document, so
     * `indexOfProperty` has nothing to find -- hence `language:` and `theme:`
     * are structural and handled here, the shape `options:` above follows.
     *
     * REFUSED ON ANYTHING BUT A `source`, because a language means nothing to
     * a button and `setProperty("language", ...)` would have stored a dynamic
     * property that nothing reads -- an option that silently does nothing,
     * which is the failure class this whole backend is tested against. */
    if (opts && opts->value && opts->value->kind == VALUE_RECORD &&
        (!word || strcmp(word, "source") != 0 || ui_has("highlighting"))) {
        RecordField *lang = record_find(opts->value, "language");
        RecordField *thm = record_find(opts->value, "theme");
        int is_source = word && strcmp(word, "source") == 0;
        if ((lang || thm) && !is_source) {
            snprintf(message, sizeof(message),
                     "window: only a `source` carries `%s`, not '%s'",
                     lang ? "language" : "theme", word ? word : "?");
            qt_raise(message);
            return 0;
        }
        /* THE THEME IS CHECKED FIRST, because it means something with or
         * without a language: with one it colours the definition, without
         * one it gives a plain editor the theme's own background and text
         * (asked for by gBASIC Studio, whose editor for an unknown file was
         * the one light pane in a dark window). */
        const char *theme_text = NULL;
        if (is_source && thm && thm->value) {
            if (thm->value->kind != VALUE_STRING) {
                snprintf(message, sizeof(message),
                         "window: `source %s( theme: ... )` needs \"light\" "
                         "or \"dark\" as text, and it holds %s",
                         name ? name : "?",
                         value_kind_name(thm->value->kind));
                qt_raise(message);
                return 0;
            }
            theme_text = thm->value->as.string;
            /* SPELLED OUT, because an unrecognised word would fall through to
             * asking Qt's palette -- which answers something reasonable, so
             * `theme: "Dark"` would look like a theme that does not work
             * rather than a word that is not one. */
            /* A KSyntaxHighlighting THEME BY NAME too (§0.38 D1), checked
             * against the repository, which searches the syntax path's
             * themes/ as well as its own. A build without the library (-1)
             * lets the name through to the warning below, which says why
             * there are no colours. */
            if (strcmp(theme_text, "light") != 0 &&
                strcmp(theme_text, "dark") != 0 &&
                ui->theme_known(theme_text) == 0) {
                char *all = ui->theme_names();
                const char *set[128];
                int n = 0;
                for (char *p = all; p && *p && n < 127;) {
                    set[n++] = p;
                    char *nl = strchr(p, '\n');
                    if (!nl) { break; }
                    *nl = '\0';
                    p = nl + 1;
                }
                set[n] = NULL;
                const char *near = gb_nearest_word(theme_text, set);
                /* No near miss: the names themselves (as many as the message
                 * holds), since a theme's name ("Breeze Light") is not
                 * something to guess at. */
                char listing[360];
                size_t at = 0;
                listing[0] = '\0';
                for (int k = 0; !near && k < n; k++) {
                    size_t need = strlen(set[k]) + 4;
                    if (at + need + 8 >= sizeof(listing)) {
                        snprintf(listing + at, sizeof(listing) - at, ", ...");
                        break;
                    }
                    at += (size_t)snprintf(listing + at, sizeof(listing) - at,
                                           "%s\"%s\"", k ? ", " : "", set[k]);
                }
                if (near) {
                    snprintf(message, sizeof(message),
                             "window: `source %s( theme: \"%s\" )` is not a "
                             "theme -- did you mean \"%s\"? (\"light\", "
                             "\"dark\" or a KSyntaxHighlighting theme's name)",
                             name ? name : "?", theme_text, near);
                } else {
                    snprintf(message, sizeof(message),
                             "window: `source %s( theme: \"%s\" )` is not a "
                             "theme; write \"light\", \"dark\" or a theme's "
                             "name: %s",
                             name ? name : "?", theme_text, listing);
                }
                free(all);
                qt_raise(message);
                return 0;
            }
        }
        if (is_source && lang && lang->value) {
            if (lang->value->kind != VALUE_STRING) {
                snprintf(message, sizeof(message),
                         "window: `source %s( language: ... )` needs the "
                         "language's name as text, and it holds %s",
                         name ? name : "?",
                         value_kind_name(lang->value->kind));
                qt_raise(message);
                return 0;
            }
            err[0] = '\0';
            if (!ui->highlight(root, name, lang->value->as.string,
                                 theme_text, err, sizeof(err))) {
                /* A WARNING, NOT A RAISE, and the distinction is the whole
                 * reason this is affordable: the editor is built, editable
                 * and perfectly usable without highlighting, so stopping the
                 * program would be a worse answer than saying so -- the
                 * position `odbc.connect` takes on a driver that needs
                 * ClientCharset. AND IT MUST BE SAID: an absent definition
                 * still formats every line with the theme's normal text, so
                 * there is nothing on screen to notice. */
                warn_fmt(2115, "highlighting", "window: %s",
                         err[0] ? err : "the syntax definition could not be "
                                        "applied");
            }
        } else if (theme_text) {
            err[0] = '\0';
            if (!ui->theme_plain(root, name, theme_text, err, sizeof(err))) {
                /* A WARNING for the same reason as above: the editor works,
                 * only its colours are missing, and that has to be said. */
                warn_fmt(2115, "highlighting", "window: %s",
                         err[0] ? err : "the theme could not be applied");
            }
        }
    }
    /* THE MARGIN (§0.29), structural for the same reason as the highlighter:
     * `line_numbers:` and `marks:` each build a CHILD WIDGET, so there is no
     * property for the by-name route to find.
     *
     * REFUSED ON ANYTHING BUT A `source`, and that refusal is what makes the
     * option honest rather than decorative -- a `memo` has no gutter and never
     * will, so `memo notes( line_numbers: true )` would otherwise be accepted
     * in silence and do nothing, which is this backend's own failure class. */
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        RecordField *lnum = record_find(opts->value, "line_numbers");
        RecordField *mk = record_find(opts->value, "marks");
        int is_source = word && strcmp(word, "source") == 0;
        if ((lnum || mk) && !is_source) {
            snprintf(message, sizeof(message),
                     "window: only a `source` has a margin, so `%s` cannot "
                     "carry `%s`",
                     word ? word : "?", lnum ? "line_numbers" : "marks");
            qt_raise(message);
            return 0;
        }
        if (is_source && (lnum || mk)) {
            int numbers = 0, marks = 0;
            /* A LITERAL `true`, the rule §0.28's `depth:` set: anything else
             * is refused rather than read for truthiness, because in gBASIC
             * every non-empty string is true and `line_numbers: "no"` would
             * turn them ON. */
            if (lnum && lnum->value) {
                if (lnum->value->kind != VALUE_BOOL) {
                    snprintf(message, sizeof(message),
                             "window: `source %s( line_numbers: ... )` is "
                             "true or false, and it holds %s",
                             name ? name : "?",
                             value_kind_name(lnum->value->kind));
                    qt_raise(message);
                    return 0;
                }
                numbers = lnum->value->as.boolean ? 1 : 0;
            }
            if (mk && mk->value) {
                if (mk->value->kind != VALUE_BOOL) {
                    snprintf(message, sizeof(message),
                             "window: `source %s( marks: ... )` is true or "
                             "false, and it holds %s", name ? name : "?",
                             value_kind_name(mk->value->kind));
                    qt_raise(message);
                    return 0;
                }
                marks = mk->value->as.boolean ? 1 : 0;
            }
            err[0] = '\0';
            if (!ui->gutter_enable(root, name, numbers, marks, err,
                                     sizeof(err))) {
                snprintf(message, sizeof(message), "window: %s",
                         err[0] ? err : "the margin could not be created");
                qt_raise(message);
                return 0;
            }
        }
    }
    return 1;
}

static int qt_build_items(void *parent, Value *items, void *root) {
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            qt_raise("window: this declaration is not a window record");
            return 0;
        }
        if (!qt_build_item(parent, entry, root)) {
            return 0;
        }
    }
    return 1;
}

/* BINDING IN A PASS OF ITS OWN, after the whole tree exists. Not for symmetry
 * with the handler pass: a form must be able to populate its parts, and the
 * build walk hands one widget at a time to the backend with no place to carry
 * a record down -- so threading the subject through `qt_build_items` would
 * change a signature every container shares in order to serve the one kind
 * that has a subject.
 *
 * ONLY A FORM'S DIRECT CHILDREN BIND. A `form` may hold a `row` holding
 * fields, and binding those would make the record's shape depend on the
 * LAYOUT -- so a nested container is walked for a form of its OWN and
 * otherwise left alone. That is a stated limit rather than a gap: the fix, if
 * a real case wants it, is for the inner container to say whose subject it
 * serves, which is what `form to edit` already spells. */
/* FILL A FORM'S PARTS FROM ITS SUBJECT. Extracted from `qt_bind_form` for the
 * reason `qt_populate_table` was: OPENING a window and RE-SHOWING a form must
 * go through one piece of code, or a form renders one way at open and another
 * afterwards -- and a form that cannot be re-shown was a GAP, found by trying
 * to write BAG's editor, where choosing a row has to show that area.
 *
 * `filled` COUNTS WHAT IT WROTE, so `ui.refresh` can answer how many things it
 * drew rather than a bare success. That is the difference between "it ran" and
 * "it did something", and every defect this backend has is the first kind. */
static int qt_populate_form(void *root, Value *form, Value *slot,
                            const char *window_name, int *filled) {
    char err[QT_ERRBUF];
    char message[512];
    /* READ FROM THE FORM rather than passed in, so a refresh cannot be handed
     * a direction the declaration does not have. */
    const char *direction = qt_record_text(form, "direction");
    if (!direction) {
        direction = "edit";
    }
    RecordField *entries = record_find(form, "items");
    if (!entries || !entries->value || entries->value->kind != VALUE_ARRAY) {
        return 1;
    }
    size_t count = entries->value->as.array.store
                       ? entries->value->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *part = &entries->value->as.array.store->items[i];
        if (part->kind != VALUE_RECORD) {
            continue;
        }
        const char *word = qt_record_text(part, "word");
        const char *name = qt_record_text(part, "name");
        if (!qt_bindable_word(word) || !name) {
            continue;
        }
        /* A `show` FORM'S PARTS TAKE NO TYPING. Done before the value is
         * written, so even a part with nothing to show is still display only
         * -- otherwise an absent field would be the one place a one-way form
         * silently accepted an edit. */
        if (strcmp(direction, "show") == 0) {
            err[0] = '\0';
            if (!ui->set_display_only(root, name, 1, err, sizeof(err))) {
                snprintf(message, sizeof(message), "window `%s`: %s",
                         window_name, err[0] ? err : "that part could not be "
                                                      "made display only");
                qt_raise(message);
                return 0;
            }
        }
        RecordField *field = record_find(slot, name);
        if (!field || !field->value) {
            /* AN ABSENT FIELD LEAVES THE PART EMPTY AND DOES NOT RAISE,
             * because for `to edit` the form's job is to PRODUCE the record: a
             * field absent at open is the ordinary state of a form being
             * filled in, and the fold adds it, so by the time anybody reads
             * the record it is there. A "new customer" form has every field
             * absent until somebody types.
             *
             * NOT because it matches a SCALAR read -- a claim written here
             * first and MEASURED FALSE: `r.missing` on a record RAISES
             * `unknown record field`. What it does match is a PROJECTION,
             * where `rows.amount` answers `unknown` for a row that lacks the
             * field, for the reason stated there: raising would make it
             * unusable on real business data, which legitimately has holes.
             * A form populating a dozen fields is that situation and not the
             * scalar one. (The same false sentence was in `eval.c`'s own
             * projection comment and in the reference; both corrected, and
             * run_projection.sh now asserts the difference.)
             *
             * THE COST IS SHARPER THAN "NOT CAUGHT" AND IS PINNED BY A CHECK
             * IN THE FIXTURE: a MISSPELLED part name leaves the intended field
             * holding its CAPTURED value and adds a second field named after
             * the typo, so typing into that part changes nothing the author
             * meant and nothing says so -- the same silent-discard class that
             * `to show`'s read-only exists to prevent, arriving by another
             * door. The refusal that would catch it is the one that breaks the
             * new-record case, so what it wants is an opt-in from the author
             * (a form declaring its subject's fields fixed), not a rule. */
            continue;
        }
        /* THROUGH THE ONE RENDERER (PLAT-RENDER), so money, a date and a
         * duration reach the widget in the words the language itself uses.
         * `builtin_string_value` CONSUMES its argument, so the copy handed to
         * it is not freed here. */
        /* NOTHING SHOWS AS AN EMPTY FIELD, never as the word: a form shown
           the word `nothing` and saved untouched wrote that text into the
           record (found 2026-12-01 binding a datetime field to nothing, which
           refused the word outright). Read back, an empty field is the value
           it started from (qt_fold_back). */
        int absent = field->value->kind == VALUE_NULL || field->value->kind == VALUE_UNKNOWN;
        Value text = absent ? value_string("") : builtin_string_value(value_copy(*field->value));
        if (text.kind != VALUE_STRING) {
            value_free(text);
            continue;
        }
        err[0] = '\0';
        int ok = ui->write(root, name, text.as.string, err, sizeof(err));
        value_free(text);
        if (ok && filled) {
            *filled = *filled + 1;
        }
        if (!ok) {
            /* A `choice` WHOSE LIST IS NOT FILLED YET IS NOT A MISTAKE, and
             * the ordering makes it ordinary: a declared `options:` list is
             * filled at construction and so is there, but one filled by
             * `ui.options` can only be filled AFTER the window is open --
             * which is after this pass. So the subject's value has nothing to
             * match and the selection is simply left alone.
             *
             * It is the same ruling §0.5 already made one line up, where a
             * field the record does not have is left empty rather than
             * refused because that is what a form filling in a NEW record
             * needs. Every other word still raises, so a real refusal is not
             * swallowed. */
            const char *word = qt_record_text(part, "word");
            if (word && strcmp(word, "choice") == 0) {
                continue;
            }
            snprintf(message, sizeof(message),
                     "window `%s`: `%s` could not be shown -- %s", window_name,
                     name, err[0] ? err : "the part refused that value");
            qt_raise(message);
            return 0;
        }
    }
    return 1;
}

static int qt_bind_form(void *root, Value *form, const char *window_name) {
    char message[512];
    const char *subject = qt_record_text(form, "subject");
    const char *direction = qt_record_text(form, "direction");
    if (!subject || !direction) {
        return 1;
    }
    Value *slot = qt_subject_slot(subject);
    if (!slot) {
        snprintf(message, sizeof(message),
                 "window `%s`: `form to %s %s` found no `%s` -- ui.open reads "
                 "the subject from the frame that calls it",
                 window_name, direction, subject, subject);
        qt_raise(message);
        return 0;
    }
    if (slot->kind != VALUE_RECORD) {
        snprintf(message, sizeof(message),
                 "window `%s`: `form to %s %s` needs a record, and `%s` holds "
                 "%s", window_name, direction, subject, subject,
                 value_kind_name(slot->kind));
        qt_raise(message);
        return 0;
    }
    QtOpenWindow *entry = qt_window_entry(window_name);
    /* ONE CAPTURE PER SUBJECT, not per form. Two forms may edit one record --
     * the fixture's own `cust` is split across a column and a group, which is
     * how a long form is laid out -- and a second capture of the same variable
     * would be a second answer to `ui.subject`. The FOLD still visits every
     * form carrying that subject, so a record spread over several groups is
     * gathered back whole. */
    int already = 0;
    for (size_t i = 0; entry && i < entry->binding_count; i++) {
        if (strcmp(entry->bindings[i].subject, subject) == 0) {
            already = 1;
            /* ONE CONTAINER EDITING IT MAKES IT EDITED, whichever was
             * declared first: a `to show` table beside a `to edit` one on
             * the same list left `ui.subject` unfolded when it came first */
            if (strcmp(direction, "edit") == 0 &&
                strcmp(entry->bindings[i].direction, "edit") != 0) {
                free(entry->bindings[i].direction);
                entry->bindings[i].direction = copy_string("edit");
            }
            break;
        }
    }
    if (entry && !already) {
        QtBinding *grown = realloc(entry->bindings,
                                   sizeof(*entry->bindings) *
                                       (entry->binding_count + 1));
        if (!grown) {
            abort();
        }
        entry->bindings = grown;
        entry->bindings[entry->binding_count].subject = copy_string(subject);
        entry->bindings[entry->binding_count].direction = copy_string(direction);
        entry->bindings[entry->binding_count].record = value_copy(*slot);
        entry->binding_count++;
    }
    int drawn = 0;
    return qt_populate_form(root, form, slot, window_name, &drawn);
}

static int qt_populate_table(void *root, Value *table, Value *slot,
                             const char *window_name);
static int qt_populate_tree(void *root, Value *tree, Value *slot,
                            const char *window_name);

/* HOW MANY PARTS A SUBJECT DRIVES, without touching any of them. Needed
 * BEFORE anything is written, so that an ambiguous name is refused rather
 * than half-acted-on. */
static int qt_count_subject(Value *items, const char *subject) {
    int found = 0;
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(entry, "kind");
        if (!kind || strcmp(kind, "container") != 0) {
            continue;
        }
        const char *word = qt_record_text(entry, "word");
        const char *mine = qt_record_text(entry, "subject");
        if (word && mine && strcmp(mine, subject) == 0 &&
            (strcmp(word, "form") == 0 || strcmp(word, "table") == 0)) {
            found++;
            continue;
        }
        RecordField *nested = record_find(entry, "items");
        if (nested && nested->value && nested->value->kind == VALUE_ARRAY) {
            found += qt_count_subject(nested->value, subject);
        }
    }
    return found;
}

/* EVERY FORM AND TABLE CARRYING ONE SUBJECT, RE-SHOWN. A subject can drive
 * several parts -- §0.5's own fixture splits `cust` across a column and a
 * group, which is how a long form is laid out -- and `ui.subject` already
 * folds across all of them, so re-showing has to visit all of them too or the
 * two directions would disagree about what a subject reaches.
 *
 * `drawn` accumulates across them; `found` counts the NODES, which is what
 * separates "nothing matched" from "matched and wrote nothing" -- a form whose
 * record has no fields yet is the second, and is ordinary. */
static int qt_reshow_subject(void *root, Value *items, const char *subject,
                             Value *slot, const char *window_name, int *drawn,
                             int *found) {
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(entry, "kind");
        if (!kind || strcmp(kind, "container") != 0) {
            continue;
        }
        const char *word = qt_record_text(entry, "word");
        const char *mine = qt_record_text(entry, "subject");
        if (word && mine && strcmp(mine, subject) == 0) {
            if (strcmp(word, "form") == 0) {
                if (slot->kind != VALUE_RECORD) {
                    char message[512];
                    snprintf(message, sizeof(message),
                             "ui.refresh: `%s` fills a form, so it needs a "
                             "record, and it holds %s", subject,
                             value_kind_name(slot->kind));
                    qt_raise(message);
                    return 0;
                }
                if (!qt_populate_form(root, entry, slot, window_name, drawn)) {
                    return 0;
                }
                *found = *found + 1;
                continue;
            }
            if (strcmp(word, "table") == 0 || strcmp(word, "tree") == 0) {
                if (slot->kind != VALUE_ARRAY) {
                    char message[512];
                    snprintf(message, sizeof(message),
                             "ui.refresh: `%s` fills a %s, so it needs a "
                             "list of records, and it holds %s", subject, word,
                             value_kind_name(slot->kind));
                    qt_raise(message);
                    return 0;
                }
                /* A TREE REFRESHES THROUGH ITS OWN POPULATE -- the same door
                 * its open uses, which is §0.11's rule -- and it is the reason
                 * Studio's file browser had to be a table until now: a
                 * directory expanding changes the row count. */
                int ok = strcmp(word, "tree") == 0
                             ? qt_populate_tree(root, entry, slot, window_name)
                             : qt_populate_table(root, entry, slot, window_name);
                if (!ok) {
                    return 0;
                }
                *drawn = *drawn + (int)(slot->as.array.store
                                            ? slot->as.array.store->count : 0);
                *found = *found + 1;
                continue;
            }
        }
        RecordField *nested = record_find(entry, "items");
        if (nested && nested->value && nested->value->kind == VALUE_ARRAY) {
            if (!qt_reshow_subject(root, nested->value, subject, slot,
                                   window_name, drawn, found)) {
                return 0;
            }
        }
    }
    return 1;
}

/* WHICH COLUMN A FIELD NAME IS, read from the declaration. A cell is addressed
 * by the name the AUTHOR gave the column rather than by its position, because
 * a position is the one thing about a table that changes when somebody
 * reorders the declaration -- and a silently shifted index reads a real value
 * from the wrong column. Returns -1 when the table declares no such field. */
static const char *qt_tree_depth_field(Value *tree);

/* WHICH COLUMN OF THE WIDGET A DECLARED FIELD IS, which is NOT its position in
 * the declaration -- a tree's depth column is declared and NOT DRAWN (§0.28),
 * so every field after it sits one column to the left of where the declaration
 * puts it.
 *
 * FOUND BY WRITING A FIXTURE THAT HAPPENED TO DECLARE THE DEPTH FIRST (§0.33).
 * §0.28's own fixture declares it LAST, where the drawn indices and the
 * declared ones agree by accident, so nothing could see it -- and the
 * consequence was not a wrong caption but a tree that read back as EMPTY:
 * `ui.cell(win, "files", 0, "name")` resolved to column 1 of a one-column
 * widget, `gb_qt_table_get` answered nothing, and the message said *"table
 * `files` has no row 0"* -- naming the one thing that was not wrong, over a
 * tree that had populated correctly. Two fields in the other order, no
 * diagnostic, and every other verb still right.
 *
 * -2 FOR A FIELD THAT IS DECLARED AND NOT DRAWN, so a caller can say which of
 * the two things is wrong: "there is no such column" is false about a field
 * the author can see in their own declaration. */
static int qt_table_column(Value *table, const char *field) {
    RecordField *cols = record_find(table, "items");
    if (!cols || !cols->value || cols->value->kind != VALUE_ARRAY ||
        !cols->value->as.array.store) {
        return -1;
    }
    /* NULL FOR A TABLE, which is why there is no widget-kind test here: only a
     * tree's column may carry `depth: true`, so one rule covers both. */
    const char *undrawn = qt_tree_depth_field(table);
    size_t n = cols->value->as.array.store->count;
    int at = 0;
    for (size_t i = 0; i < n; i++) {
        Value *col = &cols->value->as.array.store->items[i];
        if (col->kind != VALUE_RECORD) {
            continue;
        }
        const char *name = qt_record_text(col, "name");
        /* A NAMELESS COLUMN IS SKIPPED WITHOUT COUNTING, which is what
         * `qt_populate_tree` does -- and the two walks MUST agree, since this
         * whole defect was two walks disagreeing about which column is which.
         * Unreachable from a declaration (the grammar requires `field NAME`),
         * so it is here to keep the two in step rather than to handle a case.
         */
        if (!name) {
            continue;
        }
        if (undrawn && strcmp(name, undrawn) == 0) {
            if (strcmp(name, field) == 0) {
                return -2;
            }
            continue;
        }
        if (strcmp(name, field) == 0) {
            return at;
        }
        at++;
    }
    return -1;
}

/* THE TABLE A NAME REFERS TO, found in the declaration. The backend knows the
 * widget by name; what only the declaration holds is the COLUMN LIST, which is
 * what a cell's field name has to be resolved against. */
/* RECONCILE A NAMED CONTAINER'S CHILDREN AGAINST A RECORD (§0.27).
 *
 * KEPT BY NAME AND WORD. A child whose name and word are unchanged keeps its
 * widget -- and with it the text, the caret, the scroll position and the undo
 * stack, which is the whole reason the verb exists rather than a rebuild
 * being dressed up. A new child is BUILT through `qt_build_item`, the same
 * door `ui.open` uses, so a window cannot render one way at open and another
 * afterwards; that is the rule `qt_populate_table` and `qt_populate_form`
 * already follow one widget along.
 *
 * AN UNNAMED CHILD IS ALWAYS REBUILT, and that is a consequence rather than a
 * decision: there is nothing to match it by. A declaration cannot name a
 * `tab` at all -- its one slot is the caption (§0.8) -- so the callers that
 * need identity are the ones BUILDING a record, which may carry any field.
 *
 * ABSENT MEANS DELETED. Measured: a child dropped from a box layout and not
 * deleted stays parented and VISIBLE, floating at its old geometry, so
 * unhooking would leave the window showing what the record no longer says.
 */
/* THE PARTS A RECONCILE BUILT, BY NAME, so its handlers can be connected
 * (DOGFOOD 2026-10-19, reported from gBASIC Studio). The pointers borrow from
 * the items record, which outlives the reconcile. */
typedef struct {
    const char **names;
    size_t count;
    size_t cap;
} QtNameSet;

static int qt_names_add(QtNameSet *s, const char *name) {
    if (s->count == s->cap) {
        size_t cap = s->cap ? s->cap * 2 : 16;
        const char **grown = realloc(s->names, cap * sizeof(*grown));
        if (!grown) {
            return 0;
        }
        s->names = grown;
        s->cap = cap;
    }
    s->names[s->count++] = name;
    return 1;
}

static int qt_names_has(const QtNameSet *s, const char *name) {
    for (size_t i = 0; i < s->count; i++) {
        if (strcmp(s->names[i], name) == 0) {
            return 1;
        }
    }
    return 0;
}

static int qt_names_collect(QtNameSet *s, Value *entry) {
    const char *kind = qt_record_text(entry, "kind");
    if (kind && strcmp(kind, "handler") == 0) {
        return 1;
    }
    const char *name = qt_record_text(entry, "name");
    if (name && !qt_names_add(s, name)) {
        return 0;
    }
    RecordField *kids = record_find(entry, "items");
    if (kids && kids->value && kids->value->kind == VALUE_ARRAY &&
        kids->value->as.array.store) {
        for (size_t i = 0; i < kids->value->as.array.store->count; i++) {
            Value *k = &kids->value->as.array.store->items[i];
            if (k->kind == VALUE_RECORD && !qt_names_collect(s, k)) {
                return 0;
            }
        }
    }
    return 1;
}

/* A HANDLER IS CONNECTED EXACTLY WHEN THE WIDGET IT TARGETS WAS BUILT IN THIS
 * RECONCILE, wherever the handler record sits -- inside the new child, beside
 * it in the refresh items, or in the window's own declaration. That one rule
 * is what makes the pass safe to run on every refresh:
 *   - a BUILT widget is new and carries no connections, so nothing doubles;
 *   - a KEPT widget keeps exactly the connections it had, because Qt appends
 *     and reconnecting it would make one click fire twice;
 *   - a DROPPED widget's connections were deleted with it.
 * The one consequence to know: a handler ADDED to a kept widget's record does
 * nothing until that widget is rebuilt, since "kept" means untouched. `done`
 * holds the triples connected in this pass, because the same handler may
 * appear both in the window record and in the refresh items. */
static int qt_connect_built(void *root, Value *items, const QtNameSet *built,
                            QtNameSet *done) {
    char err[QT_ERRBUF];
    char message[512];
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(entry, "kind");
        if (kind && strcmp(kind, "handler") == 0) {
            const char *target = qt_record_text(entry, "target");
            const char *signal = qt_record_text(entry, "event");
            RecordField *hf = record_find(entry, "handler");
            if (!target || !qt_names_has(built, target)) {
                continue;
            }
            if (!signal || !hf || !hf->value ||
                hf->value->kind != VALUE_FUNCTION) {
                qt_raise("ui.refresh: this handler carries no function to call");
                return 0;
            }
            const char *fn = hf->value->as.function.name;
            int seen = 0;
            for (size_t d = 0; d + 2 < done->count; d += 3) {
                if (strcmp(done->names[d], target) == 0 &&
                    strcmp(done->names[d + 1], signal) == 0 &&
                    strcmp(done->names[d + 2], fn) == 0) {
                    seen = 1;
                    break;
                }
            }
            if (seen) {
                continue;
            }
            err[0] = '\0';
            if (!ui->connect(root, target, signal, fn, err, sizeof(err))) {
                snprintf(message, sizeof(message), "ui.refresh: %s",
                         err[0] ? err : "that handler could not be connected");
                qt_raise(message);
                return 0;
            }
            if (!qt_names_add(done, target) || !qt_names_add(done, signal) ||
                !qt_names_add(done, fn)) {
                qt_raise("ui.refresh ran out of memory");
                return 0;
            }
            continue;
        }
        RecordField *kids = record_find(entry, "items");
        if (kids && kids->value && kids->value->kind == VALUE_ARRAY) {
            if (!qt_connect_built(root, kids->value, built, done)) {
                return 0;
            }
        }
    }
    return 1;
}

static int qt_reconcile_children(void *root, void *container, Value *items,
                                 Value *window_items, int *placed) {
    char err[QT_ERRBUF];
    char message[512];
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    /* WHAT WAS THERE BEFORE, taken as NODES up front: the walk below both
     * builds and drops, so a list captured afterwards could not tell a child
     * that survived from one that was built to replace it. */
    int before = ui->child_count(container);
    void **kept = (void **)calloc((size_t)(before > 0 ? before : 1),
                                  sizeof(void *));
    void **was = (void **)calloc((size_t)(before > 0 ? before : 1),
                                 sizeof(void *));
    if (!kept || !was) {
        free(kept);
        free(was);
        qt_raise("ui.refresh ran out of memory");
        return 0;
    }
    for (int i = 0; i < before; i++) {
        was[i] = ui->child_at(container, i);
    }
    int nkept = 0;
    QtNameSet built = { NULL, 0, 0 };
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            free(kept);
            free(was);
            free(built.names);
            qt_raise("ui.refresh: every item must be a record");
            return 0;
        }
        const char *name = qt_record_text(entry, "name");
        const char *word = qt_record_text(entry, "word");
        void *child = name ? ui->child_named(container, name) : NULL;
        if (child && word && strcmp(ui->node_word(child), word) != 0) {
            /* THE SAME NAME FOR A DIFFERENT WORD IS NOT THE SAME CHILD, which
             * is why the word is part of the key: keeping a `field` where the
             * record now says `source` would leave the window showing a widget
             * the declaration no longer describes. */
            err[0] = '\0';
            if (!ui->child_drop(container, child, err, sizeof(err))) {
                free(kept);
                free(was);
                free(built.names);
                snprintf(message, sizeof(message), "ui.refresh: %s",
                         err[0] ? err : "that child could not be replaced");
                qt_raise(message);
                return 0;
            }
            /* AND IT MUST LEAVE THE "WAS THERE" LIST, or the prune pass below
             * drops the same child a SECOND time -- which the fixture caught
             * on its first run: the first drop succeeds and nulls the node's
             * widget, the second refuses because there is nothing to drop, and
             * the message blames the record. Same shape as §0.18's idempotence
             * guard, where a close reached `node_closed` twice. */
            for (int w = 0; w < before; w++) {
                if (was[w] == child) {
                    was[w] = NULL;
                }
            }
            child = NULL;
        }
        if (child) {
            kept[nkept++] = child;
            const char *cap = qt_record_text(entry, "label");
            err[0] = '\0';
            if (!ui->child_caption(container, child, cap ? cap : "", err,
                                     sizeof(err))) {
                free(kept);
                free(was);
                free(built.names);
                snprintf(message, sizeof(message), "ui.refresh: %s",
                         err[0] ? err : "that caption could not be set");
                qt_raise(message);
                return 0;
            }
        } else if (!qt_build_item(container, entry, root)) {
            free(kept);
            free(was);
            free(built.names);
            return 0;
        } else if (!qt_names_collect(&built, entry)) {
            free(kept);
            free(was);
            free(built.names);
            qt_raise("ui.refresh ran out of memory");
            return 0;
        }
    }
    /* DROPPED: anything that was there and is not in the record now. Done
     * AFTER the build pass, so a child that moved from one position to another
     * is never deleted and rebuilt on the way. */
    for (int i = 0; i < before; i++) {
        int survived = 0;
        for (int j = 0; j < nkept; j++) {
            if (was[i] == kept[j]) {
                survived = 1;
                break;
            }
        }
        if (survived || !was[i]) {
            continue;
        }
        err[0] = '\0';
        if (!ui->child_drop(container, was[i], err, sizeof(err))) {
            free(kept);
            free(was);
            free(built.names);
            snprintf(message, sizeof(message), "ui.refresh: %s",
                     err[0] ? err : "that child could not be removed");
            qt_raise(message);
            return 0;
        }
    }
    free(kept);
    free(was);
    /* AND THE ORDER IS THE RECORD'S, applied last because the set has to be
     * final before a position means anything. By NAME, since an unnamed child
     * was rebuilt and is already where the build put it. */
    int at = 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        const char *name = qt_record_text(entry, "name");
        void *child = name ? ui->child_named(container, name) : NULL;
        if (child) {
            err[0] = '\0';
            if (!ui->child_place(container, child, at, err, sizeof(err))) {
                snprintf(message, sizeof(message), "ui.refresh: %s",
                         err[0] ? err : "that child could not be placed");
                qt_raise(message);
                free(built.names);
                return 0;
            }
        }
        at++;
    }
    /* HANDLERS LAST, once every new name exists and the set is final: a
     * handler may name a part built after it in the record. */
    QtNameSet done = { NULL, 0, 0 };
    int connected = qt_connect_built(root, items, &built, &done) &&
                    (!window_items ||
                     qt_connect_built(root, window_items, &built, &done));
    free(done.names);
    free(built.names);
    if (!connected) {
        return 0;
    }
    if (placed) {
        *placed = (int)count;
    }
    return 1;
}

static Value *qt_find_table(Value *items, const char *name) {
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(entry, "kind");
        if (!kind || strcmp(kind, "container") != 0) {
            continue;
        }
        const char *word = qt_record_text(entry, "word");
        const char *has = qt_record_text(entry, "name");
        /* A `tree` ANSWERS HERE TOO (§0.28), because every caller of this is
         * asking "which declaration does this name refer to" and a tree's
         * columns are resolved exactly as a table's are. One finder rather
         * than two, so a cell read and a refresh cannot disagree about what a
         * name means. */
        if (word && has && strcmp(has, name) == 0 &&
            (strcmp(word, "table") == 0 || strcmp(word, "tree") == 0)) {
            return entry;
        }
        RecordField *nested = record_find(entry, "items");
        if (nested && nested->value && nested->value->kind == VALUE_ARRAY) {
            Value *found = qt_find_table(nested->value, name);
            if (found) {
                return found;
            }
        }
    }
    return NULL;
}

/* A TABLE FOLDS BACK DIFFERENTLY FROM A FORM (a list of rows, not one record),
 * and the walk that dispatches between them sits above both. */
static int qt_fold_table(void *root, Value *table, Value *out,
                         const char *window_name);

/* READ THE WIDGETS BACK INTO THE RECORD. Walks the same shape the bind pass
 * walks and for the same reason: only a form's DIRECT children bind, so only
 * they fold back, and the record's shape therefore does not depend on the
 * layout.
 *
 * WHAT DECIDES THE KIND, in order: a declared `type:` (the author said so), a
 * `check` (a box is boolean whatever the record held), then the CAPTURED
 * field's own kind, then text. Without that last chain `{ id: 42 }` comes back
 * as `{ id: "42" }` and every comparison against it changes answer. */
static int qt_fold_form(void *root, Value *form, Value *out,
                        const char *window_name) {
    char message[512];
    RecordField *entries = record_find(form, "items");
    if (!entries || !entries->value || entries->value->kind != VALUE_ARRAY) {
        return 1;
    }
    size_t count = entries->value->as.array.store
                       ? entries->value->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *part = &entries->value->as.array.store->items[i];
        if (part->kind != VALUE_RECORD) {
            continue;
        }
        const char *word = qt_record_text(part, "word");
        const char *name = qt_record_text(part, "name");
        if (!qt_bindable_word(word) || !name) {
            continue;
        }
        char *text = ui->read(root, name);
        if (!text) {
            continue;
        }
        RecordField *opts = record_find(part, "options");
        const char *declared = NULL;
        if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
            declared = qt_record_text(opts->value, "type");
        }
        if (strcmp(word, "calendar") == 0) {
            declared = "date";   /* a calendar holds a date, typed or not */
        }
        if (strcmp(word, "field") == 0 && opts && opts->value && opts->value->kind == VALUE_RECORD &&
            (record_find(opts->value, "step") || record_find(opts->value, "slider")) &&
            !(declared && currency_find_alpha(declared, NULL, NULL, NULL))) {
            declared = "number";   /* a field stepped or slid holds a number; money its currency */
        }
        RecordField *was = record_find(out, name);
        Value folded;
        if (text[0] == '\0' && was && was->value &&
            (was->value->kind == VALUE_NULL || was->value->kind == VALUE_UNKNOWN)) {
            /* shown empty for nothing, left empty: still nothing */
            free(text);
            continue;
        }
        if (strcmp(word, "check") == 0) {
            folded = value_bool(strcmp(text, "true") == 0);
        } else if (declared) {
            folded = qt_apply_type(declared, value_string(text));
        } else if (was && was->value && was->value->kind == VALUE_NUMBER) {
            folded = qt_apply_type("number", value_string(text));
        } else {
            folded = value_string(text);
        }
        free(text);
        /* A `type:` OR A NUMERIC FIELD CAN REFUSE WHAT WAS TYPED -- "abc" is
         * not money -- and the modifier's own sentence is the CAUSE, so it
         * propagates untouched: PLAT-ERR's first-raise-wins rule exists
         * because replacing a cause with a symptom is how a diagnostic comes
         * to name the one thing that is not at fault.
         *
         * WHAT IS MISSING IS STATED RATHER THAN GUESSED AT: the message does
         * not name the PART, so with several `type:` fields in one form the
         * author is told `money text is not a number` and must work out which.
         * Naming it means ADDING CONTEXT to a raise already in flight, which
         * no module here does and which touches `raise_in_flight` -- and
         * getting that wrong makes an error VANISH, the one failure the whole
         * error model is built to prevent. So it waits for a helper of its own
         * with its own tier, rather than being improvised here. */
        if (error_action_pending()) {
            value_free(folded);
            return 0;
        }
        if (folded.kind == VALUE_NULL) {
            snprintf(message, sizeof(message),
                     "window `%s`: `%s` does not hold a %s", window_name, name,
                     declared ? declared : "number");
            qt_raise(message);
            value_free(folded);
            return 0;
        }
        record_set(out, name, folded);
    }
    return 1;
}

static int qt_fold_items(void *root, Value *items, const char *subject,
                         Value *out, const char *window_name) {
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(entry, "kind");
        if (!kind || strcmp(kind, "container") != 0) {
            continue;
        }
        const char *has = qt_record_text(entry, "subject");
        if (has) {
            if (strcmp(has, subject) == 0) {
                const char *word = qt_record_text(entry, "word");
                /* A TREE IS NEVER FOLDED BACK. It is `to show` only, so there
                 * is nothing a person can have changed -- and handing it to
                 * the FORM fold (which is what the old two-way choice did for
                 * any word that was not `table`) would walk a tree's columns
                 * as if they were a form's parts and write nonsense into the
                 * caller's record. */
                if (word && strcmp(word, "tree") == 0) {
                    continue;
                }
                /* NOR IS A `to show` CONTAINER: it takes no typing, so its
                 * widgets hold the capture, and folding them after an edited
                 * one on the same subject put the capture back over the
                 * edits (a `to show` table beside a `to edit` table). */
                const char *dir = qt_record_text(entry, "direction");
                if (dir && strcmp(dir, "show") == 0) {
                    continue;
                }
                int ok = (word && strcmp(word, "table") == 0)
                             ? qt_fold_table(root, entry, out, window_name)
                             : qt_fold_form(root, entry, out, window_name);
                if (!ok) {
                    return 0;
                }
            }
            continue;
        }
        RecordField *nested = record_find(entry, "items");
        if (nested && nested->value && nested->value->kind == VALUE_ARRAY) {
            if (!qt_fold_items(root, nested->value, subject, out,
                               window_name)) {
                return 0;
            }
        }
    }
    return 1;
}

/* A TABLE'S SUBJECT IS A LIST, which is the one structural difference from a
 * form: a form shows ONE record and a table shows MANY, so the capture is an
 * array and each `field` is a COLUMN read from every element rather than a
 * widget read once.
 *
 * AN ELEMENT THAT IS NOT A RECORD IS REFUSED AND NAMED, matching what a
 * projection does for the same mistake (`rows.amount` over a list someone
 * built from numbers says which element broke it) -- a table of numbers would
 * otherwise render as a grid of blanks, which looks like no data. */
/* FILL A TABLE'S ROWS FROM ITS SUBJECT. Extracted from `qt_bind_table` so
 * that OPENING a window and REFRESHING a table go through one piece of code:
 * a second copy is a second thing that can disagree, and a disagreement here
 * means a table that renders one way at open and another way afterwards. The
 * rule `would`/`execute` share in `automation`, and the one
 * `webserver_loop_iterate` follows for its two callers.
 *
 * THE HEADINGS ARE NOT HERE, deliberately: a column's caption is set when the
 * widget is constructed and cannot change while the window is open, the
 * declaration being the only thing that names it. Only the ROWS follow the
 * list. */
/* THE DEPTH COLUMN OF A TREE: declared `field depth( depth: true )` and NOT
 * drawn. Read from the declaration by both the build and the populate rather
 * than passed between them, so the two cannot disagree about which column is
 * which -- the rule `qt_populate_form` follows in reading the direction from
 * the form. */
static const char *qt_tree_depth_field(Value *tree) {
    RecordField *cols = record_find(tree, "items");
    if (!cols || !cols->value || cols->value->kind != VALUE_ARRAY) {
        return NULL;
    }
    size_t n = cols->value->as.array.store
                   ? cols->value->as.array.store->count : 0;
    for (size_t i = 0; i < n; i++) {
        Value *col = &cols->value->as.array.store->items[i];
        if (col->kind != VALUE_RECORD) {
            continue;
        }
        RecordField *opts = record_find(col, "options");
        if (!opts || !opts->value || opts->value->kind != VALUE_RECORD) {
            continue;
        }
        RecordField *d = record_find(opts->value, "depth");
        if (d && d->value && d->value->kind == VALUE_BOOL &&
            d->value->as.boolean) {
            return qt_record_text(col, "name");
        }
    }
    return NULL;
}

/* SHOW A TREE'S ROWS AS THEY ARE NOW. One door for the open and the refresh,
 * which is §0.11's rule: a widget that renders one way at open and another
 * afterwards is the defect that extraction exists to prevent. */
static int qt_populate_tree(void *root, Value *tree, Value *slot,
                            const char *window_name) {
    char message[512];
    const char *name = qt_record_text(tree, "name");
    const char *subject = qt_record_text(tree, "subject");
    if (!name || !subject) {
        return 1;
    }
    RecordField *cols = record_find(tree, "items");
    if (!cols || !cols->value || cols->value->kind != VALUE_ARRAY) {
        return 1;
    }
    const char *depth_field = qt_tree_depth_field(tree);
    size_t ncols = cols->value->as.array.store
                       ? cols->value->as.array.store->count : 0;
    size_t nrows = slot->as.array.store ? slot->as.array.store->count : 0;
    if (!ui->tree_clear(root, name)) {
        snprintf(message, sizeof(message),
                 "window `%s`: `%s` is not a tree", window_name, name);
        qt_raise(message);
        return 0;
    }
    for (size_t r = 0; r < nrows; r++) {
        Value *row = &slot->as.array.store->items[r];
        if (row->kind != VALUE_RECORD) {
            snprintf(message, sizeof(message),
                     "window `%s`: `%s` shows records, and element %zu of `%s` "
                     "is %s", window_name, name, r, subject,
                     value_kind_name(row->kind));
            qt_raise(message);
            return 0;
        }
        int depth = 0;
        if (depth_field) {
            RecordField *d = record_find(row, depth_field);
            if (d && d->value && d->value->kind == VALUE_NUMBER) {
                depth = (int)d->value->as.num.value;
            }
        }
        /* THE CELLS ARE BUILT BEFORE THE ROW IS ADDED, because a row is one
         * call: the backend attaches it under the last row one level
         * shallower, so a half-filled row would be in the tree already and
         * the next row's parent search would find it. */
        const char **cells = (const char **)calloc(ncols ? ncols : 1,
                                                   sizeof(char *));
        Value *texts = (Value *)calloc(ncols ? ncols : 1, sizeof(Value));
        if (!cells || !texts) {
            free((void *)cells);
            free(texts);
            qt_raise("qt: a tree row ran out of memory");
            return 0;
        }
        int at = 0;
        for (size_t c = 0; c < ncols; c++) {
            Value *col = &cols->value->as.array.store->items[c];
            if (col->kind != VALUE_RECORD) {
                continue;
            }
            const char *field = qt_record_text(col, "name");
            if (!field) {
                continue;
            }
            if (depth_field && strcmp(field, depth_field) == 0) {
                continue;       /* declared, not drawn */
            }
            RecordField *has = record_find(row, field);
            texts[at] = value_null();
            if (has && has->value) {
                /* THROUGH THE ONE RENDERER (PLAT-RENDER); the copy is not
                 * freed here because `builtin_string_value` consumes it. */
                texts[at] = builtin_string_value(value_copy(*has->value));
            }
            cells[at] = texts[at].kind == VALUE_STRING ? texts[at].as.string
                                                       : "";
            at++;
        }
        int ok = ui->tree_add(root, name, depth, cells, at);
        for (int i = 0; i < at; i++) {
            value_free(texts[i]);
        }
        free((void *)cells);
        free(texts);
        if (!ok) {
            snprintf(message, sizeof(message),
                     "window `%s`: `%s` could not show row %zu", window_name,
                     name, r);
            qt_raise(message);
            return 0;
        }
    }
    return 1;
}

static int qt_populate_table(void *root, Value *table, Value *slot,
                             const char *window_name) {
    char err[QT_ERRBUF];
    char message[512];
    const char *name = qt_record_text(table, "name");
    const char *subject = qt_record_text(table, "subject");
    if (!name || !subject) {
        return 1;
    }
    RecordField *cols = record_find(table, "items");
    if (!cols || !cols->value || cols->value->kind != VALUE_ARRAY) {
        return 1;
    }
    size_t ncols = cols->value->as.array.store
                       ? cols->value->as.array.store->count : 0;
    size_t nrows = slot->as.array.store ? slot->as.array.store->count : 0;
    err[0] = '\0';
    if (!ui->table_size(root, name, (int)nrows, err, sizeof(err))) {
        snprintf(message, sizeof(message), "window `%s`: %s", window_name,
                 err[0] ? err : "that table could not be sized");
        qt_raise(message);
        return 0;
    }
    for (size_t r = 0; r < nrows; r++) {
        Value *row = &slot->as.array.store->items[r];
        if (row->kind != VALUE_RECORD) {
            snprintf(message, sizeof(message),
                     "window `%s`: `%s` shows records, and element %zu of `%s` "
                     "is %s", window_name, name, r, subject,
                     value_kind_name(row->kind));
            qt_raise(message);
            return 0;
        }
        for (size_t c = 0; c < ncols; c++) {
            Value *col = &cols->value->as.array.store->items[c];
            if (col->kind != VALUE_RECORD) {
                continue;
            }
            const char *field = qt_record_text(col, "name");
            if (!field) {
                continue;
            }
            RecordField *has = record_find(row, field);
            /* A BOOLEAN IS A CHECK BOX in its cell (§3 #7: a checklist) */
            if (has && has->value && has->value->kind == VALUE_BOOL) {
                err[0] = '\0';
                if (!ui->table_put(root, name, (int)r, (int)c, NULL, has->value->as.boolean ? 1 : 0,
                                   0, err, sizeof(err))) {
                    snprintf(message, sizeof(message),
                             "window `%s`: `%s` could not show row %zu -- %s",
                             window_name, name, r, err[0] ? err : "that cell was refused");
                    qt_raise(message);
                    return 0;
                }
                continue;
            }
            const char *shown = "";
            Value text = value_null();
            if (has && has->value) {
                /* THROUGH THE ONE RENDERER (PLAT-RENDER), and the copy is not
                 * freed here because `builtin_string_value` consumes it. */
                text = builtin_string_value(value_copy(*has->value));
                if (text.kind == VALUE_STRING) {
                    shown = text.as.string;
                }
            }
            err[0] = '\0';
            int ok = ui->table_set(root, name, (int)r, (int)c, shown, err,
                                     sizeof(err));
            value_free(text);
            if (!ok) {
                snprintf(message, sizeof(message),
                         "window `%s`: `%s` could not show row %zu -- %s",
                         window_name, name, r,
                         err[0] ? err : "that cell was refused");
                qt_raise(message);
                return 0;
            }
        }
    }
    return 1;
}

static int qt_bind_table(void *root, Value *table, const char *window_name) {
    char err[QT_ERRBUF];
    char message[512];
    const char *name = qt_record_text(table, "name");
    const char *subject = qt_record_text(table, "subject");
    const char *direction = qt_record_text(table, "direction");
    if (!name || !subject || !direction) {
        return 1;
    }
    /* AN ASKING TABLE HAS NOTHING TO BIND. Its subject is a FUNCTION NAME, not
     * a variable holding rows -- the rows are wherever the program keeps them
     * and this side never sees them -- so the lookup below would refuse a
     * perfectly good declaration for naming something that is not in the
     * frame. The function is resolved per cell instead, and a missing one is
     * refused THERE, where the name is actually needed. */
    if (strcmp(direction, "ask") == 0) {
        return 1;
    }
    Value *slot = qt_subject_slot(subject);
    if (!slot) {
        snprintf(message, sizeof(message),
                 "window `%s`: `table %s to %s %s` found no `%s` -- ui.open "
                 "reads the subject from the frame that calls it",
                 window_name, name, direction, subject, subject);
        qt_raise(message);
        return 0;
    }
    if (slot->kind != VALUE_ARRAY) {
        snprintf(message, sizeof(message),
                 "window `%s`: `table %s to %s %s` needs a list of records, and "
                 "`%s` holds %s", window_name, name, direction, subject,
                 subject, value_kind_name(slot->kind));
        qt_raise(message);
        return 0;
    }
    QtOpenWindow *entry = qt_window_entry(window_name);
    int already = 0;
    for (size_t i = 0; entry && i < entry->binding_count; i++) {
        if (strcmp(entry->bindings[i].subject, subject) == 0) {
            already = 1;
            /* ONE CONTAINER EDITING IT MAKES IT EDITED, whichever was
             * declared first: a `to show` table beside a `to edit` one on
             * the same list left `ui.subject` unfolded when it came first */
            if (strcmp(direction, "edit") == 0 &&
                strcmp(entry->bindings[i].direction, "edit") != 0) {
                free(entry->bindings[i].direction);
                entry->bindings[i].direction = copy_string("edit");
            }
            break;
        }
    }
    if (entry && !already) {
        QtBinding *grown = realloc(entry->bindings,
                                   sizeof(*entry->bindings) *
                                       (entry->binding_count + 1));
        if (!grown) {
            abort();
        }
        entry->bindings = grown;
        entry->bindings[entry->binding_count].subject = copy_string(subject);
        entry->bindings[entry->binding_count].direction = copy_string(direction);
        entry->bindings[entry->binding_count].record = value_copy(*slot);
        entry->binding_count++;
    }
    if (strcmp(direction, "show") == 0) {
        err[0] = '\0';
        if (!ui->set_display_only(root, name, 1, err, sizeof(err))) {
            snprintf(message, sizeof(message), "window `%s`: %s", window_name,
                     err[0] ? err : "that table could not be made display only");
            qt_raise(message);
            return 0;
        }
    }
    return qt_populate_table(root, table, slot, window_name);
}

/* BIND A TREE: find its subject in the calling frame and draw it. Smaller than
 * a table's bind and deliberately so -- a tree is `to show` ONLY (§0.28), so
 * there is no editability to set and nothing to fold back, and the rows are not
 * remembered for a later read. What it shares with a table is the refusal: a
 * subject that is not in the frame, or is not a list, is named rather than
 * silently drawing nothing. */
static int qt_bind_tree(void *root, Value *tree, const char *window_name) {
    char message[512];
    const char *name = qt_record_text(tree, "name");
    const char *subject = qt_record_text(tree, "subject");
    if (!name || !subject) {
        return 1;
    }
    Value *slot = qt_subject_slot(subject);
    if (!slot) {
        snprintf(message, sizeof(message),
                 "window `%s`: `tree %s to show %s` found no `%s` -- ui.open "
                 "reads the subject from the frame that calls it",
                 window_name, name, subject, subject);
        qt_raise(message);
        return 0;
    }
    if (slot->kind != VALUE_ARRAY) {
        snprintf(message, sizeof(message),
                 "window `%s`: `tree %s to show %s` needs a list of records, "
                 "and `%s` holds %s", window_name, name, subject, subject,
                 value_kind_name(slot->kind));
        qt_raise(message);
        return 0;
    }
    return qt_populate_tree(root, tree, slot, window_name);
}

/* ONE CELL AS A VALUE, by the fold's kind rule: `type:` where the column
 * declares one, the CAPTURED row's field otherwise (a number a number, a
 * boolean a boolean -- a check cell answers "true" or "false"), text last.
 * Shared by the fold and `ui.cell`, so a cell read one way reads the same the
 * other (scifi-writer's checklist, 2026-11-28: a tick read back as the text
 * "false"). `nothing` when a declared type refuses the text. */
static Value qt_cell_value(Value *col, Value *captured_row, const char *field,
                           const char *cell, const char **declared_out) {
    RecordField *opts = col ? record_find(col, "options") : NULL;
    const char *declared = NULL;
    if (opts && opts->value && opts->value->kind == VALUE_RECORD) {
        declared = qt_record_text(opts->value, "type");
    }
    RecordField *was = (captured_row && captured_row->kind == VALUE_RECORD && field)
                           ? record_find(captured_row, field) : NULL;
    if (declared_out) {
        *declared_out = declared ? declared
                      : (was && was->value && was->value->kind == VALUE_NUMBER) ? "number" : NULL;
    }
    if (declared) {
        return qt_apply_type(declared, value_string(cell));
    }
    if (was && was->value && was->value->kind == VALUE_NUMBER) {
        return qt_apply_type("number", value_string(cell));
    }
    if (was && was->value && was->value->kind == VALUE_BOOL) {
        return value_bool(strcmp(cell, "true") == 0);
    }
    return value_string(cell);
}

static int text_reads_as_number(Value text);

/* THE CAPTURED ROW AND THE COLUMN'S DECLARATION a cell of `table` is read
 * by: the window's capture of the table's subject (none for an asking
 * table, whose cells are text). */
static void qt_cell_basis(const char *wname, Value *table, long row, const char *column,
                          Value **captured, Value **colrec) {
    *captured = NULL;
    *colrec = NULL;
    const char *subj = qt_record_text(table, "subject");
    const char *tdir = qt_record_text(table, "direction");
    QtOpenWindow *went = wname ? qt_window_entry(wname) : NULL;
    for (size_t i = 0; went && subj && !(tdir && strcmp(tdir, "ask") == 0) &&
                       i < went->binding_count; i++) {
        if (strcmp(went->bindings[i].subject, subj) == 0) {
            Value *rec = &went->bindings[i].record;
            if (rec->kind == VALUE_ARRAY && rec->as.array.store && row >= 0 &&
                (size_t)row < rec->as.array.store->count) {
                *captured = &rec->as.array.store->items[row];
            }
            break;
        }
    }
    RecordField *tcols = record_find(table, "items");
    for (size_t i = 0; tcols && tcols->value && tcols->value->kind == VALUE_ARRAY &&
                       tcols->value->as.array.store &&
                       i < tcols->value->as.array.store->count; i++) {
        Value *c = &tcols->value->as.array.store->items[i];
        const char *cn = c->kind == VALUE_RECORD ? qt_record_text(c, "name") : NULL;
        if (cn && strcmp(cn, column) == 0) {
            *colrec = c;
            break;
        }
    }
}

/* READ A TABLE BACK. Each row becomes a record carrying the column names, and
 * the kind rule is the form's exactly: `type:` where declared, the ORIGINAL
 * element's field otherwise, text last. A row the person added is not
 * possible yet -- the view has no way to grow -- so the fold writes over the
 * capture row for row. */
static int qt_fold_table(void *root, Value *table, Value *out,
                         const char *window_name) {
    char message[512];
    const char *name = qt_record_text(table, "name");
    RecordField *cols = record_find(table, "items");
    if (!name || !cols || !cols->value || cols->value->kind != VALUE_ARRAY) {
        return 1;
    }
    size_t ncols = cols->value->as.array.store
                       ? cols->value->as.array.store->count : 0;
    int rows = ui->table_rows(root, name);
    if (rows < 0) {
        return 1;
    }
    size_t have = (out->kind == VALUE_ARRAY && out->as.array.store)
                      ? out->as.array.store->count : 0;
    for (int r = 0; r < rows && (size_t)r < have; r++) {
        Value *row = &out->as.array.store->items[r];
        if (row->kind != VALUE_RECORD) {
            continue;
        }
        for (size_t c = 0; c < ncols; c++) {
            Value *col = &cols->value->as.array.store->items[c];
            if (col->kind != VALUE_RECORD) {
                continue;
            }
            const char *field = qt_record_text(col, "name");
            if (!field) {
                continue;
            }
            char *cell = ui->table_get(root, name, r, (int)c);
            if (!cell) {
                continue;
            }
            const char *declared = NULL;
            Value folded = qt_cell_value(col, row, field, cell, &declared);
            free(cell);
            if (error_action_pending()) {
                value_free(folded);
                return 0;
            }
            if (folded.kind == VALUE_NULL) {
                snprintf(message, sizeof(message),
                         "window `%s`: row %d of `%s` does not hold a %s",
                         window_name, r, name, declared ? declared : "number");
                qt_raise(message);
                value_free(folded);
                return 0;
            }
            record_set(row, field, folded);
        }
    }
    return 1;
}

static int qt_bind_items(void *root, Value *items, const char *window_name) {
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(entry, "kind");
        if (!kind || strcmp(kind, "container") != 0) {
            continue;
        }
        const char *word = qt_record_text(entry, "word");
        if (qt_record_text(entry, "subject")) {
            int ok;
            if (word && strcmp(word, "tree") == 0) {
                ok = qt_bind_tree(root, entry, window_name);
            } else if (word && strcmp(word, "table") == 0) {
                ok = qt_bind_table(root, entry, window_name);
            } else {
                ok = qt_bind_form(root, entry, window_name);
            }
            if (!ok) {
                return 0;
            }
            continue;
        }
        RecordField *entries = record_find(entry, "items");
        if (entries && entries->value && entries->value->kind == VALUE_ARRAY) {
            if (!qt_bind_items(root, entries->value, window_name)) {
                return 0;
            }
        }
    }
    return 1;
}

/* HANDLERS IN A SECOND PASS, because `on save.clicked` may be written above
 * the `save` it names -- the declaration is a declaration, so source order is
 * not build order. The load-time pass already refused a target that does not
 * exist anywhere in the window (§0.2), so a failure here means the record and
 * the build disagree rather than that the author made a mistake. */
static int qt_connect_items(void *root, Value *items) {
    char err[QT_ERRBUF];
    char message[512];
    size_t count = items->as.array.store ? items->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *entry = &items->as.array.store->items[i];
        if (entry->kind != VALUE_RECORD) {
            continue;
        }
        const char *kind = qt_record_text(entry, "kind");
        if (kind && strcmp(kind, "handler") == 0) {
            const char *target = qt_record_text(entry, "target");
            const char *signal = qt_record_text(entry, "event");
            RecordField *hf = record_find(entry, "handler");
            if (!target || !signal || !hf || !hf->value || hf->value->kind != VALUE_FUNCTION) {
                qt_raise("window: this handler carries no function to call");
                return 0;
            }
            err[0] = '\0';
            if (!ui->connect(root, target, signal,
                               hf->value->as.function.name, err, sizeof(err))) {
                snprintf(message, sizeof(message), "window: %s",
                         err[0] ? err : "that handler could not be connected");
                qt_raise(message);
                return 0;
            }
            continue;
        }
        RecordField *entries = record_find(entry, "items");
        if (entries && entries->value && entries->value->kind == VALUE_ARRAY) {
            if (!qt_connect_items(root, entries->value)) {
                return 0;
            }
        }
    }
    return 1;
}


/* TEARDOWN, which is a requirement rather than tidiness. run_repl.sh's note
 * says why in as many words: the session teardown is EXTRACTED so a module
 * cannot be forgotten, and a forgotten one does not leak -- it leaves
 * something BOUND after the session ended. Here that something is a live
 * QApplication and an open window, which would outlive the program that asked
 * for it and meet the next `ui.open` in the same process as a second
 * QApplication, which Qt does not allow. Called from runtime_teardown beside
 * http_shutdown and timer_shutdown. */
static void qt_shutdown(void) {
    for (size_t i = 0; i < qt_window_count; i++) {
        free(qt_windows[i].name);
        for (size_t b = 0; b < qt_windows[i].binding_count; b++) {
            free(qt_windows[i].bindings[b].subject);
            free(qt_windows[i].bindings[b].direction);
            value_free(qt_windows[i].bindings[b].record);
        }
        free(qt_windows[i].bindings);
    }
    free(qt_windows);
    qt_windows = NULL;
    qt_window_count = 0;
    if (qt_begun) {
        ui->end();
        qt_begun = 0;
    }
    qt_callbacks_set = 0;
}


static int qt_window_record(Value *v, const char *verb) {
    char message[256];
    if (v->kind != VALUE_RECORD) {
        snprintf(message, sizeof(message),
                 "ui.%s expects a window declaration", verb);
        qt_raise(message);
        return 0;
    }
    const char *kind = qt_record_text(v, "kind");
    if (!kind || strcmp(kind, "window") != 0) {
        snprintf(message, sizeof(message),
                 "ui.%s expects a window declaration", verb);
        qt_raise(message);
        return 0;
    }
    return 1;
}


/* `ui.check` ANSWERS ON A BUILD WITH NO QT, like `can_display` and for a
 * stronger reason: it is a check on a DECLARATION, and the whole declarative
 * surface was built to be provable with no display and no toolkit. A program
 * that builds a window on a headless machine and validates it before shipping
 * it is doing exactly what this is for. */
/* A WINDOW'S `needs:` (docs/tui_design.md §8.1, Q5): a list of group
 * names, each a group. With `against` set, each must also be the chosen
 * backend's, or the window is refused before anything is built, naming the
 * group and the backends this build has that have it. 1, or 0 and `out`. */
static int ui_needs_check(Value *win, int against, char *out, size_t cap) {
    RecordField *of = record_find(win, "options");
    RecordField *nf = of && of->value && of->value->kind == VALUE_RECORD
                          ? record_find(of->value, "needs") : NULL;
    const char *wname = qt_record_text(win, "name");
    if (!nf || !nf->value || nf->value->kind == VALUE_NULL) {
        return 1;
    }
    Value *v = nf->value;
    if (v->kind != VALUE_ARRAY) {
        snprintf(out, cap, "window `%s`: `needs:` is a list of capability groups, "
                 "as [\"docking\"]", wname ? wname : "");
        return 0;
    }
    size_t count = v->as.array.store ? v->as.array.store->count : 0;
    for (size_t i = 0; i < count; i++) {
        Value *g = &v->as.array.store->items[i];
        if (g->kind != VALUE_STRING || !ui_group_known(g->as.string)) {
            const char *nearest = g->kind == VALUE_STRING ? gb_nearest_word(g->as.string, ui_groups) : NULL;
            snprintf(out, cap, "window `%s`: `needs:` names `%.40s`, which is not a capability "
                     "group%s%s%s (they are highlighting, docking, stylesheet, figures, "
                     "file_dialogs, notebook, icons and windows)", wname ? wname : "",
                     g->kind == VALUE_STRING ? g->as.string : "?", nearest ? " -- did you mean `" : "",
                     nearest ? nearest : "", nearest ? "`?" : "");
            return 0;
        }
        if (against && !ui_has(g->as.string)) {
            char have[128] = "";
            for (size_t b = 0; ui_backends[b]; b++) {
                if (ui_word_in(ui_backends[b]->groups, g->as.string)) {
                    size_t used = strlen(have);
                    snprintf(have + used, sizeof(have) - used, "%s%s", used ? ", " : "",
                             ui_backends[b]->name);
                }
            }
            snprintf(out, cap, "window `%s` needs `%s`, which the %s backend does not have%s%s%s",
                     wname ? wname : "", g->as.string, ui ? ui->name : "",
                     *have ? " -- this build's " : "", have, *have ? " has it" : "");
            return 0;
        }
    }
    return 1;
}

/* AN ICON WITH NOTHING BESIDE IT (docs/tui_design.md §8.1, Q4): a part
 * carrying `icon:` and neither a label nor a text. Where icons are not drawn
 * (the terminal) it would show only its name, so `ui.check` says so as a
 * warning, 2124: the window still opens everywhere. */
static void ui_icon_label_walk(Value *items, const char *window) {
    if (!items || items->kind != VALUE_ARRAY || !items->as.array.store) {
        return;
    }
    for (size_t i = 0; i < items->as.array.store->count; i++) {
        Value *it = &items->as.array.store->items[i];
        if (it->kind != VALUE_RECORD) {
            continue;
        }
        RecordField *of = record_find(it, "options");
        Value *opts = of && of->value && of->value->kind == VALUE_RECORD ? of->value : NULL;
        const char *icon = opts ? qt_record_text(opts, "icon") : NULL;
        const char *label = qt_record_text(it, "label");
        const char *olabel = opts ? qt_record_text(opts, "label") : NULL;
        const char *text = opts ? qt_record_text(opts, "text") : NULL;
        if (icon && *icon && !(label && *label) && !(olabel && *olabel) && !(text && *text)) {
            const char *name = qt_record_text(it, "name");
            warn_fmt(2124, "icon", "window `%s`: `%s` has an icon and no label, so where icons "
                     "are not drawn (the terminal) it shows only its name -- give it a label",
                     window ? window : "", name ? name : qt_record_text(it, "word"));
        }
        RecordField *sub = record_find(it, "items");
        if (sub) {
            ui_icon_label_walk(sub->value, window);
        }
    }
}

static Value qt_check_verb(AstExpr *expr, size_t argc) {
    char message[512];
    if (argc != 1) {
        qt_raise("ui.check expects one window record");
        return value_null();
    }
    Value win = eval_expr(expr->as.call.args.items[0]);
    if (error_action_pending()) {
        value_free(win);
        return value_null();
    }
    if (win.kind != VALUE_RECORD) {
        qt_raise("ui.check expects one window record");
        value_free(win);
        return value_null();
    }
    const char *kind = qt_record_text(&win, "kind");
    if (!kind || strcmp(kind, "window") != 0) {
        qt_raise("ui.check expects a window record -- one carrying "
                 "`kind: \"window\"`, which is what a `window` block binds");
        value_free(win);
        return value_null();
    }
    static const char *head[] = {"kind", "name", "options", "items",
                                 "subject", "direction", NULL};
    for (size_t i = 0; i < win.as.record.count; i++) {
        const char *fname = win.as.record.fields[i].name;
        int known = 0;
        for (size_t j = 0; head[j]; j++) {
            if (strcmp(head[j], fname) == 0) { known = 1; break; }
        }
        if (!known) {
            snprintf(message, sizeof(message),
                     "window: a window carries no '%s' (the fields are kind, "
                     "name, options, items, subject and direction)", fname);
            qt_raise(message);
            value_free(win);
            return value_null();
        }
    }
    message[0] = '\0';
    if (!ui_needs_check(&win, 0, message, sizeof(message))) {
        qt_raise(message);
        value_free(win);
        return value_null();
    }
    int problems = qt_check_window_record(&win, message, sizeof(message));
    if (problems == 0) {
        RecordField *wi = record_find(&win, "items");
        ui_icon_label_walk(wi ? wi->value : NULL, qt_record_text(&win, "name"));
    }
    value_free(win);
    if (problems > 0) {
        char full[640];
        if (problems == 1) {
            snprintf(full, sizeof(full), "%s", message);
        } else {
            /* THE COUNT TRAVELS WITH THE SENTENCE, because a raise carries
             * one problem and a reader who fixes it should not have to
             * discover the rest one run at a time. */
            snprintf(full, sizeof(full), "%s -- and %d more", message,
                     problems - 1);
        }
        qt_raise(full);
        return value_null();
    }
    return value_bool(1);
}


/* OPEN A WINDOW -- THE WHOLE PATH, ONE COPY. `ui.open` and `ui.open_modal`
 * differ in exactly two things: whether the root is a QDialog (so `exec()`
 * exists) and what happens after it is built. Everything else -- the record
 * check, the already-open refusal, the display refusal, starting Qt, the
 * syntax paths, the options, the build, the connect, the bind -- is the same,
 * and TWO COPIES OF IT WOULD DRIFT, which is this tree's recorded failure
 * shape (`would`/`execute` in `automation`, one checker two adapters in
 * §0.9). So a modal window IS the same window by construction rather than by
 * assertion.
 *
 * Answers 1 and sets `*root_out` on success; 0 with the raise already made. */
static int qt_open_declared(AstExpr *expr, size_t argc, const char *verb,
                            int modal, void **root_out) {
    char message[512];
    char err[QT_ERRBUF];
    *root_out = NULL;
    if (argc != 1) {
        snprintf(message, sizeof(message),
                 "ui.%s expects one window declaration", verb);
        qt_raise(message);
        return 0;
    }
    Value win = eval_expr(expr->as.call.args.items[0]);
    if (error_action_pending()) {
        value_free(win);
        return 0;
    }
    if (!qt_window_record(&win, verb)) {
        value_free(win);
        return 0;
    }
    /* THE SAME RULES, WHETHER OR NOT ANYBODY CALLED `ui.check`. A
     * declaration met them at LOAD time; a built record meets them here,
     * because a validator nobody is obliged to call is necessary and not
     * sufficient -- `rules.validate` refused a malformed stack all along
     * and `rules.evaluate` still answered `ok: true` for a string, since
     * nothing obliged a caller to validate first. A declared window has
     * already passed, so this costs one walk over a small record and
     * changes nothing it says. */
    message[0] = '\0';
    if (qt_check_window_record(&win, message, sizeof(message)) > 0) {
        qt_raise(message);
        value_free(win);
        return 0;
    }
    const char *name = qt_record_text(&win, "name");
    if (name && qt_window_find(name)) {
        snprintf(message, sizeof(message),
                 "window `%s` is already open", name);
        qt_raise(message);
        value_free(win);
        return 0;
    }
    /* WHAT THIS WINDOW NEEDS OF THE BACKEND, refused before anything is
     * constructed: a second window open at once, then any part, option or
     * event of a group the backend lacks.
     *
     * A MODAL WINDOW IS NOT A SECOND WINDOW: it is a dialog over its owner,
     * which the terminal draws as a box on the one screen it has
     * (docs/tui_design.md §3.2), so `open_modal` needs no `windows`. Ruled
     * so with the terminal backend, 2026-11-20; ui_design.md §8 step 5 had
     * counted it while Qt was the only backend. */
    if (!modal && qt_window_count > 0 && !ui_has("windows")) {
        char what[192];
        snprintf(what, sizeof(what), "ui.%s of `%s` while `%s` is open",
                 verb, name ? name : "", qt_windows[0].name);
        /* not opened: said, and ui.open answers false */
        ui_group_unavailable(what, "windows");
        value_free(win);
        return -1;
    }
    {
        RecordField *wi = record_find(&win, "items");
        message[0] = '\0';
        if (wi) {
            ui_group_walk(wi->value, name ? name : "", message, sizeof(message));
            ui_group_said(name, message);
        }
        if (!ui_needs_check(&win, 1, message, sizeof(message))) {
            qt_raise(message);
            value_free(win);
            return 0;
        }
    }
    /* THE REFUSAL, BEFORE ANYTHING IS CONSTRUCTED (§0.3). With no display
     * Qt calls `qFatal`, which aborts uncatchably and takes
     * block-buffered stdout with it, so a program printing its progress
     * prints nothing and the failure reads as line 1. The sentence names
     * what is MISSING -- a display -- rather than reporting a Qt plugin
     * failure, which names the one thing the author cannot fix. */
    if (!ui->can_display()) {
        snprintf(message, sizeof(message),
                 "no display is available, so window `%s` cannot be "
                 "opened. Set QT_QPA_PLATFORM=offscreen to render without "
                 "one", name ? name : "");
#if GBASIC_TERM
        /* the terminal's own sentence: what it lacks is a terminal, and its
         * way to draw without one is GBASIC_TUI_SCREEN */
        if (ui == &ui_tui_backend) {
            const char *why = term_open_now ? "the terminal is held by term.open" : term_unusable();
            snprintf(message, sizeof(message),
                     "no display is available, so window `%s` cannot be "
                     "opened: the tui backend needs a terminal, and %s. Set "
                     "GBASIC_TUI_SCREEN=80x24 to draw without one",
                     name ? name : "", why ? why : "it cannot be used");
        }
#endif
        qt_raise(message);
        value_free(win);
        return 0;
    }
    if (!qt_begun) {
        err[0] = '\0';
        if (!ui->begin(err, sizeof(err))) {
            snprintf(message, sizeof(message), "ui.%s: %s", verb,
                     err[0] ? err : "Qt could not start");
            qt_raise(message);
            value_free(win);
            return 0;
        }
        qt_begun = 1;
        /* WHERE A HIGHLIGHTING DEFINITION COMES FROM, and it is the same
         * two-step the stdlib loader uses: an environment override for the
         * source tree, then the path compiled in at build time. Registered
         * ONCE, here, because `gb_qt_syntax_path` is cheap and idempotent
         * and this is the one place that runs before any `source` exists.
         *
         * IT IS NOT OPTIONAL POLISH. Measured 2026-10-18: with no path at
         * all this machine still answers `gBASIC`, from a copy installed
         * by hand into ~/.local/share/org.kde.syntax-highlighting in June,
         * while a machine without that copy answers nothing -- and an
         * absent definition still formats every line with the theme's
         * normal text, so the editor looks entirely ordinary and
         * highlights nothing. The dev machine was the only one where this
         * would have appeared to work, which is the shape of defect this
         * tree has recorded three times from the other direction. */
        const char *syn = getenv("GBASIC_SYNTAX_PATH");
        if (syn && *syn) {
            ui->syntax_path(syn);
        }
        /* RELATIVE TO THE BINARY BEFORE THE BAKED-IN PATH, which is
         * what a DOWNLOAD needs: a release tarball is relocatable and runs
         * where it is unpacked, so the absolute path compiled in at build
         * time names a directory that is not there. Same resolver the
         * stdlib uses, for the same reason. */
        const char *near = gb_exe_relative_syntax();
        if (near) {
            ui->syntax_path(near);
        }
#ifdef GBASIC_DEFAULT_SYNTAX
        ui->syntax_path(GBASIC_DEFAULT_SYNTAX);
#endif
    }
    if (!qt_callbacks_set) {
        ui->set_callbacks(qt_invoke_handler, qt_pump_gbasic,
                            qt_window_closed, qt_cell_text);
        qt_callbacks_set = 1;
    }

    RecordField *of = record_find(&win, "options");
    const char *title = NULL;
    long width = 0, height = 0;
    if (of && of->value && of->value->kind == VALUE_RECORD) {
        title = qt_record_text(of->value, "title");
        RecordField *wf = record_find(of->value, "width");
        RecordField *hf = record_find(of->value, "height");
        if (wf && wf->value && wf->value->kind == VALUE_NUMBER) {
            width = (long)wf->value->as.num.value;
        }
        if (hf && hf->value && hf->value->kind == VALUE_NUMBER) {
            height = (long)hf->value->as.num.value;
        }
        double px = 0;
        char serr[160];
        for (int k = 0; k < 2; k++) {
            RecordField *sf = k ? hf : wf;
            int got = sf ? ui_size_pixels(k ? "height" : "width", sf->value, &px,
                                          serr, sizeof(serr)) : 0;
            if (got == -1) {
                char message[256];
                snprintf(message, sizeof(message), "window `%s`: %s", name ? name : "", serr);
                qt_raise(message);
                value_free(win);
                return 0;
            }
            if (got == 1) {
                *(k ? &height : &width) = (long)px;
            }
        }
    }
    /* WHETHER THIS WINDOW NEEDS A QMainWindow, decided from the DECLARATION
     * rather than offered as an option (§0.30): a window asks for one by
     * holding a `docks`, a `toolbar` or a `status`, and nothing else changes.
     * That is §0.18's own rule for a modal root read again -- making every
     * root a QMainWindow would have worked and would have been a wider change
     * for nothing, and a plain QWidget root genuinely HAS no dock areas, so a
     * `dock` on an ordinary window is a refusal rather than a policy.
     *
     * TOP LEVEL ONLY, because that is where the three words are legal: the
     * load-time pass refuses a `docks` inside a layout (a QMainWindow places
     * its own furniture), so a scan one level deep cannot miss one that is
     * going to be built. */
    int needs_frame = 0;
    {
        RecordField *top = record_find(&win, "items");
        if (top && top->value && top->value->kind == VALUE_ARRAY &&
            top->value->as.array.store) {
            size_t n = top->value->as.array.store->count;
            for (size_t i = 0; i < n; i++) {
                Value *it = &top->value->as.array.store->items[i];
                if (it->kind != VALUE_RECORD) {
                    continue;
                }
                const char *iw = qt_record_text(it, "word");
                if (iw && (strcmp(iw, "docks") == 0 ||
                           strcmp(iw, "toolbar") == 0 ||
                           strcmp(iw, "status") == 0)) {
                    needs_frame = 1;
                    break;
                }
            }
        }
    }
    if (needs_frame && modal) {
        /* MEASURED, A QDialog IS NOT A QMainWindow, so the two cannot be
         * combined -- and this is a refusal rather than a silent downgrade
         * because the alternative is a modal window whose declared panes
         * simply are not there. */
        qt_raise("ui.open_modal: a window with dock panes, a toolbar or a "
                 "status bar cannot be shown modally -- those belong to a main "
                 "window, and a modal window is a dialog");
        value_free(win);
        return 0;
    }
    void *root = ui->window(name ? name : "",
                              title ? title : (name ? name : ""),
                              (int)width, (int)height,
                              modal ? 1 : (needs_frame ? 2 : 0));
    /* REMEMBERED BEFORE BINDING, because a form's capture is kept on the
     * registry entry; forgotten again if binding refuses, so a failed
     * open leaves nothing behind. */
    if (name) {
        qt_window_remember(name, root);
    }
    RecordField *items = record_find(&win, "items");
    if (items && items->value && items->value->kind == VALUE_ARRAY) {
        if (!qt_build_items(root, items->value, root) ||
            !qt_connect_items(root, items->value) ||
            !qt_bind_items(root, items->value, name ? name : "")) {
            if (name) {
                qt_window_forget(name);
            }
            value_free(win);
            return 0;
        }
    }
    /* SHOWN LAST, so a bound form appears filled in rather than appearing
     * empty and then populating. A MODAL WINDOW IS NOT SHOWN HERE: `exec()`
     * shows it, and showing it twice would put it up non-modally for one
     * iteration first. */
    if (!modal) {
        ui->show(root);
    }
    *root_out = root;
    value_free(win);
    return 1;
}


/* A SPAN FROM A RECORD {line, column, line2, column2}, all numbers. */
static int qt_span_of(Value v, int *span, const char **text, const char *verb,
                      size_t at) {
    static const char *names[4] = {"line", "column", "line2", "column2"};
    char message[256];
    if (v.kind != VALUE_RECORD) {
        snprintf(message, sizeof(message),
                 "ui.%s expects each range as a record {line, column, line2, "
                 "column2%s}, and item %zu is not one", verb,
                 text ? ", text" : "", at + 1);
        qt_raise(message);
        return 0;
    }
    for (int k = 0; k < 4; k++) {
        RecordField *f = record_find(&v, names[k]);
        if (!f || !f->value || f->value->kind != VALUE_NUMBER) {
            snprintf(message, sizeof(message),
                     "ui.%s: item %zu has no `%s` number", verb, at + 1,
                     names[k]);
            qt_raise(message);
            return 0;
        }
        span[k] = (int)f->value->as.num.value;
    }
    if (text) {
        RecordField *f = record_find(&v, "text");
        if (!f || !f->value || f->value->kind != VALUE_STRING) {
            snprintf(message, sizeof(message),
                     "ui.%s: item %zu has no `text` to put in the range", verb,
                     at + 1);
            qt_raise(message);
            return 0;
        }
        *text = f->value->as.string;
    }
    return 1;
}

static Value qt_span_record(const int *span) {
    Value out = value_record(NULL, 0);
    record_set(&out, "line", value_number((double)span[0]));
    record_set(&out, "column", value_number((double)span[1]));
    record_set(&out, "line2", value_number((double)span[2]));
    record_set(&out, "column2", value_number((double)span[3]));
    return out;
}

/* FIND AND REPLACE ON A `source` OR A `memo`, AND A PART'S CAPTION (§0.36):
 * ui.select_text, ui.selection, ui.replace_text, ui.highlight_text,
 * ui.highlights and ui.label. Every argument is evaluated before any is
 * checked, and every value is freed on every path. */
/* A TEXT EDITOR'S CARET AND SELECTION ARE PROPERTIES, read and set as every
 * other part property is: `win.read(part, "caret")`, `win.set(part, "caret",
 * { line, column })`, and the same for "selection" with `{ line, column,
 * line2, column2 }` (docs/compatibility_1_0.md §5.2 question 18, ruled
 * 2026-12-04: one way to read or write a part's state). They were the verbs
 * caret/caret_to and selection/select_text. Answered by the backend's own
 * hooks, not the by-name route, because Qt's textCursor is measurably neither
 * a property nor invokable -- so they are taken here, before the vocabulary. */
/* THE EVENT BEING HANDLED, as one record with its `kind` (docs/
 * compatibility_1_0.md §5.2 question 18, ruled 2026-12-04): a handler here
 * takes no arguments, so it asks -- and it asks one verb, `ui.event()`, where
 * it asked five (ui.wheel, ui.which_tab, ui.gutter_click, ui.block_event,
 * ui.link); a new kind of event adds a kind rather than a verb.
 *
 * ALWAYS A RECORD, EVERY FIELD PRESENT: `kind` is "none" outside a handler and
 * a field another kind carries is `unknown`, so `ui.event().tab` answers what
 * `ui.which_tab()` did (a number, or unknown when no tab is meant) and reading
 * a field never raises -- a field read of `unknown`, or of a field a record
 * lacks, does. The tab hook answers for any single-number signal of a tab
 * widget, so it is asked last. */
static Value ui_event_value(void) {
    static const char *const fields[] = { "dy", "dx", "dy_exact", "dx_exact", "ctrl", "shift",
                                          "alt", "line", "column", "word", "id", "action", "target",
                                          "tab", NULL };
    Value out = value_record(NULL, 0);
    record_set(&out, "kind", value_string("none"));
    for (size_t i = 0; fields[i]; i++) {
        record_set(&out, fields[i], value_unknown());
    }
    int dy = 0, dx = 0, ctrl = 0, shift = 0, alt = 0;
    int line = 0;
    char *id = NULL, *action = NULL, *target = NULL;
    char *link = NULL;
    char *word = NULL;
    int column = 0;
    int tab;
    if (ui->wheel_event(&dy, &dx, &ctrl, &shift, &alt)) {
        double dy_exact = 0.0, dx_exact = 0.0;
        ui->wheel_exact(&dy_exact, &dx_exact);
        record_set(&out, "kind", value_string("wheel"));
        record_set(&out, "dy", value_number(dy));
        record_set(&out, "dx", value_number(dx));
        record_set(&out, "dy_exact", value_number(dy_exact));
        record_set(&out, "dx_exact", value_number(dx_exact));
        record_set(&out, "ctrl", value_bool(ctrl));
        record_set(&out, "shift", value_bool(shift));
        record_set(&out, "alt", value_bool(alt));
    } else if (ui->gutter_click(&line)) {
        record_set(&out, "kind", value_string("gutter"));
        record_set(&out, "line", value_number((double)line));
    } else if (ui->hover_event(&line, &column, &word)) {
        /* the pointer resting over an editor (Studio, 2026-12-06): where,
           1-based as the caret is, and the word there ("" between words) */
        record_set(&out, "kind", value_string("hover"));
        record_set(&out, "line", value_number((double)line));
        record_set(&out, "column", value_number((double)column));
        record_set(&out, "word", value_string(word ? word : ""));
        free(word);
    } else if (ui->block_event(&id, &action, &target)) {
        record_set(&out, "kind", value_string("block"));
        record_set(&out, "id", value_string(id));
        record_set(&out, "action", value_string(action));
        if (target) {
            record_set(&out, "target", value_string(target));
        }
        free(id); free(action); free(target);
    } else if ((link = ui->link_event()) != NULL) {
        record_set(&out, "kind", value_string("link"));
        record_set(&out, "target", value_string(link));
        free(link);
    } else if ((tab = ui->which_tab()) >= 0) {
        record_set(&out, "kind", value_string("tab"));
        record_set(&out, "tab", value_number((double)tab));
    }
    return out;
}

static int ui_text_state_prop(const char *prop) {
    return strcmp(prop, "caret") == 0 || strcmp(prop, "selection") == 0;
}

static Value ui_text_state_read(void *root, const char *part, const char *prop) {
    char message[512];
    char err[QT_ERRBUF];
    err[0] = '\0';
    if (strcmp(prop, "caret") == 0) {
        int line = 0, column = 0, selecting = 0;
        int got = ui->caret(root, part, &line, &column, &selecting, err, sizeof(err));
        if (got < 0) {
            snprintf(message, sizeof(message), "ui.read of \"caret\": %s",
                     err[0] ? err : "the caret could not be read");
            qt_raise(message);
            return value_null();
        }
        if (got == 0) {
            return value_unknown();          /* not a text editor: an absence */
        }
        Value out = value_record(NULL, 0);
        record_set(&out, "line", value_number((double)line));
        record_set(&out, "column", value_number((double)column));
        record_set(&out, "selecting", value_bool(selecting));
        return out;
    }
    int span[4];
    char *text = NULL;
    int got = ui->selection(root, part, span, &text, err, sizeof(err));
    if (got < 0) {
        free(text);
        snprintf(message, sizeof(message), "ui.read of \"selection\": %s",
                 err[0] ? err : "the selection could not be read");
        qt_raise(message);
        return value_null();
    }
    Value out = value_unknown();             /* nothing is selected */
    if (got > 0) {
        out = qt_span_record(span);
        record_set(&out, "text", value_string(text));
    }
    free(text);
    return out;
}

static int ui_text_state_write(void *root, const char *part, const char *prop, Value v) {
    char message[512];
    char err[QT_ERRBUF];
    err[0] = '\0';
    int ok;
    if (strcmp(prop, "caret") == 0) {
        const RecordField *lf = v.kind == VALUE_RECORD ? record_find_const_n(&v, "line", 4) : NULL;
        const RecordField *cf = v.kind == VALUE_RECORD ? record_find_const_n(&v, "column", 6) : NULL;
        if (!lf || !cf || lf->value->kind != VALUE_NUMBER || cf->value->kind != VALUE_NUMBER) {
            qt_raise("ui.set of \"caret\" takes { line, column }, numbers from 1");
            return 0;
        }
        ok = ui->caret_to(root, part, (int)lf->value->as.num.value,
                          (int)cf->value->as.num.value, err, sizeof(err));
        if (!ok) {
            snprintf(message, sizeof(message), "ui.set of \"caret\": %s",
                     err[0] ? err : "the caret could not be moved");
            qt_raise(message);
        }
        return ok;
    }
    int span[4];
    if (v.kind != VALUE_RECORD || !qt_span_of(v, span, NULL, "set", 0)) {
        if (!error_action_pending()) {
            qt_raise("ui.set of \"selection\" takes { line, column, line2, column2 }");
        }
        return 0;
    }
    ok = ui->select_text(root, part, span[0], span[1], span[2], span[3], err, sizeof(err));
    if (!ok) {
        snprintf(message, sizeof(message), "ui.set of \"selection\": %s",
                 err[0] ? err : "the text could not be selected");
        qt_raise(message);
    }
    return ok;
}

static Value qt_text_verb(AstExpr *expr, const char *verb, size_t argc) {
    char message[512];
    char err[QT_ERRBUF];
    err[0] = '\0';
    int is_replace = strcmp(verb, "replace_text") == 0;
    int is_highlight = strcmp(verb, "highlight_text") == 0;
    size_t want = (is_replace || is_highlight) ? 3 : 2;
    if (argc != want) {
        snprintf(message, sizeof(message), "ui.%s expects %s", verb,
                 is_replace ? "a window, a part's name, and an edit "
                                "{line, column, line2, column2, text} or an "
                                "array of them"
                 : is_highlight ? "a window, a part's name, and an array of "
                                  "ranges {line, column, line2, column2}"
                                : "a window and a part's name");
        qt_raise(message);
        return value_null();
    }
    Value args[6];
    for (size_t i = 0; i < want; i++) {
        args[i] = eval_expr(expr->as.call.args.items[i]);
    }
    Value result = value_null();
    if (error_action_pending()) {
        goto done;
    }
    if (!qt_window_record(&args[0], verb) || args[1].kind != VALUE_STRING) {
        if (!error_action_pending()) {
            snprintf(message, sizeof(message),
                     "ui.%s expects the part's name as text", verb);
            qt_raise(message);
        }
        goto done;
    }
    const char *wname = qt_record_text(&args[0], "name");
    void *root = wname ? qt_window_find(wname) : NULL;
    if (!root) {
        snprintf(message, sizeof(message), "window `%s` is not open",
                 wname ? wname : "");
        qt_raise(message);
        goto done;
    }
    const char *part = args[1].as.string;
    int ok = 1;
    if (is_replace || is_highlight) {
        Value list = args[2];
        int one = is_replace && list.kind == VALUE_RECORD;
        if (!one && list.kind != VALUE_ARRAY) {
            snprintf(message, sizeof(message), "ui.%s expects %s", verb,
                     is_replace ? "an edit record or an array of them"
                                : "an array of ranges ([] clears them)");
            qt_raise(message);
            goto done;
        }
        size_t n = one ? 1 : (list.as.array.store ? list.as.array.store->count : 0);
        int *spans = malloc(sizeof(int) * 4 * (n ? n : 1));
        const char **texts = malloc(sizeof(char *) * (n ? n : 1));
        if (!spans || !texts) {
            free(spans);
            free(texts);
            qt_raise("out of memory");
            goto done;
        }
        for (size_t i = 0; i < n; i++) {
            Value item = one ? list : list.as.array.store->items[i];
            if (!qt_span_of(item, spans + 4 * i, is_replace ? &texts[i] : NULL,
                            verb, i)) {
                free(spans);
                free(texts);
                goto done;
            }
        }
        ok = is_replace
                 ? ui->replace_text(root, part, spans, texts, n, err, sizeof(err))
                 : ui->highlight_text(root, part, spans, n, err, sizeof(err));
        free(spans);
        free(texts);
        if (ok) {
            result = value_bool(1);
        }
    } else if (strcmp(verb, "highlights") == 0) {
        int *spans = NULL;
        size_t n = 0;
        ok = ui->highlights(root, part, &spans, &n, err, sizeof(err));
        if (ok) {
            Value *items = malloc(sizeof(Value) * (n ? n : 1));
            for (size_t i = 0; items && i < n; i++) {
                items[i] = qt_span_record(spans + 4 * i);
            }
            result = items ? value_array(items, n) : value_null();
        }
        free(spans);
    } else {                                  /* label */
        char *text = NULL;
        int got = ui->label(root, part, &text, err, sizeof(err));
        ok = got >= 0;
        if (got > 0) {
            result = value_string(text);
        } else if (got == 0) {
            result = value_unknown();      /* no caption beside it */
        }
        free(text);
    }
    if (!ok) {
        snprintf(message, sizeof(message), "ui.%s: %s", verb,
                 err[0] ? err : "that could not be done");
        qt_raise(message);
    }
done:
    for (size_t i = 0; i < want; i++) {
        value_free(args[i]);
    }
    return result;
}

static Value qt_eval_call(AstExpr *expr) {
    const char *verb = expr->as.call.name;
    size_t argc = expr->as.call.args.count;
    char message[512];

    /* WHICH BACKEND, AND WHAT IT CAN DO (docs/ui_design.md §6, ruling Q6).
     * Both answer on a build with none, as `can_display` does: a program
     * asks them in order to choose, so refusing would make the choice
     * unmakeable. A group that does not exist is a misspelling, though, and
     * is refused whatever the build. */
    if (CALL_IS(expr, backend)) {
        if (argc != 0) {
            qt_raise("ui.backend takes no arguments");
            return value_null();
        }
        return ui_be_choose() ? value_string(ui->name) : value_unknown();
    }
    if (CALL_IS(expr, can)) {
        if (argc != 1) {
            qt_raise("ui.can expects one capability group's name, as text");
            return value_null();
        }
        Value g = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(g);
            return value_null();
        }
        if (g.kind != VALUE_STRING) {
            value_free(g);
            qt_raise("ui.can expects one capability group's name, as text");
            return value_null();
        }
        if (!ui_group_known(g.as.string)) {
            const char *near = gb_nearest_word(g.as.string, ui_groups);
            snprintf(message, sizeof(message),
                     "ui.can: `%.60s` is not a capability group%s%s%s (they "
                     "are highlighting, docking, stylesheet, figures, "
                     "file_dialogs, notebook, icons and windows)",
                     g.as.string, near ? " -- did you mean `" : "",
                     near ? near : "", near ? "`?" : "");
            value_free(g);
            qt_raise(message);
            return value_null();
        }
        int yes = ui_be_choose() && ui_has(g.as.string);
        value_free(g);
        return value_bool(yes);
    }

    /* NO BACKEND: this build has none, or GBASIC_UI asked for one it lacks.
     * A few verbs still answer; every other one refuses with the reason. */
    if (!ui_be_choose()) {
        /* `ui.can_display` answers rather than raising, deliberately and for
         * the same reason `has_builtin` exists: a program asking whether it
         * may open a window is DEGRADING GRACEFULLY, and a build with no
         * backend is one of the answers to that question. Every other verb
         * refuses in the convention's own words. */
        if (CALL_IS(expr, can_display) && argc == 0) {
            return value_bool(0);
        }
        /* ANSWERS WITHOUT A BACKEND, like can_display and for the same
         * reason: "can this build highlight?" is a question a program asks in
         * order to choose, so refusing it would make the choice unmakeable. */
        if (CALL_IS(expr, can_highlight) && argc == 0) {
            return value_bool(0);
        }
        /* ANSWERS WITHOUT A BACKEND for the same reason: a program asking
         * whether its window is still there is choosing what to do next, and
         * on a build that cannot open one the true answer is no. Refusing
         * would make a program that degrades gracefully have to special-case
         * the degradation. */
        if (CALL_IS(expr, is_open) && argc == 1) {
            Value win = eval_expr(expr->as.call.args.items[0]);
            value_free(win);
            if (error_action_pending()) {
                return value_null();
            }
            return value_bool(0);
        }
        if (CALL_IS(expr, check)) {
            return qt_check_verb(expr, argc);
        }
        qt_raise(ui_be_problem);
        return value_null();
    }

    /* ANYTHING A RE-ENTRANT REFRESH TOOK OUT BUT COULD NOT FREE IS FREED HERE
     * (§0.31), and this is the one moment it is safe to: at the top of a verb
     * dispatch with no handler running, nothing of the backend's is on the
     * stack. A tree refresh called from inside a selection handler cannot
     * delete its items -- the Qt call that emitted the signal is still running
     * on one of them -- so it takes them out and leaves them here. The depth
     * test lives in the backend, so this call cannot get the timing wrong. */
    ui->retire_drain();

    /* A VERB OF A GROUP THIS BACKEND LACKS is refused before any argument
     * is evaluated or any member called. */
    for (size_t i = 0; ui_group_verbs[i].verb; i++) {
        if (strcmp(verb, ui_group_verbs[i].verb) == 0 &&
            !ui_has(ui_group_verbs[i].group)) {
            char what[64];
            snprintf(what, sizeof(what), "ui.%s", verb);
            ui_group_unavailable(what, ui_group_verbs[i].group);
            return value_unknown();
        }
    }

    char err[QT_ERRBUF];

    if (CALL_IS(expr, can_display)) {
        if (argc != 0) {
            qt_raise("ui.can_display takes no arguments");
            return value_null();
        }
        return value_bool(ui->can_display() ? 1 : 0);
    }

    /* A BUILD-LEVEL QUESTION, where `ui.highlighting` is a per-widget one, and
     * both are needed: this one tells a program whether to offer the feature
     * at all, that one tells it what a particular editor actually got -- which
     * a boolean cannot, since the definition can be the wrong one or somebody
     * else's copy of the right one. */
    if (CALL_IS(expr, can_highlight)) {
        if (argc != 0) {
            qt_raise("ui.can_highlight takes no arguments");
            return value_null();
        }
        return value_bool(ui->has_highlighting() ? 1 : 0);
    }

    /* ---- THE CLIPBOARD (§0.33) --------------------------------------------
     *
     * NO WINDOW ARGUMENT, which is a measured fact and not a shortcut: there
     * is ONE clipboard per application, so taking a window would imply one
     * per window. Every other verb here takes one because every other verb is
     * about a widget; this one is not.
     *
     * A DISPLAY IS STILL NEEDED, because the clipboard belongs to a
     * QApplication and constructing one without a display aborts the process
     * uncatchably (§0.3) -- so the refusal names the display rather than a
     * window, which is the wrong-cause class this tree has recorded six times.
     */
    if (CALL_IS(expr, copy)) {
        if (argc != 1) {
            qt_raise("ui.copy expects the text to copy");
            return value_null();
        }
        Value v = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(v);
            return value_null();
        }
        /* A PATH MAY ARRIVE AS A REFERENCE, for the reason §0.16's chooser
         * options do and with the same evidence: copying the path of a file is
         * the use this verb was asked for, and what an author holds after
         * choosing one is a `{file}`. Refusing it would make the obvious
         * spelling the wrong one. */
        const char *given = NULL;
        size_t len = 0;
        if (v.kind == VALUE_STRING) {
            given = v.as.string;
            /* THE COUNT, NOT strlen: a gBASIC string may carry an interior NUL
             * and the clipboard round-trips one exactly (measured), so this
             * door carries rather than shortens. */
            len = given ? string_length(given) : 0;
        } else if (v.kind == VALUE_FILE) {
            given = v.as.file_path;
            len = given ? strlen(given) : 0;
        } else if (v.kind == VALUE_DIR) {
            given = v.as.dir_path;
            len = given ? strlen(given) : 0;
        }
        if (!given) {
            qt_raise("ui.copy expects text, or a file or folder reference");
            value_free(v);
            return value_null();
        }
        if (!ui->can_display()) {
            qt_raise("no display is available, so there is no clipboard to "
                     "copy to. Guard with ui.can_display()");
            value_free(v);
            return value_null();
        }
        err[0] = '\0';
        int ok = ui->copy(given, (long)len, err, sizeof(err));
        value_free(v);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.copy: %s",
                     err[0] ? err : "the text could not be copied");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* ANSWERS `unknown` WHEN THERE IS NO TEXT ON THE CLIPBOARD, never "" --
     * measured, Qt distinguishes the two (a fresh clipboard reports no text, a
     * deliberately copied empty string reports text of length 0), so both
     * answers are honest rather than a guess. The §0.16 rule: a cancelled
     * chooser answers `unknown` and a chosen empty name could not happen. */
    if (CALL_IS(expr, clipboard)) {
        if (argc != 0) {
            qt_raise("ui.clipboard takes no arguments -- it answers what is on "
                     "the clipboard, and ui.copy(text) puts something there");
            return value_null();
        }
        if (!ui->can_display()) {
            qt_raise("no display is available, so there is no clipboard to "
                     "read. Guard with ui.can_display()");
            return value_null();
        }
        char *text = NULL;
        long len = 0;
        err[0] = '\0';
        int rc = ui->clipboard(&text, &len, err, sizeof(err));
        if (rc < 0) {
            snprintf(message, sizeof(message), "ui.clipboard: %s",
                     err[0] ? err : "the clipboard could not be read");
            qt_raise(message);
            return value_null();
        }
        if (rc == 0) {
            return value_unknown();
        }
        Value out = value_string_n(text, (size_t)len);
        free(text);
        return out;
    }

    if (CALL_IS(expr, check)) {
        return qt_check_verb(expr, argc);
    }

    if (CALL_IS(expr, open)) {
        void *root = NULL;
        int opened = qt_open_declared(expr, argc, "open", 0, &root);
        if (opened == 0) {
            return value_null();
        }
        return value_bool(opened > 0);
    }

    /* A WINDOW SHOWN MODALLY (docs/qt_gui_design.md §0.18) -- what §0.15 named
     * as the thing `ui.confirm` is not: two buttons is the whole of what a
     * message box offers, and anything richer is a window with a layout of its
     * own.
     *
     * IT IS THE SAME WINDOW. This and `ui.open` share one open path, so the
     * declaration, the validation, the binding and the handlers are the same
     * code rather than merely similar -- which is why a modal window needs no
     * vocabulary of its own.
     *
     * IT CLOSES THE WINDOW BEFORE RETURNING, and that is the decision worth
     * reading. Measured, `accept()` delivers no close event at all and leaves
     * the widget hidden but readable, while the X button closes it -- so
     * `false` would otherwise mean two different states and every `ui.close`
     * after one would need an `ui.is_open` guard. Closing here makes the
     * `closed` handler fire exactly once however the window ended, so §0.17's
     * single rule -- the handler is where a dismissed form is read -- holds
     * for a modal window too. */
    if (CALL_IS(expr, open_modal)) {
        void *root = NULL;
        if (!qt_open_declared(expr, argc, "open_modal", 1, &root)) {
            return value_null();
        }
        int accepted = 0;
        err[0] = '\0';
        if (!ui->show_modal(root, &accepted, err, sizeof(err))) {
            snprintf(message, sizeof(message), "ui.open_modal: %s",
                     err[0] ? err : "that window could not be shown modally");
            qt_raise(message);
            return value_null();
        }
        /* THE REGISTRY DECIDES WHETHER THERE IS ANYTHING LEFT TO CLOSE: after
         * the X button it has already forgotten the window, and closing again
         * would be the refusal `ui.close` correctly makes. */
        const char *still = qt_window_name_of(root);
        if (still) {
            err[0] = '\0';
            if (!ui->close(root, err, sizeof(err))) {
                snprintf(message, sizeof(message), "ui.open_modal: %s",
                         err[0] ? err : "that window could not be closed");
                qt_raise(message);
                return value_null();
            }
        }
        if (error_action_pending()) {
            /* A `closed` HANDLER THAT RAISED. Its raise is the answer, not
             * ours -- the first-raise-wins rule. */
            return value_null();
        }
        return value_bool(accepted ? 1 : 0);
    }

    /* SAY YES OR NO TO A MODAL WINDOW -- what a button handler calls.
     *
     * NOT `ui.answer`, which exists to drive a dialog FROM THE PROGRAM when
     * nobody is there (a timeout, an unattended run, a suite). This is the
     * person's own answer arriving through a button they pressed: a different
     * thing wearing the same word, so it gets its own verb rather than a third
     * argument shape on that one. */
    if (CALL_IS(expr, accept) || CALL_IS(expr, reject)) {
        int accepting = CALL_IS(expr, accept);
        if (argc != 1) {
            snprintf(message, sizeof(message),
                     "ui.%s expects one window declaration", verb);
            qt_raise(message);
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(win);
            return value_null();
        }
        if (!qt_window_record(&win, verb)) {
            value_free(win);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            return value_null();
        }
        err[0] = '\0';
        int ok = ui->answer_modal(root, accepting, err, sizeof(err));
        value_free(win);
        if (!ok) {
            snprintf(message, sizeof(message),
                     "ui.%s: %s -- use ui.open_modal to show it modally, or "
                     "ui.close to shut an ordinary window", verb,
                     err[0] ? err : "that window was not opened modally");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* CLOSE A WINDOW (docs/qt_gui_design.md §0.17). THE OTHER HALF OF
     * `ui.open`, and until this there was none: a window could be opened and
     * never shut, which for a second window is the whole point -- one you open,
     * use and dismiss.
     *
     * IT REFUSES WHEN THE WINDOW IS NOT OPEN rather than doing nothing, which
     * is the rule `ui.answer` already follows: a silent no-op is the failure
     * class this backend is tested against, and here it would hide the one
     * case a program most needs to know about -- the person closed it first.
     * `ui.is_open` is how a program asks without raising.
     *
     * A CLOSE IS NOT UNDONE BY REOPENING. `ui.open` builds a fresh window from
     * the declaration, so a form captures its subject again and nothing of the
     * old one survives -- which is what makes a dismissed window's values
     * readable only in the `closed` handler. */
    if (CALL_IS(expr, close)) {
        if (argc != 1) {
            qt_raise("ui.close expects one window declaration");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(win);
            return value_null();
        }
        if (!qt_window_record(&win, "close")) {
            value_free(win);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message),
                     "window `%s` is not open, so there is nothing to close",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            return value_null();
        }
        err[0] = '\0';
        int ok = ui->close(root, err, sizeof(err));
        value_free(win);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.close: %s",
                     err[0] ? err : "that window could not be closed");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* IS IT STILL THERE? ANSWERS RATHER THAN REFUSING, which is the same
     * argument `ui.can_display` and `ui.can_highlight` rest on: this is a
     * question a program asks IN ORDER TO CHOOSE, and a raise would make the
     * choice unmakeable.
     *
     * IT IS NEEDED BECAUSE A WINDOW CAN CLOSE WITHOUT THE PROGRAM ASKING. Once
     * the person can dismiss one, every other verb starts raising for a reason
     * that is nobody's mistake, and a program with no way to ask would have to
     * wrap each call in `on error` to find out something it could simply be
     * told. */
    if (CALL_IS(expr, is_open)) {
        if (argc != 1) {
            qt_raise("ui.is_open expects one window declaration");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(win);
            return value_null();
        }
        if (!qt_window_record(&win, "is_open")) {
            value_free(win);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        int open = (wname && qt_window_find(wname)) ? 1 : 0;
        value_free(win);
        return value_bool(open);
    }

    /* ONE CELL, BY ROW AND BY THE COLUMN'S OWN NAME. This exists for two
     * reasons and the first is the product one: after somebody has typed into
     * a `to edit` table, what one cell now holds is a question a handler asks
     * without wanting the whole list folded -- and for a `to show` table it is
     * the only way to ask what is on the screen at all.
     *
     * THE SECOND REASON IS THAT WITHOUT IT A `show` TABLE'S POPULATION IS
     * UNASSERTABLE: only an `edit` table's fold reads cells, so a backend that
     * built the right grid and filled none of it passed every check a show
     * table could make. The by-name/by-property reader had exactly that gap
     * one increment ago, which is why this is being noticed rather than found.
     *
     * ADDRESSED BY NAME, NOT BY COLUMN NUMBER, because a number is the one
     * thing that changes when the declaration is reordered -- and then it
     * reads a real value from the wrong column, which is a plausible answer. */
    if (CALL_IS(expr, cell) || CALL_IS(expr, alignment)) {
        /* `ui.alignment` IS `ui.cell` ASKING A DIFFERENT QUESTION OF THE SAME
         * CELL: where its text sits, as Qt would paint it ("left", "right" or
         * "center"). One branch, so the two address a cell identically and
         * refuse identically. */
        int is_align = CALL_IS(expr, alignment);
        const char *vn = is_align ? "ui.alignment" : "ui.cell";
        /* FIVE ARGUMENTS PUT A CELL (§3 #7, scifi-writer's checklist): the
         * value shown as `print` shows it, a boolean as a check box, and
         * `changed` said if the cell moved, as a person's edit says it. */
        int putting = !is_align && argc == 5;
        if (argc != 4 && !putting) {
            snprintf(message, sizeof(message),
                     is_align ? "%s expects a window, a table, a row and a column name"
                              : "%s expects a window, a table, a row and a column name, "
                                "and a value to put there", vn);
            qt_raise(message);
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value rowv = eval_expr(expr->as.call.args.items[2]);
        Value colv = eval_expr(expr->as.call.args.items[3]);
        Value putv = putting ? eval_expr(expr->as.call.args.items[4]) : value_null();
        if (error_action_pending()) {
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv); value_free(putv);
            return value_null();
        }
        if (!qt_window_record(&win, verb) || which.kind != VALUE_STRING ||
            colv.kind != VALUE_STRING || rowv.kind != VALUE_NUMBER) {
            if (!error_action_pending()) {
                snprintf(message, sizeof(message),
                         "%s expects the table's name as text, a row number "
                         "and the column's name as text", vn);
                qt_raise(message);
            }
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv);
            return value_null();
        }
        RecordField *items = record_find(&win, "items");
        Value *table = (items && items->value &&
                        items->value->kind == VALUE_ARRAY)
                           ? qt_find_table(items->value, which.as.string)
                           : NULL;
        if (!table) {
            snprintf(message, sizeof(message),
                     "%s: window `%s` declares no table named `%s`",
                     vn, wname ? wname : "", which.as.string);
            qt_raise(message);
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv);
            return value_null();
        }
        int col = qt_table_column(table, colv.as.string);
        if (col < 0) {
            snprintf(message, sizeof(message),
                     col == -2
                         ? "%s: `%s`'s `%s` column carries the depth and "
                           "is not drawn, so it holds no cell -- ui.depth "
                           "answers it"
                         : "%s: table `%s` has no `%s` column",
                     vn, which.as.string, colv.as.string);
            qt_raise(message);
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv);
            return value_null();
        }
        if (putting) {
            /* A VALUE THE COLUMN COULD NOT READ BACK IS REFUSED HERE, where
             * the program can be told why, rather than at the next read: a
             * column of numbers takes a number (or text reading as one), a
             * column of booleans true or false */
            Value *captured = NULL, *colrec = NULL;
            qt_cell_basis(wname, table, (long)rowv.as.num.value, colv.as.string, &captured,
                          &colrec);
            RecordField *was = captured && captured->kind == VALUE_RECORD
                                   ? record_find(captured, colv.as.string) : NULL;
            RecordField *copts = colrec ? record_find(colrec, "options") : NULL;
            int declares = copts && copts->value && copts->value->kind == VALUE_RECORD &&
                           qt_record_text(copts->value, "type");
            ValueKind holds = (!declares && was && was->value) ? was->value->kind : VALUE_NULL;
            const char *wrong = NULL;
            if (holds == VALUE_NUMBER && putv.kind != VALUE_NUMBER &&
                !(putv.kind == VALUE_STRING && text_reads_as_number(putv))) {
                wrong = "numbers";
            } else if (holds == VALUE_BOOL && putv.kind != VALUE_BOOL) {
                wrong = "true or false";
            }
            if (wrong) {
                Value said = builtin_string_value(value_copy(putv));
                const char *q = putv.kind == VALUE_STRING ? "\"" : "";
                snprintf(message, sizeof(message),
                         "ui.cell: `%s` in `%s` holds %s, and %s%s%s is %s",
                         colv.as.string, which.as.string, wrong, q,
                         said.kind == VALUE_STRING ? said.as.string : "that", q,
                         holds == VALUE_NUMBER ? "not one" : "neither");
                value_free(said);
                qt_raise(message);
                value_free(win); value_free(which);
                value_free(rowv); value_free(colv); value_free(putv);
                return value_null();
            }
            int check = putv.kind == VALUE_BOOL ? (putv.as.boolean ? 1 : 0) : -1;
            Value shown = check >= 0 ? value_null() : builtin_string_value(value_copy(putv));
            err[0] = '\0';
            int ok = !error_action_pending() &&
                     ui->table_put(root, which.as.string, (int)rowv.as.num.value, col,
                                   shown.kind == VALUE_STRING ? shown.as.string : "", check, 1,
                                   err, sizeof(err));
            if (!ok && !error_action_pending()) {
                snprintf(message, sizeof(message), "ui.cell: %s",
                         err[0] ? err : "that cell could not be put");
                qt_raise(message);
            }
            value_free(shown);
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv); value_free(putv);
            return ok ? value_bool(1) : value_null();
        }
        char *text;
        if (is_align) {
            const char *where = ui->cell_alignment(
                root, which.as.string, (int)rowv.as.num.value, col);
            text = where ? copy_string(where) : NULL;
        } else {
            text = ui->table_get(root, which.as.string,
                                   (int)rowv.as.num.value, col);
        }
        snprintf(message, sizeof(message),
                 "%s: table `%s` has no row %ld", vn, which.as.string,
                 (long)rowv.as.num.value);
        if (!text) {
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv);
            qt_raise(message);
            return value_null();
        }
        if (is_align) {
            value_free(win); value_free(which);
            value_free(rowv); value_free(colv);
            Value out = value_string(text);
            free(text);
            return out;
        }
        /* A CELL READS AS ITS COLUMN'S KIND, the fold's rule (qt_cell_value):
         * the captured row is the one the window holds for the subject. An
         * asking table has no rows here, so its cells are text. */
        Value *captured = NULL, *colrec = NULL;
        qt_cell_basis(wname, table, (long)rowv.as.num.value, colv.as.string, &captured, &colrec);
        const char *declared = NULL;
        Value out = qt_cell_value(colrec, captured, colv.as.string, text, &declared);
        if (out.kind == VALUE_NULL && !error_action_pending()) {
            snprintf(message, sizeof(message),
                     "ui.cell: row %ld's `%s` in `%s` does not hold a %s -- it holds \"%s\"",
                     (long)rowv.as.num.value, colv.as.string, which.as.string,
                     declared ? declared : "value", text);
            qt_raise(message);
        }
        free(text);
        value_free(win); value_free(which);
        value_free(rowv); value_free(colv);
        return out;
    }

    /* A COLUMN'S CAPTION, by the column's own name. THE REASON IS AN ORACLE,
     * and this module first argued against adding it on the grounds that a
     * program which set a caption already knows it. That was the wrong test:
     * the caption comes from `label:` and a cell's data from `name` -- TWO
     * DIFFERENT SOURCES in the declaration -- so the caption is the only thing
     * that pins the column MAPPING independently of the mapping itself.
     *
     * WITHOUT IT, population and `ui.cell` both map a column to a name, and
     * two perturbations -- "every column reads the first field" and "a cell
     * ignores the name and reads column 0" -- produced IDENTICAL output, which
     * is the signature of a check that cannot separate them. If both were
     * permuted the same way, every value would sit under the wrong heading and
     * nothing would notice. Agreement is not correctness (PLAT-NUMFMT). */
    /* THE MENU BAR'S OWN TOP-LEVEL CAPTIONS, as a list. THE REASON IS AN
     * ORACLE and it was found by perturbation rather than by design: an item
     * keeps its name wherever its menu ends up, so a SUBMENU hung off the bar
     * instead of off its parent passed EVERY check in the fixture -- measured,
     * zero mismatches. Nothing could tell `File > Recent` from `File` and
     * `Recent` side by side.
     *
     * THE CAPTIONS ARE WHAT DISTINGUISHES THEM, and as a list they pin the
     * COUNT and the ORDER as well -- a submenu that escaped shows up as a
     * third entry, and two menus that swapped show up reordered. Same shape as
     * `ui.heading` one directive over, found the same way. */
    /* WHERE A PART SITS IN ITS GRID -- `{ row, column, across, down }`.
     *
     * THE REASON IS AN ORACLE, built before the fixture because the pattern
     * has now cost two increments: every part reads back BY NAME, so a widget
     * in the wrong CELL, or with the wrong SPAN, is invisible to every other
     * check -- and placement is the entire point of `cells`. The table's
     * captions and the menu bar's entries were the same problem.
     *
     * ASKED OF THE LAYOUT, walking up from the widget rather than from our own
     * record of where we put it: a remembered position would agree with a
     * placement that was wrong, which is no oracle at all. */
    /* WHICH DRAGGABLE OR SCROLLED REGION A PART SITS IN (§0.19) -- `split` and
     * `scroll`'s oracle, and it exists because WITHOUT IT NEITHER IS
     * OBSERVABLE. A `split` spends its one slot on the direction, so it cannot
     * be named, so `ui.read`, `ui.set` and a handler cannot reach it and
     * nothing could say whether a splitter was built, which way round it is,
     * or how many panes it got.
     *
     * ASKED OF THE LAYOUT, walking up from a part that CAN be named -- the rule
     * `ui.at` already follows, and for the same reason: a position we
     * remembered would agree with a placement that was wrong. */
    if (CALL_IS(expr, pane)) {
        if (argc != 2) {
            qt_raise("ui.pane expects a window and a part's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "pane") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.pane expects the part's name as text");
            }
            value_free(win);
            value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        char *kindt = NULL, *dirt = NULL;
        int panes = 0, at = -1, resizable = 0;
        int ok = ui->pane_of(root, which.as.string, &kindt, &dirt, &panes,
                               &at, &resizable);
        /* THE NAME OUTLIVES THE VALUE, because the sizes are read BELOW and
         * `value_free(which)` would leave `which.as.string` dangling -- which
         * is exactly what the first draft did: a use-after-free that showed up
         * as `sizes` silently never being set, rather than as a crash. */
        char *part = which.kind == VALUE_STRING && which.as.string
                         ? copy_string(which.as.string) : NULL;
        value_free(win);
        value_free(which);
        if (!ok) {
            /* `unknown`, NOT A RECORD OF ZEROES: "this part is in no split and
             * no scroll" is an ordinary answer, and a record saying
             * `panes: 0` would read as a splitter that holds nothing. The rule
             * `ui.dialog` and `principal()` already follow. */
            free(part);
            free(kindt);
            free(dirt);
            return value_unknown();
        }
        Value out = value_record(NULL, 0);
        record_set(&out, "kind", value_string(kindt ? kindt : ""));
        if (dirt) {
            record_set(&out, "direction", value_string(dirt));
            record_set(&out, "panes", value_number(panes));
            record_set(&out, "index", value_number(at));
            /* THE SIZES ARE PART OF WHAT A PANE IS, so they join the record
             * rather than getting a verb of their own -- and a `scroll`
             * carries NO `sizes` field at all, which is a different claim from
             * an empty list. */
            int howmany = 0;
            if (part && ui->pane_sizes(root, part, NULL, &howmany, err,
                                         sizeof(err)) && howmany > 0) {
                int *got = malloc(sizeof(int) * (size_t)howmany);
                if (!got) {
                    abort();
                }
                int filled = howmany;
                if (ui->pane_sizes(root, part, got, &filled, err,
                                     sizeof(err))) {
                    Value *items = malloc(sizeof(Value) * (size_t)filled);
                    if (!items) {
                        abort();
                    }
                    for (int i = 0; i < filled; i++) {
                        items[i] = value_number(got[i]);
                    }
                    record_set(&out, "sizes",
                               value_array(items, (size_t)filled));
                }
                free(got);
            }
        } else {
            record_set(&out, "resizable", value_bool(resizable ? 1 : 0));
        }
        free(part);
        free(kindt);
        free(dirt);
        return out;
    }

    if (CALL_IS(expr, at)) {
        if (argc != 2) {
            qt_raise("ui.at expects a window and a part's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "at") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.at expects the part's name as text");
            }
            value_free(win);
            value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        int row = 0, col = 0, across = 0, down = 0;
        int ok = ui->cell_of(root, which.as.string, &row, &col, &across,
                               &down);
        if (!ok) {
            snprintf(message, sizeof(message),
                     "ui.at: `%s` is not in a `cells` in window `%s`",
                     which.as.string, wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        value_free(win);
        value_free(which);
        Value out = value_record(NULL, 0);
        record_set(&out, "row", value_number(row));
        record_set(&out, "column", value_number(col));
        record_set(&out, "across", value_number(across));
        record_set(&out, "down", value_number(down));
        return out;
    }

    /* SET ONE PROPERTY BY NAME -- the write half of the route `ui.read(win,
     * part, prop)` opened, and it was left out when that shipped.
     *
     * TWO REASONS, AND THE FIRST IS THE ORDINARY ONE: a program wants to
     * change a widget after something happened -- enable a button once a form
     * validates, grey a menu item, make a field read-only on a condition --
     * and until now the ONLY way to set a property was the declaration, which
     * is written before anything has happened. That was a gap with no
     * workaround, not a convenience.
     *
     * THE SECOND IS A MEASURED GRAMMAR LIMIT: a container may carry A NAME OR
     * OPTIONS AND NOT BOTH (`tabs settings( movable: true )` with a body costs
     * four reduce/reduce conflicts and bison calls the rule useless), so a
     * NAMED container cannot be configured in its head. With this it is
     * configured at run time instead, which makes that limit affordable rather
     * than something the author has to design around. */
    if (CALL_IS(expr, set)) {
        if (argc != 4) {
            qt_raise("ui.set expects a window, a part, a property and a value");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value prop = eval_expr(expr->as.call.args.items[2]);
        Value v = eval_expr(expr->as.call.args.items[3]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            value_free(prop); value_free(v);
            return value_null();
        }
        if (!qt_window_record(&win, "set") || which.kind != VALUE_STRING ||
            prop.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.set expects the part's name and the property's "
                         "name as text");
            }
            value_free(win); value_free(which);
            value_free(prop); value_free(v);
            return value_null();
        }
        if (ui_text_state_prop(prop.as.string)) {
            const char *wn = qt_record_text(&win, "name");
            void *r = wn ? qt_window_find(wn) : NULL;
            int done = 0;
            if (!r) {
                snprintf(message, sizeof(message), "window `%s` is not open", wn ? wn : "");
                qt_raise(message);
            } else {
                done = ui_text_state_write(r, which.as.string, prop.as.string, v);
            }
            value_free(win); value_free(which);
            value_free(prop); value_free(v);
            return done ? value_bool(1) : value_null();
        }
        if (!gb_ui_word_known(prop.as.string, GB_UI_PROPERTY)) {
            char why[200];
            gb_ui_word_refusal(prop.as.string, GB_UI_PROPERTY, why, sizeof(why));
            snprintf(message, sizeof(message), "ui.set: %s", why);
            qt_raise(message);
            value_free(win); value_free(which);
            value_free(prop); value_free(v);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            value_free(prop); value_free(v);
            return value_null();
        }
        /* AN ICON BY NAME is the `icons` group's, as it is in a declaration
         * (ui_group_walk); a file is every backend's. */
        if (strcmp(prop.as.string, "icon") == 0 && v.kind == VALUE_STRING &&
            *v.as.string && access(v.as.string, R_OK) != 0 &&
            !ui_has("icons")) {
            char what[192];
            snprintf(what, sizeof(what),
                     "ui.set of `%s`'s icon `%.60s`, a name and not a file,",
                     which.as.string, v.as.string);
            ui_group_unavailable(what, "icons");
            value_free(win); value_free(which);
            value_free(prop); value_free(v);
            return value_unknown();
        }
        /* THROUGH THE SAME DOOR THE DECLARATION'S OPTIONS GO THROUGH, so a
         * property the widget does not carry is refused BY NAME here too --
         * the two halves of one route must agree about what a property name
         * is, which is the rule `ui.read`'s own refusal already follows. */
        err[0] = '\0';
        int ok = 0;
        double px = 0;
        int size = ui_size_pixels(prop.as.string, &v, &px, err, sizeof(err));
        if (size == 1) {
            ok = ui->set_part_number(root, which.as.string, prop.as.string, px,
                                     err, sizeof(err));
        } else if (size == -1) {
            ok = 0;
        } else
        switch (v.kind) {
        case VALUE_STRING:
            ok = ui->set_part_text(root, which.as.string, prop.as.string,
                                     v.as.string, err, sizeof(err));
            break;
        case VALUE_NUMBER:
            ok = ui->set_part_number(root, which.as.string, prop.as.string,
                                       v.as.num.value, err, sizeof(err));
            break;
        case VALUE_BOOL:
            ok = ui->set_part_bool(root, which.as.string, prop.as.string,
                                     v.as.boolean, err, sizeof(err));
            break;
        case VALUE_ARRAY: {
            size_t n = 0;
            const char **texts = qt_text_list(&v, &n, err, sizeof(err));
            if (texts) {
                ok = ui->set_part_text_list(root, which.as.string,
                                              prop.as.string, texts, n, err,
                                              sizeof(err));
                free(texts);
            }
            break;
        }
        default:
            snprintf(err, sizeof(err),
                     "a property takes text, a number, true/false or a list "
                     "of texts");
            break;
        }
        value_free(win); value_free(which);
        value_free(prop); value_free(v);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.set: %s",
                     err[0] ? err : "that property was refused");
            qt_raise(message);
            return value_null();
        }
        if (ok == 2) {
            /* THE SAME NOTE THROUGH THE OTHER DOOR. Both halves of one route
             * must say the same thing about an icon the theme does not have,
             * or an author would get a warning from the declaration and
             * silence from `ui.set`. */
            warn_fmt(2116, "icon", "ui.set: %s", err);
        }
        return value_bool(1);
    }

    if (CALL_IS(expr, children)) {
        /* THE NAMES OF A CONTAINER'S CHILDREN, IN ORDER -- the oracle for
         * `ui.refresh(win, name, items)` and the only way a box's order can be
         * seen at all: `ui.at` answers coordinates for a `cells` grid alone
         * (§0.8), and `ui.tabs` answers captions rather than identity. A child
         * nobody named answers "", which is a different claim from absent. */
        if (argc != 2) {
            qt_raise("ui.children expects a window and the container's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "children") ||
            which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.children expects a window and the container's "
                         "name as text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        char cerr[QT_ERRBUF];
        cerr[0] = '\0';
        void *container = ui->container_node(root, which.as.string, cerr,
                                               sizeof(cerr));
        if (!container) {
            snprintf(message, sizeof(message), "ui.children: %s",
                     cerr[0] ? cerr : "that container cannot be found");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        value_free(win); value_free(which);
        int n = ui->child_count(container);
        Value *names = n > 0 ? malloc(sizeof(Value) * (size_t)n) : NULL;
        if (n > 0 && !names) {
            abort();
        }
        for (int i = 0; i < n; i++) {
            char *nm = ui->child_name(container, i);
            names[i] = value_string(nm ? nm : "");
            free(nm);
        }
        return value_array(names, (size_t)(n > 0 ? n : 0));
    }

    if (CALL_IS(expr, caret) || CALL_IS(expr, caret_to) || CALL_IS(expr, selection) ||
        CALL_IS(expr, select_text)) {
        char renamed[300];
        renamed_verb_message("ui", expr->as.call.name, renamed, sizeof renamed);
        qt_raise(renamed);
        return value_null();
    }
    if (CALL_IS(expr, mark) || CALL_IS(expr, marks)) {
        /* A MARK PER LINE IN A `source`'S MARGIN (§0.29) -- the second of the
         * two asks docs/qt_studio_requests.md names as blocking a feature
         * Studio already has, and the one the user widened on reading it:
         * *"I was only thinking line numbers and forgot about break points."*
         *
         * REPLACE, NEVER ADD OR REMOVE, which is the consumer's own shape:
         * Studio recomputes the whole list on every redraw, so an add/remove
         * pair would make it keep a record of what it had already drawn --
         * a cache to get wrong, and it already has two of those. An empty
         * list clears the category, which falls out of replacing.
         *
         * ONE DOOR FOR BOTH DIRECTIONS, because the pair has to agree about
         * what a category IS: a writer that accepted `warn` and a reader that
         * did not would make a mark unreadable for a reason nothing explains.
         * The shape `ui.read`/`ui.set` already share. */
        int setting = CALL_IS(expr, mark);
        if (argc != (setting ? 4 : 3)) {
            qt_raise(setting
                         ? "ui.mark expects a window, a `source`'s name, a "
                           "category and a list of lines"
                         : "ui.marks expects a window, a `source`'s name and "
                           "a category");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value cat = eval_expr(expr->as.call.args.items[2]);
        Value lines = setting ? eval_expr(expr->as.call.args.items[3])
                              : value_null();
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(cat);
            value_free(lines);
            return value_null();
        }
        if (!qt_window_record(&win, verb) || which.kind != VALUE_STRING ||
            cat.kind != VALUE_STRING ||
            (setting && lines.kind != VALUE_ARRAY)) {
            if (!error_action_pending()) {
                qt_raise(setting
                             ? "ui.mark expects a window, a `source`'s name "
                               "and a category as text, and the lines as an "
                               "array"
                             : "ui.marks expects a window, and a `source`'s "
                               "name and a category as text");
            }
            value_free(win); value_free(which); value_free(cat);
            value_free(lines);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(cat);
            value_free(lines);
            return value_null();
        }
        /* THE NAMES ARE COPIED BEFORE THE VALUES GO (§0.22's defect, found a
         * second time in `ui.read` by §0.27). */
        char *pname = copy_string(which.as.string);
        char *cname = copy_string(cat.as.string);
        value_free(win); value_free(which); value_free(cat);
        /* THE CATEGORY SET IS CLOSED, unlike a leaf's properties -- and it
         * CAN be closed, because a category decides a GLYPH and a PRIORITY
         * and the backend has to know both. So an unknown one is refused by
         * name with a near-miss hint, through the same matcher the chooser's
         * options and the window's words use. */
        int kind = ui->mark_kind(cname);
        if (kind < 0) {
            char listing[160];
            size_t at = 0;
            int total = ui->mark_count();
            const char *set[16];
            for (int i = 0; i < total && i < 15; i++) {
                set[i] = ui->mark_name(i);
                at += (size_t)snprintf(listing + at, sizeof(listing) - at,
                                       "%s`%s`", i ? ", " : "", set[i]);
            }
            set[total < 15 ? total : 15] = NULL;
            const char *near = gb_nearest_word(cname, set);
            if (near) {
                snprintf(message, sizeof(message),
                         "ui.%s: `%s` is not a mark category -- did you mean "
                         "`%s`?", verb, cname, near);
            } else {
                snprintf(message, sizeof(message),
                         "ui.%s: `%s` is not a mark category; the categories "
                         "are %s", verb, cname, listing);
            }
            free(pname); free(cname);
            value_free(lines);
            qt_raise(message);
            return value_null();
        }
        free(cname);
        char err[QT_ERRBUF];
        err[0] = '\0';
        if (!setting) {
            int buf[4096];
            int n = ui->mark_get(root, pname, kind, buf,
                                   (int)(sizeof(buf) / sizeof(buf[0])), err,
                                   sizeof(err));
            if (n < 0) {
                snprintf(message, sizeof(message), "ui.marks: %s",
                         err[0] ? err : "that margin could not be read");
                free(pname);
                qt_raise(message);
                return value_null();
            }
            free(pname);
            int cap = (int)(sizeof(buf) / sizeof(buf[0]));
            if (n > cap) {
                n = cap;
            }
            Value *out = n > 0 ? malloc(sizeof(Value) * (size_t)n) : NULL;
            if (n > 0 && !out) {
                abort();
            }
            for (int i = 0; i < n; i++) {
                out[i] = value_number((double)buf[i]);
            }
            return value_array(out, (size_t)(n > 0 ? n : 0));
        }
        size_t count = lines.as.array.store ? lines.as.array.store->count : 0;
        int *nums = count ? malloc(sizeof(int) * count) : NULL;
        if (count && !nums) {
            abort();
        }
        for (size_t i = 0; i < count; i++) {
            Value *el = &lines.as.array.store->items[i];
            if (el->kind != VALUE_NUMBER) {
                snprintf(message, sizeof(message),
                         "ui.mark: the lines are numbers, and item %zu holds "
                         "%s", i, value_kind_name(el->kind));
                free(nums); free(pname);
                value_free(lines);
                qt_raise(message);
                return value_null();
            }
            long line = (long)el->as.num.value;
            /* LINE 1 IS THE FIRST LINE, and line 0 is REFUSED rather than
             * dropped. MEASURED rather than chosen: `source_outline` reports
             * `start_line = 1` for the first line and a parse diagnostic
             * carries a 1-based line too, so both of the consumer's own
             * sources are 1-based and the gutter displays 1-based -- which
             * means there is NO CONVERSION ANYWHERE, and a conversion is
             * exactly where an off-by-one would live. A 0-based caller is the
             * plausible mistake, and a silently dropped mark would report
             * success while drawing nothing. */
            if (line < 1) {
                snprintf(message, sizeof(message),
                         "ui.mark: line numbers start at 1, and item %zu is "
                         "%ld", i, line);
                free(nums); free(pname);
                value_free(lines);
                qt_raise(message);
                return value_null();
            }
            nums[i] = (int)line;
        }
        value_free(lines);
        int ok = ui->mark_set(root, pname, kind, nums, (int)count, err,
                                sizeof(err));
        free(nums);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.mark: %s",
                     err[0] ? err : "that margin could not be marked");
            free(pname);
            qt_raise(message);
            return value_null();
        }
        free(pname);
        return value_bool(1);
    }

    if (CALL_IS(expr, dock)) {
        /* WHERE A PANE IS AND WHAT IT IS DOING (§0.30) -- the oracle, built
         * before the fixture, which is the discipline §0.8 arrived at by
         * getting it wrong. Without it a pane placed in the WRONG AREA is
         * invisible: every part inside it reads back by name whichever edge it
         * ended up on, so a backend that ignored the area entirely would pass
         * every check the language can otherwise make.
         *
         * ASKED OF THE WINDOW rather than of anything we remembered, which is
         * `ui.at`'s and `ui.pane`'s own justification -- a remembered position
         * agrees with a placement that was wrong. Answers `unknown` for a name
         * that is not a dock, which is a different claim from "a dock with no
         * area". */
        if (argc != 2) {
            qt_raise("ui.dock expects a window and a pane's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "dock") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.dock expects a window and a pane's name as text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        char *pname = copy_string(which.as.string);
        value_free(win); value_free(which);
        char err[QT_ERRBUF];
        char area[16];
        int floating = 0, tabbed = 0, visible = 0, front = 0;
        err[0] = '\0';
        area[0] = '\0';
        int got = ui->dock_info(root, pname, area, sizeof(area), &floating,
                                  &tabbed, &visible, &front, err, sizeof(err));
        if (got < 0) {
            snprintf(message, sizeof(message), "ui.dock: %s",
                     err[0] ? err : "that pane could not be read");
            free(pname);
            qt_raise(message);
            return value_null();
        }
        free(pname);
        if (got == 0) {
            return value_unknown();
        }
        Value out = value_record(NULL, 0);
        record_set(&out, "area", value_string(area));
        record_set(&out, "floating", value_bool(floating));
        record_set(&out, "visible", value_bool(visible));
        /* HOW MANY PANES SHARE ITS TAB GROUP, which is the ask's own point and
         * is readable only from the WINDOW (`tabifiedDockWidgets` is a
         * QMainWindow call, not a dock's). A count rather than a list, since
         * what a program wants to know is whether this pane shares its edge. */
        record_set(&out, "tabbed_with", value_number((double)tabbed));
        /* the one a person sees of its tab group (Studio, 2026-12-01:
           `visible` is true for every pane of one) */
        record_set(&out, "front", value_bool(front));
        return out;
    }

    if (CALL_IS(expr, layout) || CALL_IS(expr, restore_layout)) {
        /* THE WINDOW'S OWN LAYOUT, AS TEXT -- which is how "put my panes back
         * where I left them" is written, and the same question §0.22 answered
         * for a splitter. A dock layout is richer than pane sizes (which area,
         * which order, which tab is raised, what is floating and how big) and
         * Qt's `saveState` is the only thing that knows all of it.
         *
         * BASE64, AND THAT IS A MEASUREMENT RATHER THAN A PREFERENCE: the blob
         * is NOT valid UTF-8 -- measured, 95 of 143 bytes are NUL and 16 are
         * above 127 -- and the obvious thing a program does with it is STORE
         * it, through `encode` or `persist`, both of which write JSON, whose
         * strings must be valid UTF-8. gBASIC strings are binary-safe
         * (PLAT-NUL), so handing back the raw bytes would be defensible and
         * useless. It round-trips exactly, measured.
         *
         * AND IT IS QT'S FORMAT, NOT OURS: a program keeps it and does not
         * read it, which is why it is one opaque string rather than a record
         * naming areas -- `ui.dock` is what answers questions. */
        int saving = CALL_IS(expr, layout);
        if (argc != (saving ? 1 : 2)) {
            qt_raise(saving
                         ? "ui.layout expects a window"
                         : "ui.restore_layout expects a window and the text "
                           "`ui.layout` answered");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value text = saving ? value_null()
                            : eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(text);
            return value_null();
        }
        if (!qt_window_record(&win, verb) ||
            (!saving && text.kind != VALUE_STRING)) {
            if (!error_action_pending()) {
                qt_raise(saving
                             ? "ui.layout expects a window"
                             : "ui.restore_layout expects a window and the "
                               "layout as text");
            }
            value_free(win); value_free(text);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(text);
            return value_null();
        }
        char *blob = saving ? NULL : copy_string(text.as.string);
        value_free(win); value_free(text);
        char err[QT_ERRBUF];
        err[0] = '\0';
        if (saving) {
            char *out = ui->layout_save(root, err, sizeof(err));
            if (!out) {
                snprintf(message, sizeof(message), "ui.layout: %s",
                         err[0] ? err : "this window has no layout to save");
                qt_raise(message);
                return value_null();
            }
            Value v = value_string(out);
            free(out);
            return v;
        }
        int ok = ui->layout_restore(root, blob, err, sizeof(err));
        free(blob);
        if (!ok) {
            /* REPORTED AS A VALUE, NOT A RAISE, which the implementation's own
             * measurement decided: `restoreState` answers false for a blob it
             * does not recognise, and that is exactly what a program finds
             * after its window's declaration has changed -- an ORDINARY thing
             * to meet on startup, and losing a saved arrangement is not worth
             * stopping a program for. The panes are where the declaration put
             * them, which is a usable window. */
            return value_bool(0);
        }
        return value_bool(1);
    }

    if (CALL_IS(expr, tip)) {
        /* A TIP WHERE THE POINTER RESTS (Studio, 2026-12-06: a variable's
         * value from the last run, shown over the variable), from inside an
         * `on <part>.hover` handler; `tip` the option is one text a part */
        if (argc != 3) {
            qt_raise("ui.tip expects a window, the part's name and the text to show");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value textv = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(textv);
            return value_null();
        }
        if (!qt_window_record(&win, "tip") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.tip expects a window, the part's name as text and the text to show");
            }
            value_free(win); value_free(which); value_free(textv);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open", wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(textv);
            return value_null();
        }
        /* rendered as print renders, so a value goes straight in */
        Value shown = builtin_string_value(textv);
        textv = value_null();
        char err[QT_ERRBUF];
        err[0] = '\0';
        int ok = ui->tip(root, which.as.string, shown.kind == VALUE_STRING ? shown.as.string : "",
                         err, sizeof(err));
        value_free(win); value_free(which); value_free(shown);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.tip: %s", err[0] ? err : "no tip could be shown");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    if (CALL_IS(expr, hover)) {
        /* THE POINTER RESTED ON A LINE AND COLUMN, for a program driving
         * itself -- ui.click's and ui.gutter_press's shape; answers the tip
         * its hover handler showed, or "" */
        if (argc != 4) {
            qt_raise("ui.hover expects a window, the part's name, a line and a column");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value linev = eval_expr(expr->as.call.args.items[2]);
        Value colv = eval_expr(expr->as.call.args.items[3]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(linev); value_free(colv);
            return value_null();
        }
        if (!qt_window_record(&win, "hover") || which.kind != VALUE_STRING ||
            linev.kind != VALUE_NUMBER || colv.kind != VALUE_NUMBER) {
            if (!error_action_pending()) {
                qt_raise("ui.hover expects a window, the part's name as text, then a line and a column, "
                         "each a number from 1");
            }
            value_free(win); value_free(which); value_free(linev); value_free(colv);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open", wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(linev); value_free(colv);
            return value_null();
        }
        char *pname = copy_string(which.as.string);
        int line = (int)linev.as.num.value, column = (int)colv.as.num.value;
        value_free(win); value_free(which); value_free(linev); value_free(colv);
        char err[QT_ERRBUF];
        err[0] = '\0';
        char *shown = ui->hover(root, pname, line, column, err, sizeof(err));
        free(pname);
        if (!shown) {
            snprintf(message, sizeof(message), "ui.hover: %s", err[0] ? err : "nothing could be hovered");
            qt_raise(message);
            return value_null();
        }
        Value out = value_string(shown);
        free(shown);
        return out;
    }

    if (CALL_IS(expr, gutter_press)) {
        /* A PRESS IN THE MARGIN, which is how the `gutter` handler is driven
         * without a person -- `ui.right_click`'s shape (§0.20) and
         * `ui.scroll`'s (§0.21), and in the product surface for the reason
         * stated there rather than as a test hook. */
        if (argc != 3) {
            qt_raise("ui.gutter_press expects a window, a `source`'s name and "
                     "a line");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value linev = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(linev);
            return value_null();
        }
        if (!qt_window_record(&win, "gutter_press") ||
            which.kind != VALUE_STRING || linev.kind != VALUE_NUMBER) {
            if (!error_action_pending()) {
                qt_raise("ui.gutter_press expects a window, a `source`'s name "
                         "as text and a line number");
            }
            value_free(win); value_free(which); value_free(linev);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(linev);
            return value_null();
        }
        char *pname = copy_string(which.as.string);
        long line = (long)linev.as.num.value;
        value_free(win); value_free(which); value_free(linev);
        char err[QT_ERRBUF];
        err[0] = '\0';
        if (!ui->gutter_press(root, pname, (int)line, err, sizeof(err))) {
            snprintf(message, sizeof(message), "ui.gutter_press: %s",
                     err[0] ? err : "that margin could not be pressed");
            free(pname);
            qt_raise(message);
            return value_null();
        }
        free(pname);
        return value_bool(1);
    }

    if (CALL_IS(expr, gutter)) {
        /* WHAT THE MARGIN IS, or NOTHING AT ALL -- the shape `ui.pane`,
         * `ui.dialog` and `principal()` all take, for the reason stated
         * there: a record reading `width: 0` would say a margin exists and is
         * empty, where the truth is that this `source` has none.
         *
         * `width` IS THE ONLY PART OF THE RESERVATION A gBASIC CHECK CAN SEE,
         * and it is a real observable rather than a test hook: it follows the
         * DIGIT COUNT, so a thousand-line document reserves more than a
         * nine-line one -- which a gutter that ignored the count would fail
         * while passing any presence check. */
        if (argc != 2) {
            qt_raise("ui.gutter expects a window and a `source`'s name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "gutter") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.gutter expects a window and a `source`'s name as "
                         "text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        char *pname = copy_string(which.as.string);
        value_free(win); value_free(which);
        char err[QT_ERRBUF];
        err[0] = '\0';
        int numbers = 0, marks = 0, width = 0;
        int got = ui->gutter_info(root, pname, &numbers, &marks, &width, err,
                                    sizeof(err));
        if (got < 0) {
            snprintf(message, sizeof(message), "ui.gutter: %s",
                     err[0] ? err : "that margin could not be read");
            free(pname);
            qt_raise(message);
            return value_null();
        }
        free(pname);
        if (got == 0) {
            return value_unknown();
        }
        Value out = value_record(NULL, 0);
        record_set(&out, "line_numbers", value_bool(numbers));
        record_set(&out, "marks", value_bool(marks));
        record_set(&out, "width", value_number((double)width));
        return out;
    }

    if (CALL_IS(expr, event)) {
        if (argc != 0) {
            qt_raise("ui.event takes no arguments -- it answers the event being handled");
            return value_null();
        }
        return ui_event_value();
    }
    if (CALL_IS(expr, gutter_click) || CALL_IS(expr, which_tab) || CALL_IS(expr, wheel) ||
        CALL_IS(expr, block_event) || CALL_IS(expr, link)) {
        renamed_verb_message("ui", verb, message, sizeof(message));
        qt_raise(message);
        return value_null();
    }
    if (CALL_IS(expr, shortcuts) || CALL_IS(expr, key)) {
        /* `ui.shortcuts(win, part)` answers EVERY shortcut a part answers to,
         * because `ui.read(..., "shortcut")` reports only the first -- the
         * property holds one sequence, measured. `ui.key(win, part, keys)`
         * presses one key combination on a part through Qt's shortcut map,
         * the keyboard's `ui.right_click`, and answers whether anything took
         * it. Both asked for by gBASIC Studio, whose accelerators were
         * untestable. */
        int is_key = CALL_IS(expr, key);
        if (argc != (is_key ? 3 : 2)) {
            qt_raise(is_key ? "ui.key expects a window, a part's name and the "
                              "keys to press, like \"Ctrl+S\""
                            : "ui.shortcuts expects a window and a part's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value keys = is_key ? eval_expr(expr->as.call.args.items[2])
                            : value_null();
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(keys);
            return value_null();
        }
        if (!qt_window_record(&win, verb) || which.kind != VALUE_STRING ||
            (is_key && keys.kind != VALUE_STRING)) {
            if (!error_action_pending()) {
                qt_raise(is_key ? "ui.key expects a window, a part's name as "
                                  "text and the keys as text"
                                : "ui.shortcuts expects a window and a part's "
                                  "name as text");
            }
            value_free(win); value_free(which); value_free(keys);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(keys);
            return value_null();
        }
        char *pname = copy_string(which.as.string);
        char *ktext = is_key ? copy_string(keys.as.string) : NULL;
        value_free(win); value_free(which); value_free(keys);
        err[0] = '\0';
        if (is_key) {
            int handled = 0;
            int ok = ui->key(root, pname, ktext, &handled, err, sizeof(err));
            free(pname); free(ktext);
            if (!ok) {
                snprintf(message, sizeof(message), "ui.key: %s",
                         err[0] ? err : "that key could not be pressed");
                qt_raise(message);
                return value_null();
            }
            return value_bool(handled);
        }
        char *joined = ui->shortcuts(root, pname, err, sizeof(err));
        free(pname);
        if (!joined) {
            snprintf(message, sizeof(message), "ui.shortcuts: %s",
                     err[0] ? err : "that part has no shortcuts");
            qt_raise(message);
            return value_null();
        }
        size_t n = 0;
        for (char *c = joined; *joined && *c; c++) {
            if (*c == '\n') { n++; }
        }
        if (*joined) { n++; }
        Value *items = n ? malloc(sizeof(Value) * n) : NULL;
        if (n && !items) {
            abort();
        }
        size_t at = 0;
        char *start = joined;
        for (char *c = joined; *joined; c++) {
            if (*c == '\n' || *c == '\0') {
                char saved = *c;
                *c = '\0';
                items[at++] = value_string(start);
                if (saved == '\0') {
                    break;
                }
                start = c + 1;
            }
        }
        free(joined);
        return value_array(items, n);
    }

    if (CALL_IS(expr, depth)) {
        /* HOW DEEP A ROW SITS IN A TREE, asked of THE WIDGET by walking the
         * item's parents -- never of the record that was handed over. That is
         * the whole reason the verb exists: a populate that IGNORED the depth
         * builds a FLAT tree whose every name, index, selection and refresh
         * reads back correctly, so nothing else can see it. The fourth time in
         * this backend that asking "what would be observable if this did
         * nothing?" produced a verb (§0.20's `ui.right_click`, §0.21's
         * `ui.scrolled`, §0.23's `ui.has_icon`, and this). */
        if (argc != 3) {
            qt_raise("ui.depth expects a window, a tree's name and a row");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value rowv = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(rowv);
            return value_null();
        }
        if (!qt_window_record(&win, "depth") || which.kind != VALUE_STRING ||
            rowv.kind != VALUE_NUMBER) {
            if (!error_action_pending()) {
                qt_raise("ui.depth expects a window, a tree's name as text and "
                         "a row number");
            }
            value_free(win); value_free(which); value_free(rowv);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(rowv);
            return value_null();
        }
        /* THE NAME IS COPIED BEFORE THE VALUE GOES (§0.22's defect, and the
         * one §0.27 found in `ui.read` a second time). */
        char *tname = copy_string(which.as.string);
        long row = (long)rowv.as.num.value;
        value_free(win); value_free(which); value_free(rowv);
        int d = ui->tree_depth(root, tname, (int)row);
        if (d == -2) {
            /* NOT A TREE IS A DIFFERENT ANSWER FROM NO SUCH ROW, which is the
             * distinction `ui.selected` already rests on: "that is a field" and
             * "nobody is there" must not share a sentence. */
            snprintf(message, sizeof(message), "ui.depth: `%s` is not a tree",
                     tname);
            free(tname);
            qt_raise(message);
            return value_null();
        }
        if (d < 0) {
            snprintf(message, sizeof(message), "ui.depth: `%s` has no row %ld",
                     tname, row);
            free(tname);
            qt_raise(message);
            return value_null();
        }
        free(tname);
        return value_number((double)d);
    }

    if (CALL_IS(expr, tabs)) {
        /* THE CAPTIONS OF A `tabs`, AS A LIST, and it exists because they are
         * otherwise unobservable: `QTabWidget::tabText(int)` takes an argument
         * and `ui.invoke` passes none, so every check about a caption would
         * pass on an implementation that never set one. The `ui.menus` shape
         * for the same reason one widget along. */
        if (argc != 2) {
            qt_raise("ui.tabs expects a window and the tab set's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "tabs") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.tabs expects a window and the tab set's name as "
                         "text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        int n = ui->tab_count(root, which.as.string);
        if (n < 0) {
            /* NAMES WHAT IT LOOKED FOR, because the mistake this catches is
             * naming a window's other container where a `tabs` was meant --
             * and "no tabs" would be a true sentence about the wrong thing. */
            snprintf(message, sizeof(message),
                     "ui.tabs: this window has no tab set called `%s`",
                     which.as.string);
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        /* THE NAME IS COPIED BEFORE THE VALUE GOES, which §0.22 had to learn
         * the hard way: reading `which.as.string` after `value_free(which)` is
         * a use-after-free that presents as a field silently never being set. */
        char *tname = copy_string(which.as.string);
        value_free(win); value_free(which);
        /* AN EMPTY ARRAY FOR A TAB SET WITH NO PAGES, not a refusal -- the
         * `ui.menus` rule: "there are none" is the honest answer to the
         * question that was asked, and a reconcile can legitimately empty one. */
        Value *caps = n ? malloc(sizeof(Value) * (size_t)n) : NULL;
        if (n && !caps) {
            abort();
        }
        for (int i = 0; i < n; i++) {
            char *cap = ui->tab_caption(root, tname, i);
            caps[i] = value_string(cap ? cap : "");
            free(cap);
        }
        free(tname);
        return value_array(caps, (size_t)n);
    }

    if (CALL_IS(expr, menus)) {
        /* ONE ARGUMENT gives the BAR's captions; TWO gives the ENTRIES of the
         * menu at that position -- the same oracle one level in, which closes
         * the case that is structurally worse than a missing separator: an
         * item added to the WRONG menu keeps its name, so nothing else in the
         * fixture can see it. */
        if (argc != 1 && argc != 2) {
            qt_raise("ui.menus expects a window, and optionally which menu's "
                     "entries to read");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(win);
            return value_null();
        }
        if (!qt_window_record(&win, "menus")) {
            value_free(win);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            return value_null();
        }
        int which = -1;
        char *pname = NULL;
        if (argc == 2) {
            Value idx = eval_expr(expr->as.call.args.items[1]);
            if (error_action_pending()) {
                value_free(win);
                value_free(idx);
                return value_null();
            }
            /* A NUMBER IS A POSITION ON THE BAR AND TEXT IS A POPUP'S NAME,
             * which is not an overload for convenience: a `popup` is not on
             * the bar at all, so it HAS no position, and the alternative was a
             * second verb answering the same question about the same thing. */
            if (idx.kind == VALUE_STRING) {
                pname = idx.as.string ? copy_string(idx.as.string) : NULL;
            } else if (idx.kind == VALUE_NUMBER) {
                which = (int)idx.as.num.value;
            } else {
                qt_raise("ui.menus expects the menu's position as a number, or "
                         "a popup menu's name as text");
                value_free(win);
                value_free(idx);
                return value_null();
            }
            value_free(idx);
        }
        value_free(win);
        int n;
        if (pname) {
            n = ui->popup_entry_count(root, pname);
        } else if (which < 0) {
            n = ui->menu_count(root);
        } else {
            n = ui->menu_entry_count(root, which);
        }
        if (n < 0) {
            if (pname) {
                /* NAMES WHAT IT LOOKED FOR, because the mistake this catches
                 * is naming a button or a bar menu's caption where a `popup`
                 * was meant -- and "no menu at position" would be nonsense
                 * about a name. */
                snprintf(message, sizeof(message),
                         "ui.menus: this window has no popup menu called `%s`",
                         pname);
                qt_raise(message);
                free(pname);
            } else if (which < 0) {
                qt_raise("ui.menus: that window has no menu bar to read");
            } else {
                snprintf(message, sizeof(message),
                         "ui.menus: this window has no menu at position %d",
                         which);
                qt_raise(message);
            }
            return value_null();
        }
        /* AN EMPTY ARRAY FOR A WINDOW WITH NO MENUS, not a refusal: a window
         * without a menu bar is ordinary, and "there are none" is the honest
         * answer to the question that was asked. */
        Value *titles = n ? malloc(sizeof(Value) * (size_t)n) : NULL;
        if (n && !titles) {
            abort();
        }
        for (int i = 0; i < n; i++) {
            int is_sep = 0;
            char *t;
            if (pname) {
                t = ui->popup_entry_title(root, pname, i, &is_sep);
            } else if (which < 0) {
                t = ui->menu_title(root, i);
            } else {
                t = ui->menu_entry_title(root, which, i, &is_sep);
            }
            /* A SEPARATOR ANSWERS `unknown`, NOT "". It HAS no caption, where
             * `item x( label: "" )` has an empty one -- the absent/empty
             * distinction this language makes everywhere else, and the only
             * thing that tells a real line from an item that lost its text. */
            titles[i] = is_sep ? value_unknown() : value_string(t ? t : "");
            free(t);
        }
        free(pname);
        return value_array(titles, (size_t)n);
    }

    /* THE APPLICATION'S THEME. One argument SETS it, none READS it back.
     *
     * PER-WIDGET STYLING ALREADY WORKED and this is deliberately not that:
     * `styleSheet` is a Q_PROPERTY of QWidget, so `button go( styleSheet:
     * "..." )` has been reachable since the by-name property route shipped,
     * with no vocabulary of its own. What that route cannot reach is ONE sheet
     * for the whole application, which is what anybody means by a theme -- and
     * Qt resolves the cascade between the two itself, so there is no
     * precedence rule here to invent.
     *
     * IT DOES NOT NEED A DISPLAY and does not open one: the sheet is
     * remembered and applied when a QApplication is constructed. A program
     * therefore sets its theme first and asks `ui.can_display()` after, and
     * the first window is built already themed instead of appearing plain and
     * then changing.
     *
     * THE THEME IS TEXT, NOT A FILE, which is the platform/policy split this
     * tree keeps making: `ui.theme(read({file}"dark.qss"))` composes out of
     * what the language already has, where a file argument would put file
     * resolution, missing-file behaviour and a search path inside a GUI
     * module that has no business owning them. */
    if (CALL_IS(expr, theme)) {
        /* A RECORD IS EVERY BACKEND'S THEME (docs/ui_design.md §7); TEXT IS
         * A Qt STYLESHEET, the `stylesheet` capability, kept for a program
         * that is Qt's on purpose. Reading answers whichever was set last. */
        static Value theme_record;
        static int theme_is_record = 0;
        if (argc > 1) {
            qt_raise("ui.theme takes a theme record (or a Qt stylesheet) to "
                     "set, or nothing to read the current one");
            return value_null();
        }
        if (argc == 0) {
            if (theme_is_record) {
                return value_copy(theme_record);
            }
            char *css = ui->theme_get();
            Value out = value_string(css ? css : "");
            free(css);
            return out;
        }
        Value v = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(v);
            return value_null();
        }
        if (v.kind == VALUE_RECORD) {
            static const char *needed[] = {"bg", "base", "ctl", "hi", "fg",
                                           "faint", "line", "sel", "on_sel",
                                           NULL};
            static const char *allowed[] = {"bg", "base", "ctl", "hi", "fg",
                                            "faint", "line", "sel", "on_sel",
                                            "accent", "arrow", "tick",
                                            "dock_close", "dock_float", "error",
                                            "font_size", NULL};
            size_t n = v.as.record.count;
            char font_text[32];
            const char **names = calloc(n + 1, sizeof(char *));
            const char **vals = calloc(n + 1, sizeof(char *));
            int bad = 0;
            for (size_t i = 0; i < n && !bad; i++) {
                RecordField *f = &v.as.record.fields[i];
                int known = 0;
                for (size_t k = 0; allowed[k]; k++) {
                    if (strcmp(allowed[k], f->name) == 0) {
                        known = 1;
                    }
                }
                if (!known) {
                    const char *near = gb_nearest_word(f->name, allowed);
                    snprintf(message, sizeof(message),
                             "ui.theme: a theme has no `%s`%s%s%s -- its fields "
                             "are bg, base, ctl, hi, fg, faint, line, sel, "
                             "on_sel, and optionally accent, arrow, tick, "
                             "dock_close, dock_float, error and font_size", f->name,
                             near ? " (did you mean `" : "", near ? near : "",
                             near ? "`?)" : "");
                    bad = 1;
                } else if (strcmp(f->name, "font_size") == 0) {
                    /* the application's text size in points (Studio, 2026-12-08:
                       "the other fonts in the application seem a bit small"),
                       a part with a font of its own keeping it */
                    double pt = f->value && f->value->kind == VALUE_NUMBER ? f->value->as.num.value : -1;
                    if (!(pt >= 4 && pt <= 96)) {
                        snprintf(message, sizeof(message),
                                 "ui.theme: `font_size` is the application's text size in points, "
                                 "a number from 4 to 96");
                        bad = 1;
                    } else {
                        snprintf(font_text, sizeof font_text, "%g", pt);
                        names[i] = f->name;
                        vals[i] = font_text;
                    }
                } else if (!f->value || f->value->kind != VALUE_STRING) {
                    snprintf(message, sizeof(message),
                             "ui.theme: `%s` must be text", f->name);
                    bad = 1;
                } else {
                    names[i] = f->name;
                    vals[i] = f->value->as.string;
                }
            }
            for (size_t k = 0; needed[k] && !bad; k++) {
                if (!record_find(&v, needed[k])) {
                    snprintf(message, sizeof(message),
                             "ui.theme: the theme has no `%s` -- a theme says "
                             "all of bg, base, ctl, hi, fg, faint, line, sel "
                             "and on_sel", needed[k]);
                    bad = 1;
                }
            }
            err[0] = '\0';
            if (!bad && !ui->theme_record(names, vals, n, err, sizeof(err))) {
                snprintf(message, sizeof(message), "ui.theme: %s",
                         err[0] ? err : "that theme was refused");
                bad = 1;
            }
            free(names);
            free(vals);
            if (bad) {
                value_free(v);
                qt_raise(message);
                return value_null();
            }
            if (theme_is_record) {
                value_free(theme_record);
            }
            theme_record = v;
            theme_is_record = 1;
            return value_bool(1);
        }
        if (v.kind != VALUE_STRING) {
            qt_raise("ui.theme expects a theme record, or a Qt stylesheet as "
                     "text");
            value_free(v);
            return value_null();
        }
        /* THE EMPTY TEXT IS A CLEAR, and every backend's: it is how a program
         * says "no theme of mine" after a record, so it cannot need the group
         * a stylesheet does (Studio died at launch with `stylesheet` withheld,
         * 2026-11-18). */
        if (string_length(v.as.string) > 0 && !ui_has("stylesheet")) {
            value_free(v);
            ui_group_unavailable("ui.theme with a stylesheet (a theme record is "
                                 "every backend's)", "stylesheet");
            return value_unknown();
        }
        err[0] = '\0';
        int ok = ui->theme_set(v.as.string, err, sizeof(err));
        value_free(v);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.theme: %s",
                     err[0] ? err : "that stylesheet was refused");
            qt_raise(message);
            return value_null();
        }
        if (theme_is_record) {
            value_free(theme_record);
            theme_is_record = 0;
        }
        return value_bool(1);
    }

    /* `ui.refresh(win, table)` -- SHOW THE LIST AS IT IS NOW.
     *
     * MEASURED, AND IT WAS A GAP RATHER THAN A LIMIT: a `table to show`
     * captured its subject when the window opened and NEVER FOLLOWED IT, so
     * appending to the list left `rowCount` at its old value and a program had
     * no way to say otherwise. For a game that is awkward; for anything
     * list-driven -- orders arriving, a search result, a filtered view -- it
     * is fatal, and Studio's file tree is exactly that shape.
     *
     * IT IS THE SYMMETRIC HALF OF `ui.subject`, which is what settled the
     * design: §2.2's watcher pair could not do write-back, so a record is read
     * from the widgets AT THE MOMENT ASKED. This is the same principle the
     * other way -- the list is read from the frame AT THE MOMENT ASKED, with
     * nothing tracked in between, so no change can be missed.
     *
     * THE CAPTURED RECORD IS UPDATED TOO. A later `ui.subject` folds the
     * widgets back over what the form captured at open, and leaving that stale
     * would make a refreshed table fold into the OLD list -- a plausible
     * record built from two different moments. */
    /* `ui.options(win, part, list)` -- a `choice`'S LIST, FROM DATA.
     *
     * The same principle as `ui.refresh` one widget along: the list is read AT
     * THE MOMENT ASKED, nothing tracked in between. Here it is passed rather
     * than named, because a choice has no declared subject to re-read -- which
     * is the honest difference: a table says `to show lines` and a choice does
     * not say anything.
     *
     * CLEARING RESETS THE SELECTION and that is deliberate: a list that has
     * changed may not contain what was chosen, and keeping an index into a
     * list that has moved is how a form comes to report a value nobody picked.
     * A program that wants the old choice back asks for it with `ui.write`,
     * which refuses one that is not in the new list. */
    if (CALL_IS(expr, options)) {
        if (argc != 3) {
            qt_raise("ui.options expects a window, a part's name and a list");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value list = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        if (!qt_window_record(&win, "options") || which.kind != VALUE_STRING ||
            list.kind != VALUE_ARRAY) {
            if (!error_action_pending()) {
                qt_raise("ui.options expects a window, the part's name as text "
                         "and a list");
            }
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        if (!qt_fill_choice(root, which.as.string, &list, "ui.options")) {
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        size_t n = list.as.array.store ? list.as.array.store->count : 0;
        value_free(win); value_free(which); value_free(list);
        return value_number((double)n);
    }

    if (CALL_IS(expr, refresh)) {
        /* A THIRD ARGUMENT IS A CONTAINER'S CHILDREN (§0.27), which is one
         * verb taking either rather than a second verb asking the same
         * question about a different word -- the rule §0.11 took when this
         * verb learned to serve a form as well as a table. Two arguments:
         * re-show what a table or a form already has. Three: reconcile a
         * named container's children against the record. */
        if (argc != 2 && argc != 3) {
            qt_raise("ui.refresh expects a window and the table's name, and "
                     "optionally a container's items to reconcile");
            return value_null();
        }
        if (argc == 3) {
            Value win = eval_expr(expr->as.call.args.items[0]);
            Value which = eval_expr(expr->as.call.args.items[1]);
            Value items = eval_expr(expr->as.call.args.items[2]);
            if (error_action_pending()) {
                value_free(win); value_free(which); value_free(items);
                return value_null();
            }
            if (!qt_window_record(&win, "refresh") ||
                which.kind != VALUE_STRING || items.kind != VALUE_ARRAY) {
                if (!error_action_pending()) {
                    qt_raise("ui.refresh expects a window, a container's name "
                             "as text, and its items as an array");
                }
                value_free(win); value_free(which); value_free(items);
                return value_null();
            }
            const char *wname = qt_record_text(&win, "name");
            void *root = wname ? qt_window_find(wname) : NULL;
            if (!root) {
                snprintf(message, sizeof(message), "window `%s` is not open",
                         wname ? wname : "");
                qt_raise(message);
                value_free(win); value_free(which); value_free(items);
                return value_null();
            }
            message[0] = '\0';
            ui_group_walk(&items, wname, message, sizeof(message));
            ui_group_said(wname, message);
            char cerr[QT_ERRBUF];
            cerr[0] = '\0';
            void *container = ui->container_node(root, which.as.string, cerr,
                                                   sizeof(cerr));
            if (!container) {
                snprintf(message, sizeof(message), "ui.refresh: %s",
                         cerr[0] ? cerr : "that container cannot be found");
                qt_raise(message);
                value_free(win); value_free(which); value_free(items);
                return value_null();
            }
            int placed = 0;
            RecordField *wi = record_find(&win, "items");
            Value *window_items = (wi && wi->value &&
                                   wi->value->kind == VALUE_ARRAY)
                                      ? wi->value : NULL;
            int ok = qt_reconcile_children(root, container, &items,
                                           window_items, &placed);
            value_free(win); value_free(which); value_free(items);
            if (!ok) {
                return value_null();
            }
            return value_number((double)placed);
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "refresh") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.refresh expects a window and the table's name as "
                         "text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        RecordField *items = record_find(&win, "items");
        Value *table = (root && items && items->value &&
                        items->value->kind == VALUE_ARRAY)
                           ? qt_find_table(items->value, which.as.string)
                           : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        /* A TABLE'S NAME **OR** A FORM'S SUBJECT, because a form HAS no name
         * -- §0.6 refused one both ways, a form's parts being addressed by
         * their own names where a table shows many rows. So the one thing a
         * form can be addressed by is the subject it declares, and this verb
         * accepts either rather than growing a second one.
         *
         * AN AMBIGUITY IS REFUSED AND NOT RESOLVED. A table called `orders`
         * beside a form `to edit orders` is a window where the word means two
         * things, and picking one silently is how a program refreshes
         * something other than what the author named. */
        int subject_nodes = 0;
        if (items && items->value && items->value->kind == VALUE_ARRAY) {
            Value *probe = qt_subject_slot(which.as.string);
            int drawn_probe = 0;
            (void)probe; (void)drawn_probe;
            subject_nodes = qt_count_subject(items->value, which.as.string);
        }
        if (table && subject_nodes > 0) {
            snprintf(message, sizeof(message),
                     "ui.refresh: window `%s` has both a table named `%s` and "
                     "%d part(s) bound to a subject called `%s`, so the name "
                     "means two things here -- rename one",
                     wname ? wname : "", which.as.string, subject_nodes,
                     which.as.string);
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        if (!table && subject_nodes == 0) {
            snprintf(message, sizeof(message),
                     "ui.refresh: window `%s` declares no table named `%s` and "
                     "nothing bound to a subject of that name",
                     wname ? wname : "", which.as.string);
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        const char *subject = table ? qt_record_text(table, "subject") : NULL;
        if (table && !subject) {
            snprintf(message, sizeof(message),
                     "ui.refresh: table `%s` is bound to nothing to refresh "
                     "from", which.as.string);
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        /* THE SAME NON-RAISING WALK `ui.open` USES, so the sentence about a
         * missing subject is the one an author has already met. */
        const char *from = table ? subject : which.as.string;
        Value *slot = qt_subject_slot(from);
        if (!slot) {
            snprintf(message, sizeof(message),
                     "ui.refresh: `%s` is not in scope here -- it is read from "
                     "the frame that calls ui.refresh, as ui.open reads it from "
                     "the frame that calls that", from);
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        /* THE KIND IS CHECKED WHERE IT IS KNOWN. A table-by-name needs a
         * list; a subject may fill a form (a record) or a table (a list) and
         * the walker checks each against the node it found, so the sentence
         * names which of the two was wanted. */
        if (table && slot->kind != VALUE_ARRAY) {
            snprintf(message, sizeof(message),
                     "ui.refresh: `%s` needs a list of records, and it holds %s",
                     subject, value_kind_name(slot->kind));
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        int drawn = 0;
        if (table) {
            /* BY NAME, A TABLE **OR** A TREE. `qt_find_table` answers either
             * (§0.28), so the populate has to pick the matching door -- and
             * the word is the only thing that can say, since both are named
             * containers carrying a subject. Handing a tree to the table's
             * populate is what the first draft did, and `gb_qt_table_size`
             * refused it with "`files` is not a table here": a true sentence
             * naming the wrong thing, from one word further up. */
            const char *tword = qt_record_text(table, "word");
            int ok = (tword && strcmp(tword, "tree") == 0)
                         ? qt_populate_tree(root, table, slot, wname ? wname : "")
                         : qt_populate_table(root, table, slot, wname ? wname : "");
            if (!ok) {
                value_free(win); value_free(which);
                return value_null();
            }
            drawn = (int)(slot->as.array.store ? slot->as.array.store->count : 0);
        } else {
            int found = 0;
            if (!qt_reshow_subject(root, items->value, which.as.string, slot,
                                   wname ? wname : "", &drawn, &found)) {
                value_free(win); value_free(which);
                return value_null();
            }
        }
        /* AND THE CAPTURE MOVES WITH IT. */
        QtOpenWindow *entry = wname ? qt_window_entry(wname) : NULL;
        for (size_t i = 0; entry && i < entry->binding_count; i++) {
            if (strcmp(entry->bindings[i].subject, from) == 0) {
                value_free(entry->bindings[i].record);
                entry->bindings[i].record = value_copy(*slot);
                break;
            }
        }
        value_free(win); value_free(which);
        return value_number((double)drawn);
    }

    /* WHAT IS ACTUALLY HIGHLIGHTING THIS EDITOR -- the oracle, answering a
     * record so that each of the three things it witnesses is separable.
     *
     * `unknown` RATHER THAN A RECORD OF EMPTIES when nothing is applied,
     * because "no highlighting" and "highlighting with no name" are different
     * claims, and the first is an ordinary state: a `source` with no
     * `language:` is a perfectly good plain code editor.
     *
     * WHY A VERB AND NOT A PROPERTY: a highlighter is an object attached to a
     * document, so the by-name route has nothing to read. And why it answers
     * the FILE as well as the name -- a definition the user installed in their
     * own home SHADOWS the one we ship and reports the identical name
     * (measured, 7 ranges against 8), so the name alone cannot witness which
     * file was used. That precedence is deliberate, being the rule `load`
     * already follows; what would not be acceptable is being unable to see
     * it. */
    if (CALL_IS(expr, highlighting)) {
        if (argc != 2) {
            qt_raise("ui.highlighting expects a window and a part's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "highlighting") ||
            which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.highlighting expects a window and the part's "
                         "name as text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        char *lang = ui->highlight_language(root, which.as.string);
        if (!lang) {
            value_free(win); value_free(which);
            return value_unknown();
        }
        char *file = ui->highlight_file(root, which.as.string);
        char *theme = ui->highlight_theme(root, which.as.string);
        Value out = value_record(NULL, 0);
        record_set(&out, "language", value_string(lang));
        record_set(&out, "file", value_string(file ? file : ""));
        /* The theme's own name, read from the highlighter (§0.38 D1): "dark"
         * and "light" answer the theme they resolved to. */
        record_set(&out, "theme", theme ? value_string(theme) : value_unknown());
        free(lang);
        free(file);
        free(theme);
        value_free(win); value_free(which);
        return out;
    }

    /* ---- DIALOGS (§0.15) --------------------------------------------------
     *
     * A DIALOG HANGS OFF A WINDOW, which is why each takes one: Qt centres the
     * box on it and treats it as modal to that window, and a box parented to
     * nothing appears wherever the platform feels like putting it.
     *
     * THE NESTED EVENT LOOP IS THE WHOLE HAZARD AND IT WAS PRICED BEFORE ANY
     * DIALOG EXISTED. §5.1 ruled out direction B on exactly this case --
     * gBASIC's own poll does not run for the dialog's life, measured at a
     * 651ms gap over a 600ms dialog, which is a webserver answering nothing --
     * while direction A serves the sources throughout. So a `timer`, a
     * webserver and an actor mailbox all keep running while a box is up, and
     * that is asserted through the interpreter rather than taken on trust.
     */
    if (CALL_IS(expr, inform) || CALL_IS(expr, confirm)) {
        int asking = CALL_IS(expr, confirm);
        if (argc != 2) {
            snprintf(message, sizeof(message),
                     "ui.%s expects a window and a message", verb);
            qt_raise(message);
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value text = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(text);
            return value_null();
        }
        if (!qt_window_record(&win, verb) || text.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                snprintf(message, sizeof(message),
                         "ui.%s expects a window and the message as text", verb);
                qt_raise(message);
            }
            value_free(win); value_free(text);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            /* A BOX NEEDS A WINDOW TO HANG OFF, so "window `x` is not open" is
             * usually the fact to act on -- but NOT when the reason it is not
             * open is that there is no display, which is the commonest way to
             * arrive here and the one case where that sentence names the wrong
             * cause. This tree has recorded that class five times; it costs
             * three lines to avoid. */
            if (!ui->can_display()) {
                snprintf(message, sizeof(message),
                         "no display is available, so ui.%s has no window to "
                         "put a dialog on. Guard with ui.can_display()", verb);
            } else {
                snprintf(message, sizeof(message), "window `%s` is not open",
                         wname ? wname : "");
            }
            qt_raise(message);
            value_free(win); value_free(text);
            return value_null();
        }
        err[0] = '\0';
        int answered = 0;
        int ok = asking
            ? ui->confirm(root, text.as.string, &answered, err, sizeof(err))
            : ui->inform(root, text.as.string, err, sizeof(err));
        if (!ok) {
            snprintf(message, sizeof(message), "ui.%s: %s", verb,
                     err[0] ? err : "the dialog could not be shown");
            qt_raise(message);
            value_free(win); value_free(text);
            return value_null();
        }
        value_free(win); value_free(text);
        /* A BOOLEAN, NOT A BUTTON CODE. Two buttons is the whole of what
         * `confirm` offers; anything richer is a window shown modally, which
         * is a different thing with a layout of its own. */
        return asking ? value_bool(answered) : value_bool(1);
    }

    /* THE PICKERS (docs/ui_widgets_1_0.md §3 #15, #16; the `pickers`
     * group): `ui.choose_color(win[, start])` answers a colour as
     * "#rrggbb", `ui.choose_font(win[, start])` a font as
     * `{ family, size, bold, italic }` (size in points), or `unknown` when
     * cancelled. A start is a colour's text, or a font record whose fields
     * are each optional. A backend without the group (a terminal) answers
     * unknown and says so once, before here. */
    if (CALL_IS(expr, choose_color) || CALL_IS(expr, choose_font)) {
        int font = CALL_IS(expr, choose_font);
        if (argc != 1 && argc != 2) {
            snprintf(message, sizeof(message), "ui.%s expects a window and optionally the %s to start at",
                     verb, font ? "font" : "colour");
            qt_raise(message);
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value start = argc == 2 ? eval_expr(expr->as.call.args.items[1]) : value_null();
        if (error_action_pending()) {
            value_free(win); value_free(start);
            return value_null();
        }
        const char *wname = qt_window_record(&win, verb) ? qt_record_text(&win, "name") : NULL;
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            if (!error_action_pending()) {
                snprintf(message, sizeof(message), "window `%s` is not open", wname ? wname : "");
                qt_raise(message);
            }
            value_free(win); value_free(start);
            return value_null();
        }
        const char *why = NULL;
        const char *family = NULL;
        double size = 0;
        int bold = 0, italic = 0;
        if (!font && start.kind != VALUE_NULL) {
            const char *c = start.kind == VALUE_STRING ? start.as.string : NULL;
            int ok = c && strlen(c) == 7 && c[0] == '#';
            for (int i = 1; ok && i < 7; i++) {
                ok = isxdigit((unsigned char)c[i]) != 0;
            }
            if (!ok) {
                why = "ui.choose_color starts at a colour written #rrggbb";
            }
        } else if (font && start.kind != VALUE_NULL) {
            if (start.kind != VALUE_RECORD) {
                why = "ui.choose_font starts at a font record, { family, size, bold, italic }";
            } else {
                for (size_t i = 0; i < start.as.record.count && !why; i++) {
                    RecordField *f = &start.as.record.fields[i];
                    if (strcmp(f->name, "family") == 0 && f->value->kind == VALUE_STRING) {
                        family = f->value->as.string;
                    } else if (strcmp(f->name, "size") == 0 && f->value->kind == VALUE_NUMBER &&
                               f->value->as.num.value > 0) {
                        size = f->value->as.num.value;
                    } else if (strcmp(f->name, "bold") == 0 && f->value->kind == VALUE_BOOL) {
                        bold = f->value->as.boolean;
                    } else if (strcmp(f->name, "italic") == 0 && f->value->kind == VALUE_BOOL) {
                        italic = f->value->as.boolean;
                    } else {
                        why = "ui.choose_font: a font is { family: text, size: points above 0, "
                              "bold: true or false, italic: true or false }";
                    }
                }
            }
        }
        if (why) {
            qt_raise(why);
            value_free(win); value_free(start);
            return value_null();
        }
        err[0] = '\0';
        int cancelled = 0;
        Value out = value_null();
        if (!font) {
            char *got = ui->choose_color(root, start.kind == VALUE_STRING ? start.as.string : NULL,
                                         &cancelled, err, sizeof(err));
            if (got) {
                out = value_string(got);
                free(got);
            }
        } else {
            char *fam = NULL;
            double sz = 0;
            int b = 0, it = 0;
            if (ui->choose_font(root, family, size, bold, italic, &fam, &sz, &b, &it, &cancelled,
                                err, sizeof(err))) {
                out = value_record(NULL, 0);
                record_set(&out, "family", value_string(fam ? fam : ""));
                record_set(&out, "size", value_number(sz));
                record_set(&out, "bold", value_bool(b));
                record_set(&out, "italic", value_bool(it));
            }
            free(fam);
        }
        value_free(win); value_free(start);
        if (out.kind != VALUE_NULL) {
            return out;
        }
        if (cancelled || error_action_pending()) {
            return value_unknown();
        }
        snprintf(message, sizeof(message), "ui.%s: %s", verb, err[0] ? err : "the dialog could not be shown");
        qt_raise(message);
        return value_null();
    }

    /* A NOTICE (docs/ui_widgets_1_0.md §3 #17): `text` at the window's foot
     * for `seconds` (3 when not said), nothing stopped for it and nothing to
     * answer; a second replaces the first. `ui.read(win, its name, "notice")`
     * answers the one showing, "" once it has gone. */
    if (CALL_IS(expr, notify)) {
        if (argc != 2 && argc != 3) {
            qt_raise("ui.notify expects a window, the text, and optionally how many seconds it shows");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value text = eval_expr(expr->as.call.args.items[1]);
        Value secs = argc == 3 ? eval_expr(expr->as.call.args.items[2]) : value_number(3);
        if (error_action_pending()) {
            value_free(win); value_free(text); value_free(secs);
            return value_null();
        }
        if (secs.kind != VALUE_NUMBER || !(secs.as.num.value > 0) || secs.as.num.value > 3600) {
            qt_raise("ui.notify: how long it shows is a number of seconds, above 0 and at most 3600");
            value_free(win); value_free(text); value_free(secs);
            return value_null();
        }
        const char *wname = qt_window_record(&win, "notify") ? qt_record_text(&win, "name") : NULL;
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            if (!error_action_pending()) {
                snprintf(message, sizeof(message), "window `%s` is not open", wname ? wname : "");
                qt_raise(message);
            }
            value_free(win); value_free(text); value_free(secs);
            return value_null();
        }
        Value shown = builtin_string_value(text);
        err[0] = '\0';
        int ok = !error_action_pending() &&
                 ui->notify(root, shown.kind == VALUE_STRING ? shown.as.string : "",
                            secs.as.num.value, err, sizeof(err));
        value_free(shown);
        value_free(win); value_free(secs);
        if (!ok) {
            if (!error_action_pending()) {
                snprintf(message, sizeof(message), "ui.notify: %s", err[0] ? err : "it could not be shown");
                qt_raise(message);
            }
            return value_null();
        }
        return value_bool(1);
    }

    /* ASK FOR A TEXT (docs/ui_widgets_1_0.md §3 #14): a box with the prompt
     * and a line, OK and Cancel; the text, or `unknown` when cancelled (as a
     * chooser's cancel answers). A third argument is the text the line starts
     * with, rendered as `print` renders it. `ui.answer` answers it from the
     * program: a text puts that in and accepts, `false` cancels. */
    if (CALL_IS(expr, ask)) {
        if (argc != 2 && argc != 3) {
            qt_raise("ui.ask expects a window, a prompt, and optionally the text to start with");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value prompt = eval_expr(expr->as.call.args.items[1]);
        Value start = argc == 3 ? eval_expr(expr->as.call.args.items[2]) : value_string("");
        if (error_action_pending()) {
            value_free(win); value_free(prompt); value_free(start);
            return value_null();
        }
        if (!qt_window_record(&win, "ask") || prompt.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.ask expects a window and the prompt as text");
            }
            value_free(win); value_free(prompt); value_free(start);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            if (!ui->can_display()) {
                snprintf(message, sizeof(message),
                         "no display is available, so ui.ask has no window to put a dialog on. "
                         "Guard with ui.can_display()");
            } else {
                snprintf(message, sizeof(message), "window `%s` is not open", wname ? wname : "");
            }
            qt_raise(message);
            value_free(win); value_free(prompt); value_free(start);
            return value_null();
        }
        Value shown = start.kind == VALUE_NULL ? value_string("") : builtin_string_value(start);
        err[0] = '\0';
        int cancelled = 0;
        char *got = error_action_pending() ? NULL
                  : ui->ask(root, prompt.as.string, shown.kind == VALUE_STRING ? shown.as.string : "",
                            &cancelled, err, sizeof(err));
        value_free(shown);
        value_free(win); value_free(prompt);
        if (!got) {
            if (cancelled || error_action_pending()) {
                return value_unknown();
            }
            snprintf(message, sizeof(message), "ui.ask: %s", err[0] ? err : "the dialog could not be shown");
            qt_raise(message);
            return value_null();
        }
        Value out = value_string(got);
        free(got);
        return out;
    }

    /* ANSWER THE DIALOG THAT IS OPEN, from the program rather than a person.
     * Not a test hook, though it is what lets a suite drive one without a
     * human: a dialog that times out, one dismissed because the data under it
     * changed, and an unattended run all need it -- and `ui.invoke` is already
     * here on the same argument. It is only reachable from a `watch` body or a
     * handler, because that is the only code that runs while a box is up. */
    if (CALL_IS(expr, answer)) {
        if (argc != 1) {
            qt_raise("ui.answer expects one value -- true or false for a message box, or a path for a file chooser");
            return value_null();
        }
        Value v = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(v);
            return value_null();
        }
        /* A PATH ANSWERS A CHOOSER, because that dialog's answer is not yes
         * or no. The two kinds are told apart by the BACKEND rather than here,
         * so each refusal can name which dialog is actually open -- `true` on
         * a chooser does not say which file, and a path on a message box is
         * not one of its two buttons. Both are sentences rather than guesses.
         */
        /* A PATH MAY ARRIVE AS A REFERENCE here too, for the reason the
         * chooser's own options do: `{dir}` is what `temp_dir()` answers and
         * `{file}` is what an author holds after choosing one, so refusing
         * them would make the obvious spelling the wrong one. */
        /* A FONT RECORD ANSWERS A FONT CHOOSER (§3 #16); a field left out
           keeps what it shows */
        if (v.kind == VALUE_RECORD) {
            const char *family = NULL;
            double size = 0;
            int bold = -1, italic = -1;
            for (size_t i = 0; i < v.as.record.count; i++) {
                RecordField *f = &v.as.record.fields[i];
                if (strcmp(f->name, "family") == 0 && f->value->kind == VALUE_STRING) {
                    family = f->value->as.string;
                } else if (strcmp(f->name, "size") == 0 && f->value->kind == VALUE_NUMBER) {
                    size = f->value->as.num.value;
                } else if (strcmp(f->name, "bold") == 0 && f->value->kind == VALUE_BOOL) {
                    bold = f->value->as.boolean;
                } else if (strcmp(f->name, "italic") == 0 && f->value->kind == VALUE_BOOL) {
                    italic = f->value->as.boolean;
                }
            }
            err[0] = '\0';
            int fok = ui->answer_font(family, size, bold, italic, err, sizeof(err));
            value_free(v);
            if (!fok) {
                snprintf(message, sizeof(message), "ui.answer: %s",
                         err[0] ? err : "the dialog could not be answered");
                qt_raise(message);
                return value_null();
            }
            return value_bool(1);
        }
        const char *given = NULL;
        if (v.kind == VALUE_STRING)    { given = v.as.string; }
        else if (v.kind == VALUE_FILE) { given = v.as.file_path; }
        else if (v.kind == VALUE_DIR)  { given = v.as.dir_path; }
        if (given) {
            err[0] = '\0';
            int pok = ui->answer_path(given, err, sizeof(err));
            value_free(v);
            if (!pok) {
                snprintf(message, sizeof(message), "ui.answer: %s",
                         err[0] ? err : "the dialog could not be answered");
                qt_raise(message);
                return value_null();
            }
            return value_bool(1);
        }
        /* `value_truthy` REPORTS A REFUSAL rather than guessing: gBASIC
         * raises on `not unknown` and friends, so a value that has no truth
         * must say so here instead of being silently read as `false` -- which
         * on a confirm would be the safe answer by accident rather than by
         * decision. */
        int refused = 0;
        int yes = value_truthy(v, &refused);
        value_free(v);
        if (refused || error_action_pending()) {
            if (!error_action_pending()) {
                qt_raise("ui.answer expects true or false, or a path for a file chooser");
            }
            return value_null();
        }
        err[0] = '\0';
        if (!ui->answer(yes, err, sizeof(err))) {
            snprintf(message, sizeof(message), "ui.answer: %s",
                     err[0] ? err : "the dialog could not be answered");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* ---- A FILE CHOOSER (§0.16) -------------------------------------------
     *
     * THREE VERBS, NOT ONE WITH A MODE, because they ask three different
     * questions -- "which existing file?", "what shall I call it?", "which
     * folder?" -- which is also how Qt splits them, and which lets each one
     * refuse the options that mean nothing to it rather than ignore them.
     *
     * `ui.open_file` WAS REJECTED AS A NAME: it reads as though it opens the
     * file, and `f = ui.open_file(app)` looks like it answers contents or a
     * handle. These verbs CHOOSE; the program does the reading.
     *
     * THE ANSWER IS TEXT, and that was a decision rather than the easy route.
     * `{file}` and `{dir}` both accept a path that is not there (measured), so
     * a typed answer was available -- but three sibling verbs would then answer
     * TWO kinds, and the rule this backend already follows is that a kind comes
     * from the DECLARATION and not from Qt (§0.5: a widget holds text, so
     * folding back blindly turns `{ id: 42 }` into `{ id: "42" }`). A chooser
     * has no declaration to read a kind from, and what Qt holds is a path. So
     * text, and `{file}ui.choose_file(app)` where a typed value is wanted --
     * one inline modifier, which is the spelling 0.5.0 added for exactly this.
     *
     * CANCELLING ANSWERS `unknown`, NEVER "". The empty string is a plausible
     * wrong answer: `if path = "" then` happens to work while
     * `read({file}path)` does not, so an author who forgot to check gets a
     * puzzle instead of a raise. `unknown` is what `ui.selected` already
     * answers for "nothing is chosen" and what `ui.highlighting` answers for
     * "no definition", and `if path then` on it RAISES, which is loud. */
    if (CALL_IS(expr, choose_file) || CALL_IS(expr, choose_save) ||
        CALL_IS(expr, choose_folder)) {
        int kind = GB_UI_PICK_OPEN;
        if (CALL_IS(expr, choose_save))   { kind = GB_UI_PICK_SAVE; }
        if (CALL_IS(expr, choose_folder)) { kind = GB_UI_PICK_FOLDER; }
        if (argc < 1 || argc > 2) {
            snprintf(message, sizeof(message),
                     "ui.%s expects a window, and optionally a record of "
                     "options", verb);
            qt_raise(message);
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value opts = value_null();
        if (argc == 2) {
            opts = eval_expr(expr->as.call.args.items[1]);
        }
        if (error_action_pending()) {
            value_free(win); value_free(opts);
            return value_null();
        }
        if (!qt_window_record(&win, verb)) {
            value_free(win); value_free(opts);
            return value_null();
        }
        if (argc == 2 && opts.kind != VALUE_RECORD) {
            snprintf(message, sizeof(message),
                     "ui.%s expects its options as a record -- "
                     "`ui.%s(app, { title: \"Open\" })`", verb, verb);
            qt_raise(message);
            value_free(win); value_free(opts);
            return value_null();
        }
        /* THE OPTION SET IS CLOSED AND REFUSED BY NAME, which is the rule this
         * backend follows everywhere a vocabulary can be closed -- and here it
         * can, there being four options rather than the 75 properties a
         * QPushButton exposes. An ignored misspelling is a chooser that opens
         * in the wrong folder, with the wrong filter, and says nothing. */
        static const char *const pick_opts[] = {
            "title", "folder", "name", "filter", NULL
        };
        const char *title = NULL, *folder = NULL, *pname = NULL;
        char filter[1024];
        filter[0] = '\0';
        if (argc == 2) {
            for (size_t i = 0; i < opts.as.record.count; i++) {
                RecordField *f = &opts.as.record.fields[i];
                const char *fname = f->name ? f->name : "";
                int known = 0;
                for (size_t k = 0; pick_opts[k]; k++) {
                    if (strcmp(pick_opts[k], fname) == 0) { known = 1; break; }
                }
                if (!known) {
                    const char *near = gb_nearest_word(fname, pick_opts);
                    if (near) {
                        snprintf(message, sizeof(message),
                                 "ui.%s does not know the option `%s` -- did "
                                 "you mean `%s`?", verb, fname, near);
                    } else {
                        snprintf(message, sizeof(message),
                                 "ui.%s does not know the option `%s`. It "
                                 "takes title, folder, name and filter", verb,
                                 fname);
                    }
                    qt_raise(message);
                    value_free(win); value_free(opts);
                    return value_null();
                }
                /* TWO OPTIONS MEAN NOTHING TO A FOLDER CHOOSER and Qt would
                 * IGNORE both, which is the silent-no-op this module refuses
                 * elsewhere: a folder has no name filter, and `folder:` is
                 * already how you say where to start, so a second spelling
                 * would be two ways to say one thing. */
                if (kind == GB_UI_PICK_FOLDER &&
                    (strcmp(fname, "filter") == 0 ||
                     strcmp(fname, "name") == 0)) {
                    snprintf(message, sizeof(message),
                             "ui.choose_folder has no use for `%s` -- a folder "
                             "has no name filter, and `folder:` is where it "
                             "starts", fname);
                    qt_raise(message);
                    value_free(win); value_free(opts);
                    return value_null();
                }
                if (strcmp(fname, "filter") == 0) {
                    /* TEXT OR A LIST. The list is joined with Qt's own `;;`
                     * HERE rather than being the author's problem -- two
                     * semicolons meaning "or" is a Qt-ism nobody should have
                     * to know, and a single string passes through so somebody
                     * who does know it loses nothing. */
                    if (f->value && f->value->kind == VALUE_STRING) {
                        snprintf(filter, sizeof(filter), "%s",
                                 f->value->as.string);
                    } else if (f->value && f->value->kind == VALUE_ARRAY) {
                        size_t used = 0;
                        for (size_t e = 0; e < f->value->as.array.store->count; e++) {
                            Value *el = &f->value->as.array.store->items[e];
                            if (el->kind != VALUE_STRING) {
                                snprintf(message, sizeof(message),
                                         "ui.%s expects every filter to be "
                                         "text, like \"Programs (*.bas)\"",
                                         verb);
                                qt_raise(message);
                                value_free(win); value_free(opts);
                                return value_null();
                            }
                            int wrote = snprintf(filter + used,
                                                 sizeof(filter) - used, "%s%s",
                                                 used ? ";;" : "",
                                                 el->as.string);
                            if (wrote < 0 ||
                                (size_t)wrote >= sizeof(filter) - used) {
                                break;
                            }
                            used += (size_t)wrote;
                        }
                    } else {
                        snprintf(message, sizeof(message),
                                 "ui.%s expects `filter` as text or a list of "
                                 "text, like \"Programs (*.bas)\"", verb);
                        qt_raise(message);
                        value_free(win); value_free(opts);
                        return value_null();
                    }
                    continue;
                }
                /* A PATH MAY ARRIVE AS A REFERENCE, which was a gap rather
                 * than a rule and the cookbook found it: `temp_dir()` answers
                 * a `{dir}`, so the most natural `folder:` there is was
                 * refused as "not text". Every path builtin in this language
                 * already takes a string, a `{file}` or a `{dir}` alike, and a
                 * GUI module is the wrong place to be stricter. `title` is
                 * prose and stays text. */
                const char *as_path = NULL;
                if (f->value) {
                    if (f->value->kind == VALUE_STRING) {
                        as_path = f->value->as.string;
                    } else if (f->value->kind == VALUE_FILE) {
                        as_path = f->value->as.file_path;
                    } else if (f->value->kind == VALUE_DIR) {
                        as_path = f->value->as.dir_path;
                    }
                }
                if (strcmp(fname, "title") == 0 &&
                    (!f->value || f->value->kind != VALUE_STRING)) {
                    snprintf(message, sizeof(message),
                             "ui.%s expects `title` as text", verb);
                    qt_raise(message);
                    value_free(win); value_free(opts);
                    return value_null();
                }
                if (!as_path) {
                    snprintf(message, sizeof(message),
                             "ui.%s expects `%s` as text, a {file} or a {dir}",
                             verb, fname);
                    qt_raise(message);
                    value_free(win); value_free(opts);
                    return value_null();
                }
                if (strcmp(fname, "title") == 0)  { title = as_path; }
                if (strcmp(fname, "folder") == 0) { folder = as_path; }
                if (strcmp(fname, "name") == 0)   { pname = as_path; }
            }
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            /* THE DISPLAY, NOT THE WINDOW, when that is the real cause -- the
             * correction §0.15 records, made once and then applied rather than
             * rediscovered. */
            if (!ui->can_display()) {
                snprintf(message, sizeof(message),
                         "no display is available, so ui.%s has no window to "
                         "put a chooser on. Guard with ui.can_display()", verb);
            } else {
                snprintf(message, sizeof(message), "window `%s` is not open",
                         wname ? wname : "");
            }
            qt_raise(message);
            value_free(win); value_free(opts);
            return value_null();
        }
        err[0] = '\0';
        int cancelled = 0;
        char *path = ui->choose(root, kind, title, folder, pname,
                                  filter[0] ? filter : NULL, &cancelled, err,
                                  sizeof(err));
        value_free(win); value_free(opts);
        if (!path) {
            if (cancelled) {
                return value_unknown();
            }
            snprintf(message, sizeof(message), "ui.%s: %s", verb,
                     err[0] ? err : "the chooser could not be shown");
            qt_raise(message);
            return value_null();
        }
        Value out = value_string(path);
        free(path);
        return out;
    }

    /* `ui.dialog()` -- WHAT IS OPEN, so a program driving its own dialogs is
     * not driving blind.
     *
     * BUILT BEFORE THE FIXTURE, which is the discipline §0.8 arrived at the
     * hard way: `title:` and `filter:` would otherwise be accepted and
     * unobservable, which is the hole a leaf's `label:` sat in for four
     * increments while every check passed. It is not a test hook for the same
     * reason `ui.highlighting` is not -- being unable to see what landed is
     * being unable to tell an option that worked from one that did nothing. */
    if (CALL_IS(expr, dialog)) {
        if (argc != 0) {
            qt_raise("ui.dialog takes nothing -- it answers the dialog that "
                     "is open");
            return value_null();
        }
        char *dkind = NULL, *dtitle = NULL, *dtext = NULL, *dfolder = NULL,
             *dfilter = NULL;
        int open = ui->dialog_info(&dkind, &dtitle, &dtext, &dfolder,
                                     &dfilter);
        if (!open) {
            /* `unknown` RATHER THAN AN EMPTY RECORD, the distinction
             * `principal()` already makes: "nothing is open" and "a dialog
             * carrying no fields" are different claims. */
            return value_unknown();
        }
        Value out = value_record(NULL, 0);
        record_set(&out, "kind", value_string(dkind ? dkind : "dialog"));
        record_set(&out, "title", value_string(dtitle ? dtitle : ""));
        if (dtext) {
            record_set(&out, "text", value_string(dtext));
        }
        if (dfolder) {
            record_set(&out, "folder", value_string(dfolder));
        }
        if (dfilter) {
            record_set(&out, "filter", value_string(dfilter));
        }
        free(dkind); free(dtitle); free(dtext); free(dfolder); free(dfilter);
        return out;
    }

    if (CALL_IS(expr, heading)) {
        if (argc != 3) {
            qt_raise("ui.heading expects a window, a table and a column name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value colv = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(colv);
            return value_null();
        }
        if (!qt_window_record(&win, "heading") || which.kind != VALUE_STRING ||
            (colv.kind != VALUE_STRING && colv.kind != VALUE_NUMBER)) {
            if (!error_action_pending()) {
                qt_raise("ui.heading expects the table's name as text and the "
                         "column's name, or its position as a number");
            }
            value_free(win); value_free(which); value_free(colv);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        RecordField *items = record_find(&win, "items");
        Value *table = (root && items && items->value &&
                        items->value->kind == VALUE_ARRAY)
                           ? qt_find_table(items->value, which.as.string)
                           : NULL;
        if (!root || !table) {
            snprintf(message, sizeof(message),
                     root ? "ui.heading: window `%s` declares no table named `%s`"
                          : "window `%s` is not open",
                     wname ? wname : "", which.as.string);
            qt_raise(message);
            value_free(win); value_free(which); value_free(colv);
            return value_null();
        }
        /* BY NAME **OR** BY POSITION, and the second form is what makes the
         * first an oracle rather than a restatement. Asked by NAME this goes
         * through `qt_table_column`, which is the same resolution `ui.cell`
         * uses -- so a PERMUTED resolution answers both consistently and
         * neither can witness it. Asked by POSITION it reads the header
         * directly, in the order the declaration wrote it, so requiring the
         * two forms to AGREE for every column pins the name-to-column mapping
         * against something that does not depend on it. MEASURED: with only
         * the by-name form, two different perturbations gave identical output
         * and the tier added nothing. */
        int col = (colv.kind == VALUE_NUMBER)
                      ? (int)colv.as.num.value
                      : qt_table_column(table, colv.as.string);
        if (col < 0) {
            snprintf(message, sizeof(message),
                     col == -2
                         ? "ui.heading: `%s`'s `%s` column carries the depth "
                           "and is not drawn, so it has no caption"
                         : "ui.heading: table `%s` has no `%s` column",
                     which.as.string,
                     colv.kind == VALUE_STRING ? colv.as.string : "that");
            qt_raise(message);
            value_free(win); value_free(which); value_free(colv);
            return value_null();
        }
        char *text = ui->table_heading(root, which.as.string, col);
        /* NAMES WHICH OF THE TWO THINGS IS WRONG. A NULL means either "no such
         * column" or "that column carries no caption", and §0.28's fixture
         * asked for one past the end deliberately -- to pin that a tree's
         * depth column is declared and NOT drawn -- and was told the column
         * had no caption, naming the one thing that was not wrong with it. */
        int ncols = ui->column_count(root, which.as.string);
        char *asked = copy_string(which.as.string);
        value_free(win); value_free(which); value_free(colv);
        if (!text && ncols >= 0 && (col < 0 || col >= ncols)) {
            snprintf(message, sizeof(message),
                     "ui.heading: `%s` has no column %d", asked, col);
            free(asked);
            qt_raise(message);
            return value_null();
        }
        free(asked);
        if (!text) {
            qt_raise("ui.heading: that column has no caption");
            return value_null();
        }
        Value out = value_string(text);
        free(text);
        return out;
    }

    /* CHOOSE A ROW FROM THE PROGRAM -- a window that opens with yesterday's
     * order highlighted, or a row just added being made current. `unknown`
     * clears the selection, so "nobody has chosen" is sayable in both
     * directions rather than only readable. */
    if (CALL_IS(expr, select)) {
        if (argc != 3 && argc != 4) {
            qt_raise("ui.select expects a window, a table's name and a row, and may take a column");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value rowv = eval_expr(expr->as.call.args.items[2]);
        Value colv = argc == 4 ? eval_expr(expr->as.call.args.items[3]) : value_null();
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(rowv); value_free(colv);
            return value_null();
        }
        /* A CELL: the row and the column the cursor goes to (Studio's data
           view, 2026-12-01) */
        if (argc == 4) {
            const char *wname = qt_window_record(&win, "select") ? qt_record_text(&win, "name") : NULL;
            void *root = wname ? qt_window_find(wname) : NULL;
            if (!root || which.kind != VALUE_STRING || rowv.kind != VALUE_NUMBER ||
                colv.kind != VALUE_NUMBER) {
                if (!error_action_pending()) {
                    qt_raise(root ? "ui.select of a cell expects the table's name as text, a row "
                                    "and a column, numbers from 0"
                                  : "ui.select: that window is not open");
                }
                value_free(win); value_free(which); value_free(rowv); value_free(colv);
                return value_null();
            }
            err[0] = '\0';
            int ok = ui->table_select_cell(root, which.as.string, (int)rowv.as.num.value,
                                           (int)colv.as.num.value, err, sizeof(err));
            value_free(win); value_free(which); value_free(rowv); value_free(colv);
            if (!ok) {
                snprintf(message, sizeof(message), "ui.select: %s",
                         err[0] ? err : "that cell could not be chosen");
                qt_raise(message);
                return value_null();
            }
            return value_bool(1);
        }
        value_free(colv);
        /* A LIST: exactly these rows chosen, in a table choosing many (§3 #7) */
        if (rowv.kind == VALUE_ARRAY) {
            const char *wname = qt_window_record(&win, "select") ? qt_record_text(&win, "name") : NULL;
            void *root = wname ? qt_window_find(wname) : NULL;
            if (!root || which.kind != VALUE_STRING) {
                if (!error_action_pending()) {
                    qt_raise(root ? "ui.select expects the table's name as text"
                                  : "ui.select: that window is not open");
                }
                value_free(win); value_free(which); value_free(rowv);
                return value_null();
            }
            if (!qt_table_is_multi(root, which.as.string)) {
                snprintf(message, sizeof(message),
                         "ui.select: `%s` chooses one row, so it takes a row, not a list -- "
                         "declare it `multi: true` to choose many", which.as.string);
                qt_raise(message);
                value_free(win); value_free(which); value_free(rowv);
                return value_null();
            }
            size_t n = rowv.as.array.store ? rowv.as.array.store->count : 0;
            int *rows = malloc((n ? n : 1) * sizeof(int));
            if (!rows) {
                abort();
            }
            for (size_t i = 0; i < n; i++) {
                Value *e = &rowv.as.array.store->items[i];
                if (e->kind != VALUE_NUMBER || e->as.num.value != (double)(int)e->as.num.value) {
                    snprintf(message, sizeof(message),
                             "ui.select: element %zu of the rows is %s, and a row is a whole number from 0",
                             i, e->kind == VALUE_NUMBER ? "a fraction" : value_kind_name(e->kind));
                    qt_raise(message);
                    free(rows);
                    value_free(win); value_free(which); value_free(rowv);
                    return value_null();
                }
                rows[i] = (int)e->as.num.value;
            }
            err[0] = '\0';
            int ok = ui->table_choose(root, which.as.string, rows, (int)n, err, sizeof(err));
            free(rows);
            value_free(win); value_free(which); value_free(rowv);
            if (!ok) {
                snprintf(message, sizeof(message), "ui.select: %s",
                         err[0] ? err : "those rows could not be chosen");
                qt_raise(message);
                return value_null();
            }
            return value_bool(1);
        }
        if (!qt_window_record(&win, "select") || which.kind != VALUE_STRING ||
            (rowv.kind != VALUE_NUMBER && rowv.kind != VALUE_UNKNOWN)) {
            if (!error_action_pending()) {
                qt_raise("ui.select expects the table's name as text and a row "
                         "number, or `unknown` to choose nothing");
            }
            value_free(win); value_free(which); value_free(rowv);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(rowv);
            return value_null();
        }
        int row = (rowv.kind == VALUE_UNKNOWN) ? -1 : (int)rowv.as.num.value;
        err[0] = '\0';
        int ok = ui->table_select(root, which.as.string, row, err,
                                    sizeof(err));
        value_free(win); value_free(which); value_free(rowv);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.select: %s",
                     err[0] ? err : "that row could not be chosen");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* WHICH ROW A PERSON HAS CHOSEN. Answers the INDEX rather than the record,
     * so it composes with the subject the program already holds
     * (`lines[ui.selected(win, "orders")]`) and does not become a second,
     * staler copy of a row.
     *
     * NOTHING SELECTED ANSWERS `unknown`, NOT -1 AND NOT 0. Both of those are
     * valid-looking indices -- 0 is the first row, and -1 would index from the
     * end in a language that allowed it -- so either would let a program act
     * on a row nobody picked. `unknown` is the answer `materiality` and
     * `principal()` already give for "nobody said". */
    /* THE EDITS OF A SOURCE OR MEMO declared `edits: true` (Studio,
     * 2026-12-01): `{ edits, lost }`, each edit `{ line, column, line2,
     * column2, removed, inserted }` in the order made, the log emptied.
     * `lost` true means the log overflowed and the program reads the text. */
    if (CALL_IS(expr, edits)) {
        if (argc != 2) {
            qt_raise("ui.edits expects a window and a source's or memo's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_window_record(&win, "edits") ? qt_record_text(&win, "name") : NULL;
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise(root ? "ui.edits expects the part's name as text"
                              : "ui.edits: that window is not open");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        GbUiEdit *got = NULL;
        size_t n = 0;
        int lost = 0;
        err[0] = '\0';
        int ok = ui->edits_take(root, which.as.string, &got, &n, &lost, err, sizeof(err));
        value_free(win); value_free(which);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.edits: %s", err[0] ? err : "that part keeps no edits");
            qt_raise(message);
            return value_null();
        }
        Value list = value_array(NULL, 0);
        for (size_t i = 0; i < n; i++) {
            Value e = value_record(NULL, 0);
            record_set(&e, "line", value_number_exact(got[i].line));
            record_set(&e, "column", value_number_exact(got[i].column));
            record_set(&e, "line2", value_number_exact(got[i].line2));
            record_set(&e, "column2", value_number_exact(got[i].column2));
            record_set(&e, "removed", value_string(got[i].removed ? got[i].removed : ""));
            record_set(&e, "inserted", value_string(got[i].inserted ? got[i].inserted : ""));
            list = append_to_array_value(list, e, 0);
            free(got[i].removed);
            free(got[i].inserted);
        }
        free(got);
        Value out = value_record(NULL, 0);
        record_set(&out, "edits", list);
        record_set(&out, "lost", value_bool(lost));
        return out;
    }

    /* THE CURRENT CELL, `{ row, column }` from 0, or `unknown` when the cursor
     * is on none (Studio, for Matthew's data view: "deep down in the rows, I
     * cannot easily tell what column my cursor is on"). Moving it along its
     * row says `chosen`, as choosing a row does. */
    if (CALL_IS(expr, current)) {
        if (argc != 2) {
            qt_raise("ui.current expects a window and a table's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_window_record(&win, "current") ? qt_record_text(&win, "name") : NULL;
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise(root ? "ui.current expects the table's name as text"
                              : "ui.current: that window is not open");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        if (ui->table_rows(root, which.as.string) < 0) {
            snprintf(message, sizeof(message), "ui.current: `%s` is not a table or a tree",
                     which.as.string);
            value_free(win); value_free(which);
            qt_raise(message);
            return value_null();
        }
        int row = -1, col = -1;
        int has = ui->table_current(root, which.as.string, &row, &col);
        value_free(win); value_free(which);
        if (!has) {
            return value_unknown();
        }
        Value out = value_record(NULL, 0);
        record_set(&out, "row", value_number_exact(row));
        record_set(&out, "column", value_number_exact(col));
        return out;
    }

    if (CALL_IS(expr, selected)) {
        if (argc != 2) {
            qt_raise("ui.selected expects a window and a table's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "selected") || which.kind != VALUE_STRING) {
            if (which.kind != VALUE_STRING && !error_action_pending()) {
                qt_raise("ui.selected expects the table's name as text");
            }
            value_free(win);
            value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        int row = ui->table_rows(root, which.as.string);
        if (row < 0) {
            /* A PART THAT IS NOT A TABLE IS ITS OWN SENTENCE. `ui.selected`
             * on a field is a mistake about what the thing IS, and answering
             * `unknown` would read as "nothing is selected" -- true of a field
             * and not what the author asked. */
            snprintf(message, sizeof(message),
                     "ui.selected: `%s` is not a table in window `%s`",
                     which.as.string, wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        /* A TABLE CHOOSING MANY ANSWERS A LIST of the rows chosen, in
         * order, and an empty list when none is: a list is what such a table
         * holds, so a program loops over it either way. */
        if (qt_table_is_multi(root, which.as.string)) {
            int *rows = row > 0 ? malloc((size_t)row * sizeof(int)) : NULL;
            int n = ui->table_chosen(root, which.as.string, rows, row);
            Value list = value_array(NULL, 0);
            for (int i = 0; i < n && i < row; i++) {
                list = append_to_array_value(list, value_number_exact(rows[i]), 0);
            }
            free(rows);
            value_free(win);
            value_free(which);
            return list;
        }
        int at = ui->table_selected(root, which.as.string);
        value_free(win);
        value_free(which);
        if (at < 0) {
            return value_unknown();
        }
        return value_number((double)at);
    }

    /* THE RECORD THE FORM IS WORKING ON. For `to edit` the widgets are read AT
     * THIS MOMENT and folded into the capture, which is what makes `form to
     * edit cust` genuinely two-way (§2.2); for `to show` the capture is
     * returned untouched, because a one-way form is display only and a record
     * that followed it would mean the direction said nothing.
     *
     * THE FOLD-BACK KEEPS THE FIELD'S KIND, and that is the part that would be
     * wrong in the obvious implementation: a widget holds TEXT, so folding
     * back blindly turns `{ id: 42 }` into `{ id: "42" }` -- a record whose
     * shape silently changed, which PLAT-EQ's own history says nothing
     * downstream would notice. So the kind comes from `type:` where the author
     * declared one, from the CAPTURED field otherwise, and from a check being
     * a check in the one case where the widget decides. */
    if (CALL_IS(expr, subject)) {
        if (argc != 2) {
            qt_raise("ui.subject expects a window and the subject's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "subject") || which.kind != VALUE_STRING) {
            if (which.kind != VALUE_STRING && !error_action_pending()) {
                qt_raise("ui.subject expects the subject's name as text");
            }
            value_free(win);
            value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        QtOpenWindow *entry = wname ? qt_window_entry(wname) : NULL;
        if (!entry) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        /* A TABLE'S NAME STANDS FOR ITS SUBJECT (§3 #7, scifi-writer's
         * checklist: `win.subject("checks")` was refused as "no form bound"),
         * as `ui.refresh` takes either; a name meaning both a subject and
         * another subject's table is refused rather than resolved. */
        const char *asked = which.as.string;
        RecordField *witems = record_find(&win, "items");
        Value *named_table = (witems && witems->value && witems->value->kind == VALUE_ARRAY)
                                 ? qt_find_table(witems->value, which.as.string) : NULL;
        const char *tsubj = named_table ? qt_record_text(named_table, "subject") : NULL;
        const char *tdir = named_table ? qt_record_text(named_table, "direction") : NULL;
        if (tdir && strcmp(tdir, "ask") == 0) {
            tsubj = NULL;
        }
        QtBinding *binding = NULL;
        for (size_t i = 0; i < entry->binding_count; i++) {
            if (strcmp(entry->bindings[i].subject, which.as.string) == 0) {
                binding = &entry->bindings[i];
                break;
            }
        }
        if (binding && tsubj && strcmp(tsubj, which.as.string) != 0) {
            snprintf(message, sizeof(message),
                     "ui.subject: `%s` names both a subject and a table showing `%s` in window `%s` "
                     "-- rename one", which.as.string, tsubj, wname);
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (!binding && tsubj) {
            asked = tsubj;
            for (size_t i = 0; i < entry->binding_count; i++) {
                if (strcmp(entry->bindings[i].subject, tsubj) == 0) {
                    binding = &entry->bindings[i];
                    break;
                }
            }
        }
        if (!binding) {
            snprintf(message, sizeof(message),
                     named_table && tdir && strcmp(tdir, "ask") == 0
                         ? "window `%s`: `%s` asks a function for its cells, so it holds no subject"
                         : "window `%s` has no form or table bound to `%s`", wname,
                     which.as.string);
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        Value out = value_copy(binding->record);
        if (strcmp(binding->direction, "edit") != 0) {
            value_free(win);
            value_free(which);
            return out;
        }
        RecordField *items = record_find(&win, "items");
        if (items && items->value && items->value->kind == VALUE_ARRAY) {
            if (!qt_fold_items(entry->node, items->value, asked,
                               &out, wname)) {
                value_free(out);
                value_free(win);
                value_free(which);
                return value_null();
            }
        }
        value_free(win);
        value_free(which);
        return out;
    }

    if (CALL_IS(expr, read) || CALL_IS(expr, write)) {
        int writing = CALL_IS(expr, write);
        /* `ui.read` TAKES AN OPTIONAL PROPERTY NAME, which is the read half of
         * the by-name route the declaration's options already take. Two
         * arguments ask what the part is SHOWING; three ask one named property
         * of the widget. */
        int reading_prop = (!writing && argc == 3);
        if (writing ? argc != 3u : (argc != 2u && argc != 3u)) {
            snprintf(message, sizeof(message),
                     writing ? "ui.write expects a window, a name and a value"
                             : "ui.read expects a window, a name and "
                               "optionally a property");
            qt_raise(message);
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, verb) || which.kind != VALUE_STRING) {
            if (which.kind != VALUE_STRING && !error_action_pending()) {
                snprintf(message, sizeof(message),
                         "ui.%s expects the part's name as text", verb);
                qt_raise(message);
            }
            value_free(win);
            value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message),
                     "window `%s` is not open", wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (reading_prop) {
            Value prop = eval_expr(expr->as.call.args.items[2]);
            if (error_action_pending()) {
                value_free(win);
                value_free(which);
                value_free(prop);
                return value_null();
            }
            if (prop.kind != VALUE_STRING) {
                qt_raise("ui.read expects the property's name as text");
                value_free(win);
                value_free(which);
                value_free(prop);
                return value_null();
            }
            if (ui_text_state_prop(prop.as.string)) {
                Value got = ui_text_state_read(root, which.as.string, prop.as.string);
                value_free(win);
                value_free(which);
                value_free(prop);
                return got;
            }
            if (!gb_ui_word_known(prop.as.string, GB_UI_PROPERTY)) {
                char why[200];
                gb_ui_word_refusal(prop.as.string, GB_UI_PROPERTY, why,
                                   sizeof(why));
                snprintf(message, sizeof(message), "ui.read: %s", why);
                qt_raise(message);
                value_free(win);
                value_free(which);
                value_free(prop);
                return value_null();
            }
            char kind = 't';
            double num = 0.0;
            char *text = NULL;
            err[0] = '\0';
            int ok = ui->get(root, which.as.string, prop.as.string, &kind,
                               &num, &text, err, sizeof(err));
            value_free(win);
            value_free(which);
            value_free(prop);
            if (!ok) {
                snprintf(message, sizeof(message), "ui.read: %s",
                         err[0] ? err : "that property could not be read");
                qt_raise(message);
                free(text);
                return value_null();
            }
            if (kind == 'b') {
                return value_bool(num != 0.0);
            }
            if (kind == 'n') {
                return value_number(num);
            }
            if (kind == 'c') {
                /* `colors`: `name=#rrggbb;...` from the backend, as a record
                 * in the theme record's field names. */
                Value rec = value_record(NULL, 0);
                char *save = NULL;
                for (char *pair = strtok_r(text, ";", &save); pair;
                     pair = strtok_r(NULL, ";", &save)) {
                    char *eq = strchr(pair, '=');
                    if (eq) {
                        *eq = '\0';
                        record_set(&rec, pair, value_string(eq + 1));
                    }
                }
                free(text);
                return rec;
            }
            Value out = value_string(text ? text : "");
            free(text);
            return out;
        }
        if (!writing) {
            char *text = ui->read(root, which.as.string);
            /* THE NAME IS COPIED BEFORE THE VALUE GOES. The refusal below
             * names the part, and reading `which.as.string` after
             * `value_free(which)` is a USE-AFTER-FREE -- §0.22's own defect,
             * one door along, and this one survived because nothing had ever
             * ASKED FOR A NAME THAT IS NOT THERE: §0.27's fixture reads a
             * dropped child and valgrind named it on the first run. A read
             * whose refusal path nothing exercises is a read nothing checks. */
            char *asked = which.kind == VALUE_STRING && which.as.string
                              ? copy_string(which.as.string) : NULL;
            value_free(win);
            value_free(which);
            if (!text) {
                snprintf(message, sizeof(message),
                         "this window has no part named `%s`",
                         asked ? asked : "");
                free(asked);
                qt_raise(message);
                return value_null();
            }
            free(asked);
            Value out = value_string(text);
            free(text);
            return out;
        }
        Value v = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            value_free(v);
            return value_null();
        }
        /* RENDERED THROUGH THE ONE RENDERER (PLAT-RENDER), so a date, money or
         * a duration reaches a widget in the words the language itself uses --
         * rather than this module growing a second opinion about how a value
         * looks. */
        /* builtin_string_value CONSUMES ITS ARGUMENT -- it returns the value
         * itself for a string and frees it on every other branch -- so `v`
         * must not be freed here. Found the direct way: freeing both gave a
         * double free that valgrind named and an ordinary run reported as
         * `malloc(): unaligned tcache chunk detected`, which says nothing
         * about where it happened. */
        Value text = builtin_string_value(v);
        int ok = 0;
        err[0] = '\0';
        if (text.kind == VALUE_STRING) {
            ok = ui->write(root, which.as.string, text.as.string, err,
                             sizeof(err));
        }
        value_free(text);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.write: %s",
                     err[0] ? err : "that value could not be shown");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        value_free(win);
        value_free(which);
        return value_bool(1);
    }

    /* RAISE A CONTEXT MENU. Answers whether anything was SHOWN, which is not a
     * convenience: Studio's own context menu is built once holding every item
     * and HIDES the ones a row does not offer, and its comment says an empty
     * one "reads as a control that failed" -- so a row that offers nothing is
     * an ordinary outcome and `false` is the truthful report, not an error. */
    if (CALL_IS(expr, popup)) {
        if (argc != 2 && argc != 3) {
            qt_raise("ui.popup expects a window, a popup menu's name and "
                     "optionally a part to pop under");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "popup") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.popup expects the popup menu's name as text");
            }
            value_free(win);
            value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        /* A THIRD ARGUMENT NAMES A PART TO POP UNDER, which is what a menu
         * BUTTON wants: its menu belongs under the button rather than
         * wherever the mouse happens to be. Without it, §0.20's "at the
         * pointer only" makes a toolbar menu unbuildable. */
        char *under = NULL;
        if (argc == 3) {
            Value u = eval_expr(expr->as.call.args.items[2]);
            if (error_action_pending()) {
                value_free(win); value_free(which); value_free(u);
                return value_null();
            }
            if (u.kind != VALUE_STRING) {
                qt_raise("ui.popup expects the part to pop under as text");
                value_free(win); value_free(which); value_free(u);
                return value_null();
            }
            under = u.as.string ? copy_string(u.as.string) : NULL;
            value_free(u);
        }
        int shown = 0;
        err[0] = '\0';
        if (!ui->popup(root, which.as.string, under, &shown, err,
                         sizeof(err))) {
            free(under);
            snprintf(message, sizeof(message), "ui.popup: %s",
                     err[0] ? err : "that menu could not be raised");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        free(under);
        value_free(win);
        value_free(which);
        return value_bool(shown);
    }

    /* DRIVE A RIGHT-CLICK. The oracle for the whole context-menu path, for the
     * measured reason in qt_backend.h: a `table`, `memo` or `source` does not
     * answer an event sent to the widget, only one sent to its VIEWPORT, which
     * gBASIC has no way to name -- so without this the path is drivable only
     * on the two kinds that happen to have no viewport. */
    /* `ui.click` is the left button through the same aiming (§0.36): Studio's
     * single-click-opens path could not be driven, since nothing fired
     * `itemClicked`. */
    if (CALL_IS(expr, right_click) || CALL_IS(expr, click)) {
        int left = CALL_IS(expr, click);
        if (argc != 2 && argc != 3) {
            snprintf(message, sizeof(message), "ui.%s expects a window, a part's name "
                     "and optionally a row", verb);
            qt_raise(message);
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            return value_null();
        }
        int row = -1;
        if (argc == 3) {
            Value r = eval_expr(expr->as.call.args.items[2]);
            if (error_action_pending()) {
                value_free(win);
                value_free(which);
                value_free(r);
                return value_null();
            }
            if (r.kind != VALUE_NUMBER) {
                snprintf(message, sizeof(message), "ui.%s expects the row as a number", verb);
                qt_raise(message);
                value_free(win);
                value_free(which);
                value_free(r);
                return value_null();
            }
            row = (int)r.as.num.value;
            value_free(r);
            if (row < 0) {
                snprintf(message, sizeof(message), "ui.%s: a row is counted from 0", verb);
                qt_raise(message);
                value_free(win);
                value_free(which);
                return value_null();
            }
        }
        if (!qt_window_record(&win, verb) ||
            which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                snprintf(message, sizeof(message), "ui.%s expects the part's name as text", verb);
                qt_raise(message);
            }
            value_free(win);
            value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        err[0] = '\0';
        int clicked = left ? ui->click(root, which.as.string, row, err, sizeof(err))
                           : ui->right_click(root, which.as.string, row, err, sizeof(err));
        if (!clicked) {
            snprintf(message, sizeof(message), "ui.%s: %s", verb,
                     err[0] ? err : "that part could not be clicked");
            qt_raise(message);
            value_free(win);
            value_free(which);
            return value_null();
        }
        value_free(win);
        value_free(which);
        return value_bool(1);
    }

    /* THE WHEEL EVENT BEING HANDLED. Answers `unknown` -- no, REFUSES --
     * outside a wheel handler, because "no wheel event is in flight" is a
     * mistake about where the call was written rather than an ordinary
     * outcome: there is no sensible record to hand back, and a program that
     * asked in the wrong place would otherwise read zeros and act on them. */
    /* CLAIM IT, so the view does not also act on it. */
    if (CALL_IS(expr, swallow)) {
        if (argc != 0) {
            qt_raise("ui.swallow takes no arguments");
            return value_null();
        }
        err[0] = '\0';
        if (!ui->swallow(err, sizeof(err))) {
            snprintf(message, sizeof(message), "ui.swallow: %s",
                     err[0] ? err : "that event could not be claimed");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* SET THE PANE SIZES OF THE SPLIT A PART IS IN. The write half of what
     * `ui.pane` reports, and the answer to §0.19's open item: `setSizes` takes
     * a QList<int>, so it is neither a property nor invokable, and a `split`
     * cannot be named -- so the part is what addresses it. */
    if (CALL_IS(expr, resize_panes)) {
        if (argc != 3) {
            qt_raise("ui.resize_panes expects a window, a part's name and a "
                     "list of sizes");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value list = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        if (!qt_window_record(&win, "resize_panes") ||
            which.kind != VALUE_STRING || list.kind != VALUE_ARRAY) {
            if (!error_action_pending()) {
                qt_raise("ui.resize_panes expects the part's name as text and "
                         "the sizes as a list");
            }
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        size_t n = list.as.array.store ? list.as.array.store->count : 0;
        int *sizes = n ? malloc(sizeof(int) * n) : NULL;
        if (n && !sizes) {
            abort();
        }
        int bad = 0;
        for (size_t i = 0; i < n; i++) {
            Value *v = &list.as.array.store->items[i];
            if (v->kind != VALUE_NUMBER) {
                bad = 1;
                break;
            }
            sizes[i] = (int)v->as.num.value;
        }
        if (bad) {
            qt_raise("ui.resize_panes: a pane's size must be a number");
            free(sizes);
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            free(sizes);
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        err[0] = '\0';
        int ok = ui->resize_panes(root, which.as.string, sizes, (int)n, err,
                                    sizeof(err));
        free(sizes);
        value_free(win); value_free(which); value_free(list);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.resize_panes: %s",
                     err[0] ? err : "those panes could not be resized");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* WHERE A PART IS SCROLLED TO, and the write half. `ui.scrolled` answers
     * `unknown` for a part that does not scroll -- a different claim from
     * "scrolled to nowhere", since a `button` has no position where a `source`
     * at the top has position 0. */
    /* WHETHER A PART HAS AN ICON. The oracle, and the only observable there is:
     * a QIcon has no text form, so `ui.read` on `icon` refuses and names this.
     * It is also what a program needs, an icon the machine's theme lacks being
     * a warning rather than a refusal -- so falling back to a text-only button
     * means being able to ask. */
    if (CALL_IS(expr, replace_text) || CALL_IS(expr, highlight_text) ||
        CALL_IS(expr, highlights) || CALL_IS(expr, label)) {
        return qt_text_verb(expr, verb, argc);
    }

    /* A WINDOW'S PIXELS, written to a PNG file (§0.37): `ui.capture(win,
     * file)` for the whole window, `ui.capture(win, file, { part: "results",
     * scale: 2 })` for one part drawn at twice its size. It answers what was
     * written, `{ file, width, height }` in pixels, because a figure build
     * wants to check the size it got and a script wants the file it can
     * open.
     *
     * THE FILE IS A PATH STRING OR A `{file}`, as every file verb takes it, and
     * it is written by `write`'s own code, so a folder that is not there fails
     * with the sentence `write` gives. */
    /* BLOCKS BETWEEN THE LINES OF A `source` (§0.38 A): replace-all, as
     * ui.mark replaces a category, and reconciled by id in the backend. With
     * no items, what Qt holds now: each block's id, the line its cursors are
     * on after any edits, its height as laid out, whether it is on screen,
     * collapsed, and covering its line -- the oracle a fixture proves
     * anchoring with. */
    if (CALL_IS(expr, blocks)) {
        if (argc != 2 && argc != 3) {
            qt_raise("ui.blocks expects a window and a `source`'s name, and "
                     "the blocks as an array to set them");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value list = argc == 3 ? eval_expr(expr->as.call.args.items[2]) : value_null();
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        if (!qt_window_record(&win, verb) || which.kind != VALUE_STRING ||
            (argc == 3 && list.kind != VALUE_ARRAY)) {
            if (!error_action_pending()) {
                qt_raise("ui.blocks expects a window, a `source`'s name as "
                         "text, and the blocks as an array of records");
            }
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        char *pname = copy_string(which.as.string);
        value_free(win); value_free(which);
        if (argc == 2) {
            static GbUiBlockInfo info[1024];
            memset(info, 0, sizeof info);   /* a backend need not fill `tone` */
            int n = ui->blocks_get(root, pname, info, 1024, err, sizeof(err));
            free(pname);
            if (n < 0) {
                snprintf(message, sizeof(message), "ui.blocks: %s", err);
                qt_raise(message);
                return value_null();
            }
            Value out = value_array(NULL, 0);
            for (int i = 0; i < n && i < 1024; i++) {
                Value r = value_record(NULL, 0);
                record_set(&r, "id", value_string(info[i].id));
                record_set(&r, "kind", value_string(info[i].kind));
                record_set(&r, "line", value_number((double)info[i].line));
                record_set(&r, "height", value_number((double)info[i].height));
                record_set(&r, "visible", value_bool(info[i].visible));
                record_set(&r, "collapsed", value_bool(info[i].collapsed));
                record_set(&r, "covers", value_bool(info[i].covers));
                if (info[i].max_height > 0) {
                    record_set(&r, "max_height", value_number((double)info[i].max_height));
                }
                record_set(&r, "tone", value_string(info[i].tone ? info[i].tone : "plain"));
                if (info[i].align) {
                    /* how each column is drawn, asked of Qt, as ui.alignment is */
                    Value al = value_array(NULL, 0);
                    char *rest = info[i].align;
                    for (char *tok = strtok(rest, ","); tok; tok = strtok(NULL, ",")) {
                        al = append_to_array_value(al, value_string(tok), 0);
                    }
                    record_set(&r, "align", al);
                }
                /* a table's headers and its rows' alignment as Qt draws
                   them, the first 20 of each */
                const char *lists[3] = { "row_names", "column_names", "row_align" };
                char *texts[3] = { info[i].row_names, info[i].column_names, info[i].row_align };
                for (int w = 0; w < 3; w++) {
                    if (!texts[w]) {
                        continue;
                    }
                    Value rn = value_array(NULL, 0);
                    char *p = texts[w];
                    for (char *end; (end = strchr(p, '\x1f')) != NULL; p = end + 1) {
                        *end = '\0';
                        rn = append_to_array_value(rn, value_string(p), 0);
                    }
                    record_set(&r, lists[w], rn);
                }
                if (info[i].column_names) {
                    record_set(&r, "column_count", value_number((double)info[i].column_count));
                }
                free(info[i].id);
                free(info[i].kind);
                free(info[i].tone);
                free(info[i].align);
                free(info[i].row_names);
                free(info[i].column_names);
                free(info[i].row_align);
                out = append_to_array_value(out, r, 0);
            }
            return out;
        }
        size_t count = list.as.array.store ? list.as.array.store->count : 0;
        if (count > 1024) {
            free(pname); value_free(list);
            qt_raise("ui.blocks: at most 1024 blocks in one source");
            return value_null();
        }
        GbUiBlockItem *items = count ? calloc(count, sizeof(GbUiBlockItem)) : NULL;
        QtNameSet owned = { NULL, 0, 0 };     /* every string made here, freed at the end */
        int ok = 1;
        static const char *const fields[] = { "id", "line", "kind", "content",
            "title", "max_height", "collapsed", "covers", "header", "tone", "resizable", "actions", NULL };
        static const char *const kinds[] = { "text", "table", "image", "markdown", NULL };
        static const char *const tones[] = GB_UI_BLOCK_TONES;
        for (size_t i = 0; ok && i < count; i++) {
            Value *v = &list.as.array.store->items[i];
            GbUiBlockItem *it = &items[i];
            it->max_height = 240;
            char where[96];
            snprintf(where, sizeof(where), "block %zu", i + 1);
            if (v->kind != VALUE_RECORD) {
                snprintf(message, sizeof(message), "ui.blocks: %s is a %s, not a record "
                         "{ id, line, kind, content }", where, value_kind_name(v->kind));
                ok = 0;
                break;
            }
            for (size_t f = 0; ok && f < v->as.record.count; f++) {
                const char *fname = v->as.record.fields[f].name;
                int known = 0;
                for (int k = 0; fields[k]; k++) {
                    if (strcmp(fname, fields[k]) == 0) { known = 1; }
                }
                if (!known) {
                    const char *near = gb_nearest_word(fname, fields);
                    snprintf(message, sizeof(message),
                             "ui.blocks: %s has a field `%s`%s%s%s; a block has "
                             "id, line, kind, content, title, max_height, collapsed, "
                             "covers, header, tone, resizable and actions", where, fname, near ? " -- did you mean `" : "",
                             near ? near : "", near ? "`?" : "");
                    ok = 0;
                }
            }
            if (!ok) { break; }
            RecordField *f_id = record_find(v, "id");
            if (!f_id || !f_id->value || f_id->value->kind != VALUE_STRING ||
                !f_id->value->as.string[0]) {
                snprintf(message, sizeof(message), "ui.blocks: %s needs an `id` as "
                         "text, unique among the blocks", where);
                ok = 0;
                break;
            }
            it->id = f_id->value->as.string;
            snprintf(where, sizeof(where), "block `%.60s`", it->id);
            for (size_t j = 0; j < i; j++) {
                if (strcmp(items[j].id, it->id) == 0) {
                    snprintf(message, sizeof(message), "ui.blocks: two blocks are "
                             "called `%.60s`; an id names one block", it->id);
                    ok = 0;
                }
            }
            if (!ok) { break; }
            RecordField *f_line = record_find(v, "line");
            if (!f_line || !f_line->value || f_line->value->kind != VALUE_NUMBER ||
                f_line->value->as.num.value < 1 ||
                f_line->value->as.num.value != floor(f_line->value->as.num.value) ||
                f_line->value->as.num.value > 100000000) {
                snprintf(message, sizeof(message), "ui.blocks: %s needs a `line`, "
                         "a whole number from 1 (line 1 is the first line)", where);
                ok = 0;
                break;
            }
            it->line = (int)f_line->value->as.num.value;
            RecordField *f_kind = record_find(v, "kind");
            const char *kind = (f_kind && f_kind->value && f_kind->value->kind == VALUE_STRING)
                                   ? f_kind->value->as.string : NULL;
            int kind_ok = 0;
            for (int k = 0; kind && kinds[k]; k++) {
                if (strcmp(kind, kinds[k]) == 0) { kind_ok = 1; it->kind = kinds[k]; }
            }
            if (!kind_ok) {
                const char *near = kind ? gb_nearest_word(kind, kinds) : NULL;
                snprintf(message, sizeof(message), "ui.blocks: %s has %s%s%s as its "
                         "kind%s%s%s; the kinds are text, table, image and markdown",
                         where, kind ? "`" : "no kind", kind ? kind : "", kind ? "`" : "",
                         near ? " -- did you mean `" : "", near ? near : "", near ? "`?" : "");
                ok = 0;
                break;
            }
            RecordField *f_title = record_find(v, "title");
            if (f_title && f_title->value) {
                if (f_title->value->kind != VALUE_STRING) {
                    snprintf(message, sizeof(message), "ui.blocks: %s's `title` must be text", where);
                    ok = 0;
                    break;
                }
                it->title = f_title->value->as.string;
            }
            /* `actions` (Studio, 2026-12-08): buttons on the header, each
               { id, label }, ids distinct; a block with no header has none */
            RecordField *f_act = record_find(v, "actions");
            if (f_act && f_act->value) {
                Value *av = f_act->value;
                size_t an = av->kind == VALUE_ARRAY && av->as.array.store ? av->as.array.store->count : 0;
                if (av->kind != VALUE_ARRAY || an > 8) {
                    snprintf(message, sizeof(message), "ui.blocks: %s's `actions` is a list of at most 8 "
                             "records { id, label }", where);
                    ok = 0;
                    break;
                }
                const char **aids = an ? calloc(an, sizeof(char *)) : NULL;
                const char **alabels = an ? calloc(an, sizeof(char *)) : NULL;
                if (aids) { qt_names_add(&owned, (const char *)aids); }
                if (alabels) { qt_names_add(&owned, (const char *)alabels); }
                for (size_t a = 0; ok && a < an; a++) {
                    Value *r = &av->as.array.store->items[a];
                    RecordField *ri = r->kind == VALUE_RECORD ? record_find(r, "id") : NULL;
                    RecordField *rl = r->kind == VALUE_RECORD ? record_find(r, "label") : NULL;
                    int extra = 0;
                    for (size_t q = 0; r->kind == VALUE_RECORD && q < r->as.record.count; q++) {
                        const char *qn = r->as.record.fields[q].name;
                        if (strcmp(qn, "id") != 0 && strcmp(qn, "label") != 0) { extra = 1; }
                    }
                    if (!ri || !ri->value || ri->value->kind != VALUE_STRING || !ri->value->as.string[0] ||
                        !rl || !rl->value || rl->value->kind != VALUE_STRING || extra) {
                        snprintf(message, sizeof(message), "ui.blocks: %s's action %zu is a record "
                                 "{ id, label }, each a text, the id not empty", where, a + 1);
                        ok = 0;
                        break;
                    }
                    for (size_t b = 0; b < a; b++) {
                        if (strcmp(aids[b], ri->value->as.string) == 0) {
                            snprintf(message, sizeof(message), "ui.blocks: %s has two actions with "
                                     "the id `%s`; an id names one action", where, aids[b]);
                            ok = 0;
                            break;
                        }
                    }
                    aids[a] = ri->value->as.string;
                    alabels[a] = rl->value->as.string;
                }
                if (!ok) { break; }
                it->action_count = (int)an;
                it->action_ids = aids;
                it->action_labels = alabels;
            }
            it->tone = "plain";
            RecordField *f_tone = record_find(v, "tone");
            if (f_tone && f_tone->value) {
                const char *t = f_tone->value->kind == VALUE_STRING ? f_tone->value->as.string : NULL;
                int tone_ok = 0;
                for (int k = 0; t && tones[k]; k++) {
                    if (strcmp(t, tones[k]) == 0) { tone_ok = 1; it->tone = tones[k]; }
                }
                if (!tone_ok) {
                    const char *near = t ? gb_nearest_word(t, tones) : NULL;
                    snprintf(message, sizeof(message), "ui.blocks: %s's `tone` is %s%s%s%s%s%s; the "
                             "tones are plain, output, error and note", where, t ? "`" : "not text",
                             t ? t : "", t ? "`" : "", near ? " -- did you mean `" : "", near ? near : "",
                             near ? "`?" : "");
                    ok = 0;
                    break;
                }
            }
            RecordField *f_max = record_find(v, "max_height");
            if (f_max && f_max->value) {
                double m = f_max->value->kind == VALUE_NUMBER ? f_max->value->as.num.value : -1;
                if (m < 20 || m > 2000 || m != floor(m)) {
                    snprintf(message, sizeof(message), "ui.blocks: %s's `max_height` must "
                             "be a whole number of pixels from 20 to 2000", where);
                    ok = 0;
                    break;
                }
                it->max_height = (int)m;
            }
            const char *flags[4] = { "collapsed", "covers", "header", "resizable" };
            for (int k = 0; ok && k < 4; k++) {
                RecordField *fb = record_find(v, flags[k]);
                if (fb && fb->value) {
                    if (fb->value->kind != VALUE_BOOL) {
                        snprintf(message, sizeof(message), "ui.blocks: %s's `%s` must be "
                                 "true or false", where, flags[k]);
                        ok = 0;
                        break;
                    }
                    if (k == 0) { it->collapsed = fb->value->as.boolean; }
                    else if (k == 1) { it->covers = fb->value->as.boolean; }
                    else if (k == 2) { it->no_header = !fb->value->as.boolean; }
                    else { it->resizable = fb->value->as.boolean; }
                }
            }
            if (!ok) { break; }
            /* the header is where the collapse control is, so a block without
             * one could never be opened again */
            if (it->no_header && it->action_count > 0) {
                snprintf(message, sizeof(message), "ui.blocks: %s has `actions` and `header: false`, "
                         "and the header is where its buttons are", where);
                ok = 0;
                break;
            }
            if (it->no_header && it->collapsed) {
                snprintf(message, sizeof(message), "ui.blocks: %s is `collapsed` with "
                         "`header: false`, and the header is what opens it", where);
                ok = 0;
                break;
            }
            RecordField *f_c = record_find(v, "content");
            Value *c = f_c ? f_c->value : NULL;
            if (!c) {
                snprintf(message, sizeof(message), "ui.blocks: %s has no `content`", where);
                ok = 0;
                break;
            }
            if (strcmp(it->kind, "text") == 0 || strcmp(it->kind, "markdown") == 0) {
                if (c->kind != VALUE_STRING) {
                    snprintf(message, sizeof(message), "ui.blocks: %s is %s, so its "
                             "content is text", where, it->kind);
                    ok = 0;
                    break;
                }
                it->text = c->as.string;
                it->text_len = (long)string_length(c->as.string);
            } else if (strcmp(it->kind, "image") == 0) {
                if (c->kind == VALUE_STRING) {
                    it->text = c->as.string;
                } else if (c->kind == VALUE_FILE) {
                    it->text = c->as.file_path;
                } else if (c->kind == VALUE_RECORD) {
                    RecordField *fb = record_find(c, "bytes");
                    RecordField *ff = record_find(c, "format");
                    if (!fb || !fb->value || fb->value->kind != VALUE_STRING) {
                        snprintf(message, sizeof(message), "ui.blocks: %s's content is a "
                                 "record, so it needs `bytes` (and `format`: \"png\" or \"svg\")", where);
                        ok = 0;
                        break;
                    }
                    it->image_bytes = 1;
                    it->text = fb->value->as.string;
                    it->text_len = (long)string_length(fb->value->as.string);
                    if (ff && ff->value) {
                        if (ff->value->kind != VALUE_STRING ||
                            (strcmp(ff->value->as.string, "png") != 0 &&
                             strcmp(ff->value->as.string, "svg") != 0)) {
                            snprintf(message, sizeof(message), "ui.blocks: %s's `format` is "
                                     "\"png\" or \"svg\"", where);
                            ok = 0;
                            break;
                        }
                        it->format = ff->value->as.string;
                    }
                } else {
                    snprintf(message, sizeof(message), "ui.blocks: %s is an image, so its "
                             "content is a path, a {file}, or { bytes, format }", where);
                    ok = 0;
                    break;
                }
            } else {   /* table */
                RecordField *fc = c->kind == VALUE_RECORD ? record_find(c, "columns") : NULL;
                RecordField *fr = c->kind == VALUE_RECORD ? record_find(c, "rows") : NULL;
                /* AN ASKING TABLE (Studio's ask, 2026-11-26), as `table x to
                   ask fn` is: { columns, count, ask }, each visible cell asked
                   of `ask` (row, column, from 0), so the rows are never all
                   held; sending the block again is how "the data changed" is
                   said, as ui.rows is for the part */
                RecordField *fa = c->kind == VALUE_RECORD ? record_find(c, "ask") : NULL;
                RecordField *fn = c->kind == VALUE_RECORD ? record_find(c, "count") : NULL;
                if (fa && fr) {
                    snprintf(message, sizeof(message), "ui.blocks: %s's table has both `rows` and "
                             "`ask`; it holds its rows or asks for them, not both", where);
                    ok = 0;
                    break;
                }
                /* THE ROW HEADER (Studio's ask, 2026-11-30): numbers 1..n,
                   or the names a built table's `row_names` gives one a row,
                   or an asking table's `ask_row_name` answers (row, from 0)
                   -- Studio's tall view puts the field names there */
                RecordField *frn = c->kind == VALUE_RECORD ? record_find(c, "row_names") : NULL;
                RecordField *far = c->kind == VALUE_RECORD ? record_find(c, "ask_row_name") : NULL;
                if (frn && fa) {
                    snprintf(message, sizeof(message), "ui.blocks: %s asks for its cells, so it asks "
                             "for its rows' names too: `ask_row_name`, not `row_names`", where);
                    ok = 0;
                    break;
                }
                if (far && !fa) {
                    snprintf(message, sizeof(message), "ui.blocks: %s holds its rows, so it holds "
                             "their names too: `row_names`, not `ask_row_name`", where);
                    ok = 0;
                    break;
                }
                /* ASKED COLUMNS AND ROW ALIGNMENT (Studio's ask, 2026-11-30,
                   for its tall view of a large table, where the rows become
                   columns): an asking table's `column_count` in place of
                   `columns`, its headings numbered 1..n or asked of
                   `ask_column_name` (column, from 0); and alignment by ROW,
                   since in the tall view a row is one field -- a held
                   table's `row_align` list, an asking table's
                   `ask_row_align` (row, from 0) */
                RecordField *fcc = c->kind == VALUE_RECORD ? record_find(c, "column_count") : NULL;
                RecordField *facn = c->kind == VALUE_RECORD ? record_find(c, "ask_column_name") : NULL;
                RecordField *fra = c->kind == VALUE_RECORD ? record_find(c, "row_align") : NULL;
                RecordField *fara = c->kind == VALUE_RECORD ? record_find(c, "ask_row_align") : NULL;
                if ((fcc || facn) && !fa) {
                    snprintf(message, sizeof(message), "ui.blocks: %s holds its rows, so it names its "
                             "columns: `columns`, not `%s`", where, fcc ? "column_count" : "ask_column_name");
                    ok = 0;
                    break;
                }
                if (fcc && fc) {
                    snprintf(message, sizeof(message), "ui.blocks: %s has both `columns` and "
                             "`column_count`; it names its columns or asks for them, not both", where);
                    ok = 0;
                    break;
                }
                if (facn && !fcc) {
                    snprintf(message, sizeof(message), "ui.blocks: %s asks for its columns' names, so "
                             "it says how many columns there are: a `column_count`", where);
                    ok = 0;
                    break;
                }
                if (fra && fa) {
                    snprintf(message, sizeof(message), "ui.blocks: %s asks for its cells, so it asks "
                             "how each row is aligned too: `ask_row_align`, not `row_align`", where);
                    ok = 0;
                    break;
                }
                if (fara && !fa) {
                    snprintf(message, sizeof(message), "ui.blocks: %s holds its rows, so it holds "
                             "their alignment too: `row_align`, not `ask_row_align`", where);
                    ok = 0;
                    break;
                }
                if (fa) {
                    const char *names[4] = { "ask", "ask_row_name", "ask_column_name", "ask_row_align" };
                    const char *what[4] = { "each cell (row, column, from 0)", "each row's name (row, from 0)",
                                            "each column's name (column, from 0)",
                                            "each row's alignment (row, from 0): \"left\", \"right\" or \"center\"" };
                    Value *fns[4] = { fa->value, far ? far->value : NULL, facn ? facn->value : NULL,
                                      fara ? fara->value : NULL };
                    int given[4] = { 1, far != NULL, facn != NULL, fara != NULL };
                    const char *kept[4] = { NULL, NULL, NULL, NULL };
                    for (int w = 0; ok && w < 4; w++) {
                        Value *f = fns[w];
                        if (!given[w]) {
                            continue;
                        }
                        if (!f || f->kind != VALUE_FUNCTION) {
                            snprintf(message, sizeof(message), "ui.blocks: %s's `%s` is the function "
                                     "asked for %s", where, names[w], what[w]);
                            ok = 0;
                            break;
                        }
                        if (f->as.function.context) {
                            snprintf(message, sizeof(message), "ui.blocks: %s's `%s` cannot be a bound "
                                     "function: it is kept by NAME, so the context would be dropped -- pass "
                                     "the plain function", where, names[w]);
                            ok = 0;
                            break;
                        }
                        char *name = NULL;
                        if (f->as.function.library && f->as.function.library[0]) {
                            size_t len = strlen(f->as.function.library) + strlen(f->as.function.name) + 2;
                            name = malloc(len);
                            if (!name) {
                                abort();
                            }
                            snprintf(name, len, "%s.%s", f->as.function.library, f->as.function.name);
                        } else {
                            name = copy_string(f->as.function.name);
                        }
                        qt_names_add(&owned, name);
                        kept[w] = name;
                    }
                    if (!ok) {
                        break;
                    }
                    double cnt = fn && fn->value && fn->value->kind == VALUE_NUMBER ? fn->value->as.num.value : -1;
                    if (cnt < 0 || cnt != floor(cnt) || cnt > 2000000000.0) {
                        snprintf(message, sizeof(message), "ui.blocks: %s asks for its cells, so it "
                                 "says how many rows there are: a `count`, a whole number from 0", where);
                        ok = 0;
                        break;
                    }
                    it->ask = kept[0];
                    it->ask_row_name = kept[1];
                    it->ask_column_name = kept[2];
                    it->ask_row_align = kept[3];
                    it->rows = (int)cnt;
                    if (fcc) {
                        double nc = fcc->value && fcc->value->kind == VALUE_NUMBER ? fcc->value->as.num.value : -1;
                        if (nc < 1 || nc != floor(nc) || nc > 2000000000.0) {
                            snprintf(message, sizeof(message), "ui.blocks: %s's `column_count` is a whole "
                                     "number from 1", where);
                            ok = 0;
                            break;
                        }
                        /* nothing more to read: no names, no column alignment */
                        it->columns = (int)nc;
                        continue;
                    }
                } else if (fn) {
                    snprintf(message, sizeof(message), "ui.blocks: %s has a `count` and no `ask`; a "
                             "table that holds its rows counts them itself", where);
                    ok = 0;
                    break;
                }
                if (!fc || !fc->value || fc->value->kind != VALUE_ARRAY ||
                    (!fa && (!fr || !fr->value || fr->value->kind != VALUE_ARRAY))) {
                    snprintf(message, sizeof(message), "ui.blocks: %s is a table, so its "
                             "content is { columns: [...], rows: [[...], ...] }, or { columns: [...], "
                             "count, ask } to ask for each cell", where);
                    ok = 0;
                    break;
                }
                size_t ncols = fc->value->as.array.store ? fc->value->as.array.store->count : 0;
                size_t nrows = fa ? 0 : (fr->value->as.array.store ? fr->value->as.array.store->count : 0);
                size_t shown = nrows > 1000 ? 1000 : nrows;
                if (ncols == 0 || ncols > 200) {
                    snprintf(message, sizeof(message), "ui.blocks: %s's table has %zu "
                             "columns; it takes 1 to 200", where, ncols);
                    ok = 0;
                    break;
                }
                const char **cells = calloc(ncols * (shown + 1), sizeof(char *));
                qt_names_add(&owned, (const char *)cells);
                /* A column is its name, or { name, align } as a table part's
                   `field x(align: ...)` is (Studio's ask, 2026-11-26) */
                const char **aligns = NULL;
                for (size_t k = 0; ok && k < ncols; k++) {
                    Value *col = &fc->value->as.array.store->items[k];
                    if (col->kind != VALUE_RECORD) {
                        continue;
                    }
                    for (size_t f = 0; f < col->as.record.count; f++) {
                        const char *fn = col->as.record.fields[f].name;
                        if (strcmp(fn, "name") != 0 && strcmp(fn, "align") != 0) {
                            snprintf(message, sizeof(message), "ui.blocks: %s's column %zu has a field "
                                     "`%s`; a column is its name, or { name, align }", where, k + 1, fn);
                            ok = 0;
                        }
                    }
                    RecordField *cn = record_find(col, "name");
                    RecordField *ca = record_find(col, "align");
                    if (ok && (!cn || !cn->value || cn->value->kind != VALUE_STRING)) {
                        snprintf(message, sizeof(message), "ui.blocks: %s's column %zu needs a `name` "
                                 "as text", where, k + 1);
                        ok = 0;
                    }
                    const char *al = ca && ca->value && ca->value->kind == VALUE_STRING ? ca->value->as.string
                                                                                      : NULL;
                    if (ok && ca && (!al || (strcmp(al, "left") != 0 && strcmp(al, "right") != 0 &&
                                             strcmp(al, "center") != 0))) {
                        snprintf(message, sizeof(message), "ui.blocks: %s's column %zu: `align:` is "
                                 "\"left\", \"right\" or \"center\"", where, k + 1);
                        ok = 0;
                    }
                    if (ok && al) {
                        if (!aligns) {
                            aligns = calloc(ncols + 1, sizeof(char *));
                            qt_names_add(&owned, (const char *)aligns);
                        }
                        aligns[k] = al;
                    }
                }
                if (!ok) {
                    break;
                }
                if (aligns) {
                    for (size_t k = 0; k < ncols; k++) {
                        if (!aligns[k]) {
                            aligns[k] = "left";
                        }
                    }
                }
                it->aligns = aligns;
                if (aligns && (fra || fara)) {
                    snprintf(message, sizeof(message), "ui.blocks: %s aligns its columns and its rows; "
                             "a table is aligned by one or the other", where);
                    ok = 0;
                    break;
                }
                if (fra) {
                    Value *ra = fra->value;
                    size_t have = ra && ra->kind == VALUE_ARRAY && ra->as.array.store ? ra->as.array.store->count : 0;
                    if (!ra || ra->kind != VALUE_ARRAY || have != nrows) {
                        snprintf(message, sizeof(message), "ui.blocks: %s's `row_align` is an array with "
                                 "one alignment a row (%zu rows)", where, nrows);
                        ok = 0;
                        break;
                    }
                    const char **raligns = calloc(shown + 1, sizeof(char *));
                    qt_names_add(&owned, (const char *)raligns);
                    for (size_t r = 0; ok && r < shown; r++) {
                        Value *a = &ra->as.array.store->items[r];
                        const char *t = a->kind == VALUE_STRING ? a->as.string : NULL;
                        if (!t || (strcmp(t, "left") != 0 && strcmp(t, "right") != 0 && strcmp(t, "center") != 0)) {
                            snprintf(message, sizeof(message), "ui.blocks: %s's `row_align` %zu is "
                                     "\"left\", \"right\" or \"center\"", where, r + 1);
                            ok = 0;
                            break;
                        }
                        raligns[r] = t;
                    }
                    if (!ok) {
                        break;
                    }
                    it->row_aligns = raligns;
                }
                for (size_t r = 0; ok && r <= shown; r++) {
                    Value *row = r == 0 ? fc->value : &fr->value->as.array.store->items[r - 1];
                    if (row->kind != VALUE_ARRAY ||
                        (row->as.array.store ? row->as.array.store->count : 0) != ncols) {
                        snprintf(message, sizeof(message), "ui.blocks: %s's row %zu does not "
                                 "have %zu cells, one per column", where, r, ncols);
                        ok = 0;
                        break;
                    }
                    for (size_t k = 0; k < ncols; k++) {
                        Value *cell = &row->as.array.store->items[k];
                        if (r == 0 && cell->kind == VALUE_RECORD) {
                            cell = record_find(cell, "name")->value;   /* checked above */
                        }
                        Value s = builtin_string_value(value_copy(*cell));
                        char *text = copy_string(s.kind == VALUE_STRING ? s.as.string : "");
                        value_free(s);
                        qt_names_add(&owned, text);
                        cells[r * ncols + k] = text;
                    }
                }
                if (!ok) {
                    break;
                }
                if (frn) {
                    Value *rn = frn->value;
                    size_t have = rn && rn->kind == VALUE_ARRAY && rn->as.array.store
                                      ? rn->as.array.store->count : 0;
                    if (!rn || rn->kind != VALUE_ARRAY || have != nrows) {
                        if (!rn || rn->kind != VALUE_ARRAY) {
                            snprintf(message, sizeof(message), "ui.blocks: %s's `row_names` is an "
                                     "array with one name a row", where);
                        } else {
                            snprintf(message, sizeof(message), "ui.blocks: %s's `row_names` has %zu "
                                     "names for %zu rows; it takes one a row", where, have, nrows);
                        }
                        ok = 0;
                        break;
                    }
                    const char **rnames = calloc(shown + 1, sizeof(char *));
                    qt_names_add(&owned, (const char *)rnames);
                    for (size_t r = 0; r < shown; r++) {
                        Value t = builtin_string_value(value_copy(rn->as.array.store->items[r]));
                        char *text = copy_string(t.kind == VALUE_STRING ? t.as.string : "");
                        value_free(t);
                        qt_names_add(&owned, text);
                        rnames[r] = text;
                    }
                    it->row_names = rnames;
                }
                it->columns = (int)ncols;
                if (!fa) {
                    it->rows = (int)shown;
                    it->more_rows = (int)(nrows - shown);
                }
                it->cells = cells;
            }
        }
        if (ok) {
            err[0] = '\0';
            ok = ui->blocks_set(root, pname, items, (int)count, err, sizeof(err));
            if (!ok) {
                snprintf(message, sizeof(message), "ui.blocks: %s",
                         err[0] ? err : "the blocks could not be set");
            }
        }
        for (size_t i = 0; i < owned.count; i++) { free((void *)owned.names[i]); }
        free(owned.names);
        free(items);
        free(pname);
        value_free(list);
        if (!ok) {
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* FOLDS (§0.38 B2): replace-all ranges, each keeping its first line and
     * hiding the rest; with no ranges, what Qt holds now. */
    if (CALL_IS(expr, fold)) {
        if (argc != 2 && argc != 3) {
            qt_raise("ui.fold expects a window and a `source`'s name, and the "
                     "ranges as an array of { from, to } to set them");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value list = argc == 3 ? eval_expr(expr->as.call.args.items[2]) : value_null();
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        if (!qt_window_record(&win, verb) || which.kind != VALUE_STRING ||
            (argc == 3 && list.kind != VALUE_ARRAY)) {
            if (!error_action_pending()) {
                qt_raise("ui.fold expects a window, a `source`'s name as text, "
                         "and the ranges as an array of { from, to }");
            }
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which); value_free(list);
            return value_null();
        }
        char *pname = copy_string(which.as.string);
        value_free(win); value_free(which);
        static int from[4096], to[4096];
        if (argc == 2) {
            int n = ui->fold_get(root, pname, from, to, 4096, err, sizeof(err));
            free(pname);
            if (n < 0) {
                snprintf(message, sizeof(message), "ui.fold: %s", err);
                qt_raise(message);
                return value_null();
            }
            Value out = value_array(NULL, 0);
            for (int i = 0; i < n && i < 4096; i++) {
                Value r = value_record(NULL, 0);
                record_set(&r, "from", value_number((double)from[i]));
                record_set(&r, "to", value_number((double)to[i]));
                out = append_to_array_value(out, r, 0);
            }
            return out;
        }
        size_t count = list.as.array.store ? list.as.array.store->count : 0;
        int ok = count <= 4096;
        snprintf(message, sizeof(message), "ui.fold: at most 4096 ranges");
        for (size_t i = 0; ok && i < count; i++) {
            Value *v = &list.as.array.store->items[i];
            RecordField *ff = v->kind == VALUE_RECORD ? record_find(v, "from") : NULL;
            RecordField *ft = v->kind == VALUE_RECORD ? record_find(v, "to") : NULL;
            int good = ff && ft && ff->value && ft->value &&
                       ff->value->kind == VALUE_NUMBER && ft->value->kind == VALUE_NUMBER &&
                       ff->value->as.num.value == floor(ff->value->as.num.value) &&
                       ft->value->as.num.value == floor(ft->value->as.num.value) &&
                       v->as.record.count == 2;
            if (!good) {
                snprintf(message, sizeof(message), "ui.fold: range %zu is not "
                         "{ from, to }, two whole line numbers (line 1 is the "
                         "first line)", i + 1);
                ok = 0;
                break;
            }
            from[i] = (int)ff->value->as.num.value;
            to[i] = (int)ft->value->as.num.value;
        }
        if (ok) {
            err[0] = '\0';
            ok = ui->fold_set(root, pname, from, to, (int)count, err, sizeof(err));
            if (!ok) {
                snprintf(message, sizeof(message), "ui.fold: %s",
                         err[0] ? err : "the folds could not be set");
            }
        }
        free(pname);
        value_free(list);
        if (!ok) {
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    /* THE LINK BEING HANDLED in a `markdown` part's `link` handler (§0.38
     * B4): its target as text, `unknown` outside one. */
    /* A REAL PRESS ON A LINK in a `markdown` part, for a fixture. */
    if (CALL_IS(expr, link_press)) {
        if (argc != 3) {
            qt_raise("ui.link_press expects a window, a `markdown` part's name "
                     "and the link's target");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value tgt = eval_expr(expr->as.call.args.items[2]);
        int ok = 0;
        if (!error_action_pending() && qt_window_record(&win, verb) &&
            which.kind == VALUE_STRING && tgt.kind == VALUE_STRING) {
            const char *wname = qt_record_text(&win, "name");
            void *root = wname ? qt_window_find(wname) : NULL;
            err[0] = '\0';
            if (!root) {
                qt_raise("ui.link_press: that window is not open");
            } else if (!(ok = ui->link_press(root, which.as.string, tgt.as.string,
                                               err, sizeof(err)))) {
                snprintf(message, sizeof(message), "ui.link_press: %s", err);
                qt_raise(message);
            }
        } else if (!error_action_pending()) {
            qt_raise("ui.link_press expects a window, then the part and the "
                     "link's target as text");
        }
        value_free(win); value_free(which); value_free(tgt);
        return ok ? value_bool(1) : value_null();
    }

    /* DRIVING A BLOCK, as ui.gutter_press drives the margin: a real press on
     * its body, a real click on its collapse control, or a real press on a
     * link's text, so the `block` handler runs as it would for a person. */
    if (CALL_IS(expr, block_press)) {
        if (argc != 4 && argc != 5) {
            qt_raise("ui.block_press expects a window, a `source`'s name, a "
                     "block's id, an action (click, collapse, link, title or resize) and, for "
                     "a link, its target");
            return value_null();
        }
        Value a[5];
        for (size_t i = 0; i < argc; i++) {
            a[i] = eval_expr(expr->as.call.args.items[i]);
        }
        int bad = error_action_pending() || !qt_window_record(&a[0], verb);
        for (size_t i = 1; !bad && i < argc; i++) {
            bad = a[i].kind != VALUE_STRING;
        }
        void *root = NULL;
        if (!bad) {
            const char *wname = qt_record_text(&a[0], "name");
            root = wname ? qt_window_find(wname) : NULL;
        }
        int ok = 0;
        if (bad) {
            if (!error_action_pending()) {
                qt_raise("ui.block_press expects a window, then the part, the "
                         "block's id, the action and a link's target as text");
            }
        } else if (!root) {
            qt_raise("ui.block_press: that window is not open");
        } else {
            err[0] = '\0';
            ok = ui->block_press(root, a[1].as.string, a[2].as.string,
                                   a[3].as.string, argc == 5 ? a[4].as.string : NULL,
                                   err, sizeof(err));
            if (!ok) {
                snprintf(message, sizeof(message), "ui.block_press: %s", err);
                qt_raise(message);
            }
        }
        for (size_t i = 0; i < argc; i++) {
            value_free(a[i]);
        }
        return ok ? value_bool(1) : value_null();
    }

    /* AN SVG AS A PNG (§0.38 C): figures for print. No window: what is drawn
     * is the text given. The option set is closed and refused by name, as
     * ui.capture's is, for the same reason -- a misspelt `scale` is a figure
     * at the wrong resolution with nothing to say so. */
    if (CALL_IS(expr, render_svg)) {
        if (argc < 2 || argc > 3) {
            qt_raise("ui.render_svg expects the SVG as text, the file to write "
                     "the PNG to, and optionally { width, height, scale }");
            return value_null();
        }
        Value svg = eval_expr(expr->as.call.args.items[0]);
        Value target = eval_expr(expr->as.call.args.items[1]);
        Value opts = argc == 3 ? eval_expr(expr->as.call.args.items[2]) : value_null();
        if (error_action_pending()) {
            value_free(svg); value_free(target); value_free(opts);
            return value_null();
        }
        if (svg.kind != VALUE_STRING) {
            qt_raise("ui.render_svg expects the SVG as text -- read(f) for a file");
            value_free(svg); value_free(target); value_free(opts);
            return value_null();
        }
        if (!file_arg_from_path("ui.render_svg", &target)) {
            value_free(svg); value_free(opts);
            return value_null();
        }
        if (target.kind != VALUE_FILE) {
            qt_raise("ui.render_svg expects the file to write as a path string "
                     "or file reference");
            value_free(svg); value_free(target); value_free(opts);
            return value_null();
        }
        if (argc == 3 && opts.kind != VALUE_RECORD) {
            qt_raise("ui.render_svg expects its options as a record -- "
                     "`{ width: 800, scale: 2 }`");
            value_free(svg); value_free(target); value_free(opts);
            return value_null();
        }
        static const char *const svg_opts[] = { "width", "height", "scale", NULL };
        double width = 0, height = 0, scale = 1.0;
        for (size_t i = 0; argc == 3 && i < opts.as.record.count; i++) {
            RecordField *f = &opts.as.record.fields[i];
            const char *fname = f->name ? f->name : "";
            int is_w = strcmp(fname, "width") == 0;
            int is_h = strcmp(fname, "height") == 0;
            int is_s = strcmp(fname, "scale") == 0;
            if (is_w || is_h) {
                if (!f->value || f->value->kind != VALUE_NUMBER ||
                    !(f->value->as.num.value >= 1) || f->value->as.num.value > 20000 ||
                    f->value->as.num.value != floor(f->value->as.num.value)) {
                    snprintf(message, sizeof(message),
                             "ui.render_svg expects `%s` as a whole number of "
                             "pixels from 1 to 20000", fname);
                    qt_raise(message);
                    value_free(svg); value_free(target); value_free(opts);
                    return value_null();
                }
                if (is_w) { width = f->value->as.num.value; }
                else { height = f->value->as.num.value; }
            } else if (is_s) {
                if (!f->value || f->value->kind != VALUE_NUMBER ||
                    !(f->value->as.num.value > 0) || f->value->as.num.value > 8) {
                    qt_raise("ui.render_svg expects `scale` as a number above 0 "
                             "and at most 8");
                    value_free(svg); value_free(target); value_free(opts);
                    return value_null();
                }
                scale = f->value->as.num.value;
            } else {
                const char *near = gb_nearest_word(fname, svg_opts);
                if (near) {
                    snprintf(message, sizeof(message),
                             "ui.render_svg does not know the option `%s` -- "
                             "did you mean `%s`?", fname, near);
                } else {
                    snprintf(message, sizeof(message),
                             "ui.render_svg does not know the option `%s`. It "
                             "takes width, height and scale", fname);
                }
                qt_raise(message);
                value_free(svg); value_free(target); value_free(opts);
                return value_null();
            }
        }
        char *png = NULL;
        long len = 0;
        int ow = 0, oh = 0;
        err[0] = '\0';
        int ok = ui->render_svg(svg.as.string, (long)string_length(svg.as.string),
                                  (int)width, (int)height, scale, &png, &len,
                                  &ow, &oh, err, sizeof(err));
        value_free(svg); value_free(opts);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.render_svg: %s",
                     err[0] ? err : "the SVG could not be drawn");
            qt_raise(message);
            value_free(target);
            return value_null();
        }
        Value bytes = value_string_n(png, (size_t)len);
        free(png);
        Value wrote = file_write_text("write", value_copy(target), bytes);
        value_free(wrote);
        if (error_action_pending()) {
            value_free(target);
            return value_null();
        }
        Value answer = value_record(NULL, 0);
        record_set(&answer, "file", target);
        record_set(&answer, "width", value_number((double)ow));
        record_set(&answer, "height", value_number((double)oh));
        return answer;
    }

    if (CALL_IS(expr, capture)) {
        if (argc < 2 || argc > 3) {
            qt_raise("ui.capture expects a window, the file to write the PNG "
                     "to, and optionally a record of options");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value target = eval_expr(expr->as.call.args.items[1]);
        Value opts = value_null();
        if (argc == 3) {
            opts = eval_expr(expr->as.call.args.items[2]);
        }
        if (error_action_pending()) {
            value_free(win); value_free(target); value_free(opts);
            return value_null();
        }
        if (!qt_window_record(&win, "capture")) {
            value_free(win); value_free(target); value_free(opts);
            return value_null();
        }
        if (!file_arg_from_path("ui.capture", &target)) {
            value_free(win); value_free(opts);
            return value_null();
        }
        if (target.kind != VALUE_FILE) {
            qt_raise("ui.capture expects the file to write as a path string "
                     "or file reference");
            value_free(win); value_free(target); value_free(opts);
            return value_null();
        }
        if (argc == 3 && opts.kind != VALUE_RECORD) {
            qt_raise("ui.capture expects its options as a record -- "
                     "`ui.capture(app, \"shot.png\", { part: \"results\", "
                     "scale: 2 })`");
            value_free(win); value_free(target); value_free(opts);
            return value_null();
        }
        /* CLOSED, AND REFUSED BY NAME: a misspelt `scale` is a figure printed
         * at half the resolution it was asked for, and nothing would say. */
        static const char *const capture_opts[] = { "part", "scale", NULL };
        const char *part = NULL;
        double scale = 1.0;
        for (size_t i = 0; argc == 3 && i < opts.as.record.count; i++) {
            RecordField *f = &opts.as.record.fields[i];
            const char *fname = f->name ? f->name : "";
            if (strcmp(fname, "part") == 0) {
                if (!f->value || f->value->kind != VALUE_STRING) {
                    qt_raise("ui.capture expects `part` as a part's name, as "
                             "text");
                    value_free(win); value_free(target); value_free(opts);
                    return value_null();
                }
                part = f->value->as.string;
            } else if (strcmp(fname, "scale") == 0) {
                /* A CAP, because a typo of 20 for 2 asks for an image 400
                 * times the window's area, which fails slowly, deep in Qt. 8
                 * is a 1,000-pixel part at 8,000: beyond any page. */
                if (!f->value || f->value->kind != VALUE_NUMBER ||
                    !(f->value->as.num.value > 0) ||
                    f->value->as.num.value > 8) {
                    qt_raise("ui.capture expects `scale` as a number above 0 "
                             "and at most 8");
                    value_free(win); value_free(target); value_free(opts);
                    return value_null();
                }
                scale = f->value->as.num.value;
            } else {
                const char *near = gb_nearest_word(fname, capture_opts);
                if (near) {
                    snprintf(message, sizeof(message),
                             "ui.capture does not know the option `%s` -- did "
                             "you mean `%s`?", fname, near);
                } else {
                    snprintf(message, sizeof(message),
                             "ui.capture does not know the option `%s`. It "
                             "takes part and scale", fname);
                }
                qt_raise(message);
                value_free(win); value_free(target); value_free(opts);
                return value_null();
            }
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(target); value_free(opts);
            return value_null();
        }
        char *png = NULL;
        long len = 0;
        int width = 0, height = 0;
        err[0] = '\0';
        int ok = ui->capture(root, part, scale, &png, &len, &width, &height,
                               err, sizeof(err));
        value_free(win); value_free(opts);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.capture: %s",
                     err[0] ? err : "the window could not be captured");
            qt_raise(message);
            value_free(target);
            return value_null();
        }
        Value bytes = value_string_n(png, (size_t)len);
        free(png);
        Value wrote = file_write_text("write", value_copy(target), bytes);
        value_free(wrote);
        if (error_action_pending()) {
            value_free(target);
            return value_null();
        }
        Value answer = value_record(NULL, 0);
        record_set(&answer, "file", target);
        record_set(&answer, "width", value_number((double)width));
        record_set(&answer, "height", value_number((double)height));
        return answer;
    }

    if (CALL_IS(expr, has_icon)) {
        if (argc != 2) {
            qt_raise("ui.has_icon expects a window and a part's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        if (!qt_window_record(&win, "has_icon") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.has_icon expects the part's name as text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        int has = 0;
        err[0] = '\0';
        int ok = ui->has_icon(root, which.as.string, &has, err, sizeof(err));
        value_free(win); value_free(which);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.has_icon: %s",
                     err[0] ? err : "that part could not be asked");
            qt_raise(message);
            return value_null();
        }
        return value_bool(has);
    }

    /* HOW MANY ROWS AN ASKING TABLE HAS. A VERB AND NOT PART OF THE
     * DECLARATION, because it changes: a results grid is refilled by every
     * query, so a count fixed when the window opened would be wrong the first
     * time anybody ran a second one. Setting it also tells Qt to re-ask for
     * everything, which is how "the data changed" is said -- there is no
     * `ui.refresh` for an asking table because the count IS the refresh.
     *
     * READ WITH NO COUNT, which is the only way to observe that a set took --
     * the shape `ui.menus` already has. */
    if (CALL_IS(expr, rows)) {
        if (argc != 2 && argc != 3) {
            qt_raise("ui.rows expects a window, a table's name and optionally "
                     "how many rows it now has");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        int setting = 0, howmany = 0;
        if (argc == 3) {
            Value n = eval_expr(expr->as.call.args.items[2]);
            if (error_action_pending()) {
                value_free(win); value_free(which); value_free(n);
                return value_null();
            }
            if (n.kind != VALUE_NUMBER) {
                qt_raise("ui.rows expects the number of rows as a number");
                value_free(win); value_free(which); value_free(n);
                return value_null();
            }
            howmany = (int)n.as.num.value;
            value_free(n);
            if (howmany < 0) {
                /* REFUSED RATHER THAN CLAMPED: a negative count is a mistake
                 * in the program's own arithmetic, and silently showing an
                 * empty table would hide it. */
                qt_raise("ui.rows: a table cannot have fewer than no rows");
                value_free(win); value_free(which);
                return value_null();
            }
            setting = 1;
        }
        if (!qt_window_record(&win, "rows") || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.rows expects the table's name as text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        err[0] = '\0';
        int ok;
        if (setting) {
            ok = ui->virtual_rows(root, which.as.string, howmany, err,
                                    sizeof(err));
        } else {
            ok = ui->virtual_row_count(root, which.as.string, &howmany, err,
                                         sizeof(err));
        }
        value_free(win); value_free(which);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.rows: %s",
                     err[0] ? err : "that table could not be asked");
            qt_raise(message);
            return value_null();
        }
        return setting ? value_bool(1) : value_number(howmany);
    }

    if (CALL_IS(expr, scrolled) || CALL_IS(expr, scroll_to)) {
        int writing = CALL_IS(expr, scroll_to);
        size_t want = writing ? 3 : 2;
        if (argc != want) {
            qt_raise(writing
                         ? "ui.scroll_to expects a window, a part's name and a "
                           "position"
                         : "ui.scrolled expects a window and a part's name");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(win); value_free(which);
            return value_null();
        }
        double at = 0;
        if (writing) {
            Value pos = eval_expr(expr->as.call.args.items[2]);
            if (error_action_pending()) {
                value_free(win); value_free(which); value_free(pos);
                return value_null();
            }
            if (pos.kind != VALUE_NUMBER) {
                qt_raise("ui.scroll_to expects the position as a number");
                value_free(win); value_free(which); value_free(pos);
                return value_null();
            }
            at = pos.as.num.value;
            value_free(pos);
        }
        if (!qt_window_record(&win, writing ? "scroll_to" : "scrolled") ||
            which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("that verb expects the part's name as text");
            }
            value_free(win); value_free(which);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        err[0] = '\0';
        int ok;
        if (writing) {
            ok = ui->scroll_to(root, which.as.string, at, err, sizeof(err));
        } else {
            ok = ui->scrolled(root, which.as.string, &at, err, sizeof(err));
        }
        value_free(win); value_free(which);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.%s: %s", verb,
                     err[0] ? err : "that part could not be reached");
            qt_raise(message);
            return value_null();
        }
        if (writing) {
            return value_bool(1);
        }
        /* 1 MEANS FOUND AND NOT SCROLLABLE, 2 MEANS A POSITION. */
        return ok == 2 ? value_number(at) : value_unknown();
    }

    /* TEXT ADDED TO THE END of a `memo` or `source`, the view kept
     * (scifi-writer, 2026-12-01: a draft streamed in by writing the whole
     * text again, and every write put the view back at the top). A view
     * showing the end follows it; one a person scrolled away stays. The value
     * is rendered as `print` renders it, as `ui.write` does. */
    if (CALL_IS(expr, append)) {
        if (argc != 3) {
            qt_raise("ui.append expects a window, a memo's or source's name and the text to add");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value more = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(more);
            return value_null();
        }
        const char *wname = qt_window_record(&win, "append") ? qt_record_text(&win, "name") : NULL;
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root || which.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise(root ? "ui.append expects the part's name as text"
                              : "ui.append: that window is not open");
            }
            value_free(win); value_free(which); value_free(more);
            return value_null();
        }
        Value text = builtin_string_value(more);
        err[0] = '\0';
        int ok = !error_action_pending() &&
                 ui->append_text(root, which.as.string,
                                 text.kind == VALUE_STRING ? text.as.string : "", err, sizeof(err));
        value_free(text);
        value_free(win); value_free(which);
        if (!ok) {
            if (!error_action_pending()) {
                snprintf(message, sizeof(message), "ui.append: %s",
                         err[0] ? err : "that part could not be added to");
                qt_raise(message);
            }
            return value_null();
        }
        return value_bool(1);
    }

    /* TURN THE WHEEL, for a program driving itself -- and it answers whether
     * anything CLAIMED the event, which is the only thing that makes
     * `ui.swallow` observable: a QPlainTextEdit has no scroll position a
     * program can read. */
    if (CALL_IS(expr, scroll)) {
        if (argc != 3 && argc != 4) {
            qt_raise("ui.scroll expects a window, a part's name, how many "
                     "notches and optionally a modifier");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value turn = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win); value_free(which); value_free(turn);
            return value_null();
        }
        if (!qt_window_record(&win, "scroll") || which.kind != VALUE_STRING ||
            turn.kind != VALUE_NUMBER) {
            if (!error_action_pending()) {
                qt_raise("ui.scroll expects the part's name as text and the "
                         "notches as a number");
            }
            value_free(win); value_free(which); value_free(turn);
            return value_null();
        }
        double notches = turn.as.num.value;
        value_free(turn);
        /* MEASURED IN QT'S OWN UNITS, because a fraction small enough rounds
         * to no event at all -- and "it turned by nothing" is a mistake about
         * the argument rather than a wheel that did not move. */
        if ((int)(notches * 120) == 0) {
            qt_raise("ui.scroll: a wheel turns by at least one notch");
            value_free(win); value_free(which);
            return value_null();
        }
        int mods = 0;
        if (argc == 4) {
            Value mv = eval_expr(expr->as.call.args.items[3]);
            if (error_action_pending()) {
                value_free(win); value_free(which); value_free(mv);
                return value_null();
            }
            if (mv.kind != VALUE_STRING) {
                qt_raise("ui.scroll expects the modifier as text");
                value_free(win); value_free(which); value_free(mv);
                return value_null();
            }
            /* A CLOSED SET, REFUSED BY NAME. Four words is a vocabulary that
             * CAN be closed, and a misspelled modifier silently ignored is a
             * driving verb that sends a plain wheel while the author believes
             * they sent Ctrl+wheel -- which would make every check about the
             * plain case while reading as the modified one. */
            if (strcmp(mv.as.string, "ctrl") == 0) {
                mods = GB_UI_MOD_CTRL;
            } else if (strcmp(mv.as.string, "shift") == 0) {
                mods = GB_UI_MOD_SHIFT;
            } else if (strcmp(mv.as.string, "alt") == 0) {
                mods = GB_UI_MOD_ALT;
            } else {
                snprintf(message, sizeof(message),
                         "ui.scroll: `%s` is not a modifier -- use ctrl, "
                         "shift or alt", mv.as.string);
                qt_raise(message);
                value_free(win); value_free(which); value_free(mv);
                return value_null();
            }
            value_free(mv);
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        int claimed = 0;
        err[0] = '\0';
        if (!ui->scroll(root, which.as.string, notches, mods, &claimed, err,
                          sizeof(err))) {
            snprintf(message, sizeof(message), "ui.scroll: %s",
                     err[0] ? err : "that part could not be scrolled");
            qt_raise(message);
            value_free(win); value_free(which);
            return value_null();
        }
        value_free(win); value_free(which);
        return value_bool(claimed);
    }

    if (CALL_IS(expr, invoke)) {
        if (argc != 3) {
            qt_raise("ui.invoke expects a window, a part's name and a method");
            return value_null();
        }
        Value win = eval_expr(expr->as.call.args.items[0]);
        Value which = eval_expr(expr->as.call.args.items[1]);
        Value method = eval_expr(expr->as.call.args.items[2]);
        if (error_action_pending()) {
            value_free(win);
            value_free(which);
            value_free(method);
            return value_null();
        }
        if (!qt_window_record(&win, "invoke") ||
            which.kind != VALUE_STRING || method.kind != VALUE_STRING) {
            if (!error_action_pending()) {
                qt_raise("ui.invoke expects the part's name and the method as text");
            }
            value_free(win);
            value_free(which);
            value_free(method);
            return value_null();
        }
        if (!gb_ui_word_known(method.as.string, GB_UI_METHOD)) {
            char why[200];
            gb_ui_word_refusal(method.as.string, GB_UI_METHOD, why, sizeof(why));
            snprintf(message, sizeof(message), "ui.invoke: %s", why);
            qt_raise(message);
            value_free(win);
            value_free(which);
            value_free(method);
            return value_null();
        }
        const char *wname = qt_record_text(&win, "name");
        void *root = wname ? qt_window_find(wname) : NULL;
        if (!root) {
            snprintf(message, sizeof(message), "window `%s` is not open",
                     wname ? wname : "");
            qt_raise(message);
            value_free(win);
            value_free(which);
            value_free(method);
            return value_null();
        }
        err[0] = '\0';
        int ok = ui->invoke(root, which.as.string, method.as.string, err,
                              sizeof(err));
        value_free(win);
        value_free(which);
        value_free(method);
        if (!ok) {
            snprintf(message, sizeof(message), "ui.invoke: %s",
                     err[0] ? err : "that method could not be invoked");
            qt_raise(message);
            return value_null();
        }
        return value_bool(1);
    }

    if (CALL_IS(expr, run)) {
        if (argc != 0) {
            qt_raise("ui.run takes no arguments");
            return value_null();
        }
        if (!qt_begun) {
            qt_raise("ui.run has no window to run: call ui.open first");
            return value_null();
        }
        /* 50 ms is gBASIC'S OWN TICK, not a number chosen here:
         * webserver_run_event_loop polls with a 50 ms timeout, so a source
         * serviced on this timer is serviced exactly as often as it would have
         * been without Qt in the picture. */
        int rc = ui->run(50);
        if (error_action_pending()) {
            return value_null();
        }
        return value_number((double)rc);
    }

    if (CALL_IS(expr, stop)) {
        if (argc != 0) {
            qt_raise("ui.stop takes no arguments");
            return value_null();
        }
        ui->stop();
        return value_bool(1);
    }

    module_unknown_verb(message, sizeof(message), "ui", verb);
    qt_raise(message);
    return value_null();
}
