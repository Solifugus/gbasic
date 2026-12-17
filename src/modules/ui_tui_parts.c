/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
 *
 * THE TERMINAL BACKEND'S INCREMENT 4 (docs/tui_design.md §7): the parts that
 * hold rows or lists -- `table` (held, and `to ask`), `tree`, `choice` --
 * the furniture -- `menu` and its items, `popup`, `toolbar`, `status` --
 * and the regions -- `tabs`, `split`, `scroll`, `cells`. `#include`d at the
 * end of src/modules/ui_tui.c, whose core calls the `tuip_` hooks.
 *
 * ONE OVERLAY serves a choice's list, a menu's entries and a popup: a box
 * drawn over the window, taking every key and press until it closes. A menu
 * inside a menu is a second overlay beside the first.
 *
 * AN ASKING TABLE IS ASKED ONLY FOR WHAT IT SHOWS, once per frame: the cells
 * of its visible rows, collected before its columns are measured, so a
 * million rows cost a screenful (run_ui_ask holds the same of Qt). */

/* ---- small helpers ------------------------------------------------------------ */

static int tuip_is_grid(const TuiNode *n) {
    return tui_is(n, "table") || tui_is(n, "tree");
}

static long tuip_rows(const TuiNode *n) {
    return n->is_virtual ? n->vrows : n->nrows;
}

static void tuip_fire_copy(const char *handler) {
    char *h = handler ? copy_string(handler) : NULL;
    tui_fire(h);
    free(h);
}

/* the tab a handler is about (ui.which_tab), saved around nested handlers */
static int tuip_which = -1;

static void tuip_fire_tab(const char *handler, int tab) {
    int saved = tuip_which;
    tuip_which = tab;
    tuip_fire_copy(handler);
    tuip_which = saved;
}

/* the wheel event a handler is about (ui.wheel, ui.swallow) */
static int tuip_wheel_live = 0, tuip_wheel_swallowed = 0;
static double tuip_wheel_dy = 0, tuip_wheel_dx = 0;
static int tuip_wheel_ctrl = 0, tuip_wheel_shift = 0, tuip_wheel_alt = 0;

/* A cell's text: a held table's, or asked of the program for an asking one
 * (malloc'd; an empty cell when the function is gone or raised). */
static char *tuip_cell(TuiNode *t, long row, int col) {
    if (row < 0 || col < 0 || col >= t->ncols || row >= tuip_rows(t)) {
        return NULL;
    }
    if (t->is_virtual) {
        char *text = NULL;
        if (tui_g_cell && t->cell_fn && tui_g_cell(t->cell_fn, (int)row, col, NULL, &text)) {
            return text ? text : copy_string("");
        }
        return copy_string("");
    }
    const char *c = t->cells[(size_t)row * (size_t)t->ncols + (size_t)col];
    return copy_string(c ? c : "");
}

/* what a cell shows: a check cell its box */
static char *tuip_shown(TuiNode *t, long row, int col) {
    if (t->checks && !t->is_virtual && row >= 0 && row < t->nrows && col >= 0 && col < t->ncols &&
        t->checks[(size_t)row * t->ncols + col]) {
        const char *c = t->cells[(size_t)row * t->ncols + col];
        return copy_string(c && strcmp(c, "true") == 0 ? "[x]" : "[ ]");
    }
    return tuip_cell(t, row, col);
}

/* a collapsible group opened or shut (§3 #10), `changed` when it moved, as
 * Qt's group box says `toggled` */
static void tuip_group_turn(TuiNode *g, int shut) {
    if (!!g->collapsed == !!shut) {
        return;
    }
    g->collapsed = shut != 0;
    if (shut && tui_focus && tui_focus != g && tui_within(tui_focus, g)) {
        tui_focus = g;   /* what had the focus is not there now */
    }
    tui_dirty = 1;
    tuip_fire_copy(g->on_changed);
}

/* a clearable field emptied by Escape or its × (§3 #12) */
static void tuip_field_clear(TuiNode *f) {
    tui_set(&f->text, "");
    f->caret = 0;
    f->scroll = 0;
    tui_field_changed(f);
}

static void tuip_select(TuiNode *t, long row, int announce) {
    long rows = tuip_rows(t);
    if (row >= rows) {
        row = rows - 1;
    }
    if (row < -1) {
        row = -1;
    }
    int changed = t->selected != row;
    t->selected = (int)row;
    if (row >= 0) {
        int shown = t->h - (t->headings ? 1 : 0);
        if (shown < 1) {
            shown = 1;
        }
        if (row < t->top) {
            t->top = (int)row;
        } else if (row >= t->top + shown) {
            t->top = (int)row - shown + 1;
        }
    }
    tui_dirty = 1;
    /* a table choosing many chooses by its marks; its cursor says nothing */
    if (changed && announce && !t->multi) {
        tuip_fire_copy(t->on_chosen);
    }
}

/* ---- many chosen, and check cells (docs/ui_widgets_1_0.md §3 #7) ---------------- */

static int tuip_marked(const TuiNode *t, long row) {
    return t->marks && row >= 0 && row < t->marks_cap && t->marks[row];
}

static void tuip_mark(TuiNode *t, long row, int on) {
    if (row < 0) {
        return;
    }
    if (row >= t->marks_cap) {
        if (!on) {
            return;
        }
        long cap = t->marks_cap ? t->marks_cap : 64;
        while (cap <= row) {
            cap *= 2;
        }
        unsigned char *m = realloc(t->marks, (size_t)cap);
        if (!m) {
            abort();
        }
        memset(m + t->marks_cap, 0, (size_t)(cap - t->marks_cap));
        t->marks = m;
        t->marks_cap = cap;
    }
    t->marks[row] = (unsigned char)(on != 0);
    tui_dirty = 1;
}

/* every mark at or past `from` dropped; answers whether one went */
static int tuip_marks_cut(TuiNode *t, long from) {
    int went = 0;
    for (long i = from < 0 ? 0 : from; i < t->marks_cap; i++) {
        went |= t->marks[i];
        t->marks[i] = 0;
    }
    return went;
}

static void tuip_mark_toggle(TuiNode *t, long row) {
    tuip_mark(t, row, !tuip_marked(t, row));
    tuip_fire_copy(t->on_chosen);
}

static int tuip_is_check(const TuiNode *t, long row, int col) {
    return t->checks && !t->is_virtual && row >= 0 && row < t->nrows && col >= 0 && col < t->ncols &&
           t->checks[(size_t)row * t->ncols + col];
}

/* a person's tick, where the table takes editing as Qt's does */
static int tuip_grid_editable(const TuiNode *t) {
    return !t->display_only && !t->is_virtual && !t->is_tree && t->enabled;
}

/* TYPING INTO A CELL of a held `to edit` table, as Qt's: F2, or a key that
 * types (it replaces the cell, Qt's AnyKeyPressed), starts it; Enter puts
 * it in the cell, `changed` when it moved; Escape leaves the cell as it
 * was; Up and Down put it in and move. */
static void tuip_cell_begin(TuiNode *t, const char *with) {
    char *now = tuip_cell(t, t->selected, t->current_col);
    free(t->etext);
    t->etext = with ? copy_string(with) : (now ? now : copy_string(""));
    if (with) {
        free(now);
    }
    t->ecaret = strlen(t->etext);
    t->editing = 1;
    tui_dirty = 1;
}

static void tuip_cell_end(TuiNode *t, int keep) {
    if (!t->editing) {
        return;
    }
    t->editing = 0;
    tui_dirty = 1;
    if (!keep || t->selected < 0 || t->selected >= t->nrows) {
        return;
    }
    char **c = &t->cells[(size_t)t->selected * t->ncols + t->current_col];
    int moved = strcmp(*c ? *c : "", t->etext ? t->etext : "") != 0;
    tui_set(c, t->etext ? t->etext : "");
    if (moved) {
        tuip_fire_copy(t->on_changed);
    }
}

static int tuip_cell_key(TuiNode *t, const TermEvent *ev) {
    const char *k = ev->key;
    char *s = t->etext;
    size_t len = strlen(s);
    if (strcmp(k, "enter") == 0) {
        tuip_cell_end(t, 1);
        return 1;
    }
    if (strcmp(k, "escape") == 0) {
        tuip_cell_end(t, 0);
        return 1;
    }
    if (strcmp(k, "up") == 0 || strcmp(k, "down") == 0) {
        tuip_cell_end(t, 1);
        return 0;   /* and the grid moves */
    }
    if (strcmp(k, "left") == 0 && t->ecaret > 0) {
        do { t->ecaret--; } while (t->ecaret > 0 && ((unsigned char)s[t->ecaret] & 0xC0) == 0x80);
    } else if (strcmp(k, "right") == 0 && t->ecaret < len) {
        do { t->ecaret++; } while (t->ecaret < len && ((unsigned char)s[t->ecaret] & 0xC0) == 0x80);
    } else if (strcmp(k, "home") == 0) {
        t->ecaret = 0;
    } else if (strcmp(k, "end") == 0) {
        t->ecaret = len;
    } else if (strcmp(k, "backspace") == 0 && t->ecaret > 0) {
        size_t from = t->ecaret;
        do { from--; } while (from > 0 && ((unsigned char)s[from] & 0xC0) == 0x80);
        memmove(s + from, s + t->ecaret, len - t->ecaret + 1);
        t->ecaret = from;
    } else if (ev->text[0] && !(ev->mods & (TERM_MOD_CTRL | TERM_MOD_ALT))) {
        size_t add = strlen(ev->text);
        char *grown = realloc(s, len + add + 1);
        if (!grown) {
            abort();
        }
        memmove(grown + t->ecaret + add, grown + t->ecaret, len - t->ecaret + 1);
        memcpy(grown + t->ecaret, ev->text, add);
        t->etext = grown;
        t->ecaret += add;
    } else if (!((ev->mods & TERM_MOD_CTRL) && strcmp(k, "q") == 0)) {
        return 1;   /* held by the cell, as an editor holds the keys */
    } else {
        tuip_cell_end(t, 1);
        return 0;
    }
    tui_dirty = 1;
    return 1;
}

static void tuip_check_toggle(TuiNode *t, long row, int col) {
    char **c = &t->cells[(size_t)row * t->ncols + col];
    tui_set(c, *c && strcmp(*c, "true") == 0 ? "false" : "true");
    tui_dirty = 1;
    tuip_fire_copy(t->on_changed);
}

/* the `calendar` part's own (below, with the date popup's) */
static void tuip_calendar_ymd(const TuiNode *n, int *y, int *m, int *d);
static void tuip_calendar_set(TuiNode *n, int y, int m, int d);
static int tuip_calendar_key(TuiNode *n, const char *k);
static void tuip_month_cell(int x, int y, int year, int month, int day, int *cx, int *cy);
static void tuip_month_draw(int x, int y, int year, int month, int day, TermStyle box, TermStyle sel);

/* ---- the overlay ------------------------------------------------------------------ */

typedef struct {
    TuiNode *owner;     /* a choice, a menu or a popup */
    int x, y, w, h;
    int at;             /* the entry under the cursor */
    int bar_index;      /* the bar menu it hangs from, or -1 */
} TuiOverlay;

static TuiOverlay tuip_ov[6];
static int tuip_nov = 0;

static int tuip_overlay_open(void) {
    return tuip_nov > 0;
}

static void tuip_overlay_close_all(void) {
    tuip_nov = 0;
    tui_dirty = 1;
}

/* the entries an overlay lists: a choice's items, or a menu's kids */
static int tuip_entry_count(const TuiOverlay *o) {
    return tui_is(o->owner, "choice") ? o->owner->nitems : o->owner->nkids;
}

static int tuip_entry_usable(const TuiOverlay *o, int i) {
    if (tui_is(o->owner, "choice")) {
        return 1;
    }
    TuiNode *k = o->owner->kids[i];
    return k->visible && k->enabled && !tui_is(k, "separator");
}

static const char *tuip_entry_text(const TuiOverlay *o, int i) {
    if (tui_is(o->owner, "choice")) {
        return o->owner->items[i];
    }
    TuiNode *k = o->owner->kids[i];
    return k->title ? k->title : (k->text ? k->text : (k->label ? k->label : ""));
}

static int tuip_entry_visible(const TuiOverlay *o, int i) {
    return tui_is(o->owner, "choice") || o->owner->kids[i]->visible;
}

static void tuip_overlay_push(TuiNode *owner, int x, int y, int bar_index) {
    if (tuip_nov >= (int)(sizeof tuip_ov / sizeof tuip_ov[0])) {
        return;
    }
    TuiOverlay *o = &tuip_ov[tuip_nov];
    memset(o, 0, sizeof *o);
    o->owner = owner;
    o->bar_index = bar_index;
    int w = 4, h = 0;
    int n = tuip_entry_count(o);
    for (int i = 0; i < n; i++) {
        if (!tuip_entry_visible(o, i)) {
            continue;
        }
        int cw = tui_text_cells(tuip_entry_text(o, i)) + 4;
        if (!tui_is(owner, "choice")) {
            TuiNode *k = owner->kids[i];
            if (k->shortcut) {
                cw += tui_text_cells(k->shortcut) + 2;
            }
            if (k->checkable) {
                cw += 4;
            }
        }
        if (cw > w) {
            w = cw;
        }
        h++;
    }
    h += 2;
    if (x + w > tui_screen.columns) {
        x = tui_screen.columns - w;
    }
    if (y + h > tui_screen.rows) {
        y = tui_screen.rows - h;
    }
    o->x = x < 0 ? 0 : x;
    o->y = y < 0 ? 0 : y;
    o->w = w;
    o->h = h;
    o->at = -1;
    for (int i = 0; i < n; i++) {
        if (tuip_entry_visible(o, i) && tuip_entry_usable(o, i)) {
            o->at = i;
            break;
        }
    }
    if (tui_is(owner, "choice") && owner->index >= 0) {
        o->at = owner->index;
    }
    tuip_nov++;
    tui_dirty = 1;
}

static void tuip_overlay_draw(void) {
    for (int k = 0; k < tuip_nov; k++) {
        TuiOverlay *o = &tuip_ov[k];
        TermStyle box = tui_style(tui_fg, tui_ctl, tui_ctl == TERM_DEFAULT ? TERM_REVERSE : 0);
        TermStyle sel = tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? TERM_BOLD : 0);
        tui_fill(o->x, o->y, o->w, o->h, box);
        int row = o->y + 1, n = tuip_entry_count(o);
        for (int i = 0; i < n; i++) {
            if (!tuip_entry_visible(o, i)) {
                continue;
            }
            TermStyle st = i == o->at ? sel : box;
            if (!tuip_entry_usable(o, i) && !tui_is(o->owner, "choice") &&
                !tui_is(o->owner->kids[i], "separator")) {
                st.attrs |= TERM_DIM;
            }
            tui_fill(o->x + 1, row, o->w - 2, 1, st);
            if (!tui_is(o->owner, "choice") && tui_is(o->owner->kids[i], "separator")) {
                for (int c = 1; c < o->w - 1; c++) {
                    tui_put_clipped(o->x + c, row, 1, "\xE2\x94\x80", box);
                }
            } else {
                int x = o->x + 2;
                if (!tui_is(o->owner, "choice") && o->owner->kids[i]->checkable) {
                    tui_put_clipped(x, row, 4, o->owner->kids[i]->checked ? "[x]" : "[ ]", st);
                    x += 4;
                }
                tui_put_clipped(x, row, o->w - (x - o->x) - 1, tuip_entry_text(o, i), st);
                if (!tui_is(o->owner, "choice")) {
                    TuiNode *e = o->owner->kids[i];
                    const char *right = tui_is(e, "menu") ? "\xE2\x96\xB8" : e->shortcut;
                    if (right) {
                        int rw = tui_text_cells(right);
                        tui_put_clipped(o->x + o->w - 2 - rw, row, rw, right, st);
                    }
                }
            }
            row++;
        }
    }
}

static void tuip_item_press(TuiNode *item) {
    if (!item || !item->enabled || !item->visible) {
        return;
    }
    if (item->checkable) {
        item->checked = !item->checked;
    }
    tuip_overlay_close_all();
    tuip_fire_copy(item->on_pressed);
    if (item->checkable) {
        tuip_fire_copy(item->on_changed);
    }
}

/* An editable choice's text put (§3 #8): an item of its list becomes the
 * one chosen, anything else is shown with none; `changed` when the text
 * moved, as Qt's currentTextChanged says it. */
static void tuip_combo_put(TuiNode *c, const char *text, int index) {
    int moved = strcmp(c->text ? c->text : "", text) != 0;
    tui_set(&c->text, text);
    c->caret = strlen(text);
    c->scroll = 0;
    c->index = index;
    tui_dirty = 1;
    if (moved) {
        tuip_fire_copy(c->on_changed);
    }
}

static int tuip_combo_find(const TuiNode *c, const char *text) {
    for (int i = 0; i < c->nitems; i++) {
        if (strcmp(c->items[i], text) == 0) {
            return i;
        }
    }
    return -1;
}

static void tuip_choice_pick(TuiNode *c, int index) {
    if (index < 0 || index >= c->nitems) {
        return;
    }
    if (c->editable) {
        tuip_combo_put(c, c->items[index], index);
        tuip_fire_copy(c->on_activated);
        return;
    }
    int changed = c->index != index;
    c->index = index;
    tui_dirty = 1;
    if (changed) {
        tuip_fire_copy(c->on_changed);
    }
    tuip_fire_copy(c->on_activated);
}

static void tuip_overlay_step(TuiOverlay *o, int dir) {
    int n = tuip_entry_count(o);
    for (int tries = 0; tries < n; tries++) {
        o->at = ((o->at < 0 ? (dir > 0 ? -1 : 0) : o->at) + dir + n) % n;
        if (tuip_entry_visible(o, o->at) && tuip_entry_usable(o, o->at)) {
            break;
        }
    }
    tui_dirty = 1;
}

static TuiNode *tuip_menubar(TuiNode *root);
static void tuip_open_bar_menu(TuiNode *root, int index);

static void tuip_overlay_choose(TuiOverlay *o) {
    if (o->at < 0) {
        return;
    }
    if (tui_is(o->owner, "choice")) {
        TuiNode *c = o->owner;
        int at = o->at;
        tuip_overlay_close_all();
        tuip_choice_pick(c, at);
        return;
    }
    TuiNode *e = o->owner->kids[o->at];
    if (tui_is(e, "menu")) {
        int row = o->y + 1;
        for (int i = 0; i < o->at; i++) {
            row += tuip_entry_visible(o, i);
        }
        tuip_overlay_push(e, o->x + o->w - 1, row - 1, -1);
        return;
    }
    tuip_item_press(e);
}

static int tuip_overlay_key(const TermEvent *ev) {
    TuiOverlay *o = &tuip_ov[tuip_nov - 1];
    const char *k = ev->key;
    if (strcmp(k, "escape") == 0) {
        tuip_nov--;
        tui_dirty = 1;
        return 1;
    }
    if (strcmp(k, "down") == 0 || (strcmp(k, "tab") == 0 && !(ev->mods & TERM_MOD_SHIFT))) {
        tuip_overlay_step(o, 1);
        return 1;
    }
    if (strcmp(k, "up") == 0 || strcmp(k, "tab") == 0) {
        tuip_overlay_step(o, -1);
        return 1;
    }
    if (strcmp(k, "enter") == 0 || strcmp(k, "space") == 0) {
        tuip_overlay_choose(o);
        return 1;
    }
    if (strcmp(k, "right") == 0) {
        if (o->at >= 0 && !tui_is(o->owner, "choice") && tui_is(o->owner->kids[o->at], "menu")) {
            tuip_overlay_choose(o);
        } else if (tuip_ov[0].bar_index >= 0) {
            TuiNode *root = tui_top();
            int next = tuip_ov[0].bar_index + 1;
            TuiNode *bar = tuip_menubar(root);
            if (bar && bar->nkids) {
                tuip_open_bar_menu(root, next % bar->nkids);
            }
        }
        return 1;
    }
    if (strcmp(k, "left") == 0) {
        if (tuip_nov > 1) {
            tuip_nov--;
            tui_dirty = 1;
        } else if (tuip_ov[0].bar_index >= 0) {
            TuiNode *root = tui_top();
            TuiNode *bar = tuip_menubar(root);
            if (bar && bar->nkids) {
                tuip_open_bar_menu(root, (tuip_ov[0].bar_index - 1 + bar->nkids) % bar->nkids);
            }
        }
        return 1;
    }
    return 1;     /* an open overlay takes every key */
}

static int tuip_overlay_mouse(const TermEvent *ev) {
    if (strcmp(ev->action, "press") != 0) {
        return 1;
    }
    int x = ev->column - 1, y = ev->row - 1;
    for (int k = tuip_nov - 1; k >= 0; k--) {
        TuiOverlay *o = &tuip_ov[k];
        if (x >= o->x && x < o->x + o->w && y > o->y && y < o->y + o->h - 1) {
            int row = o->y + 1, n = tuip_entry_count(o);
            for (int i = 0; i < n; i++) {
                if (!tuip_entry_visible(o, i)) {
                    continue;
                }
                if (row == y) {
                    tuip_nov = k + 1;
                    if (tuip_entry_usable(o, i)) {
                        o->at = i;
                        tuip_overlay_choose(o);
                    }
                    return 1;
                }
                row++;
            }
            return 1;
        }
    }
    tuip_overlay_close_all();
    return 1;
}

/* ---- the window's furniture: menu bar, toolbar, status --------------------------- */

static TuiNode *tuip_furniture(TuiNode *root, const char *word) {
    for (int i = 0; root && i < root->nkids; i++) {
        if (root->kids[i]->furniture && tui_is(root->kids[i], word)) {
            return root->kids[i];
        }
    }
    return NULL;
}

static TuiNode *tuip_menubar(TuiNode *root) {
    return tuip_furniture(root, "menubar");
}

static void tuip_content(TuiNode *root, int *top, int *bottom) {
    TuiNode *bar = tuip_menubar(root);
    if (bar && bar->nkids) {
        (*top)++;
    }
    TuiNode *tb = tuip_furniture(root, "toolbar");
    if (tb && tb->visible) {
        (*top)++;
    }
    TuiNode *st = tuip_furniture(root, "status");
    if (st && st->visible) {
        (*bottom)--;
    }
}

/* where each bar menu's title starts, 0-based */
static int tuip_bar_x(TuiNode *bar, int index) {
    int x = (bar->parent ? bar->parent->fx : 0) + 1;
    for (int i = 0; i < index && i < bar->nkids; i++) {
        x += tui_text_cells(bar->kids[i]->title) + 2;
    }
    return x;
}

static void tuip_open_bar_menu(TuiNode *root, int index) {
    TuiNode *bar = tuip_menubar(root);
    if (!bar || index < 0 || index >= bar->nkids) {
        return;
    }
    tuip_nov = 0;
    tuip_overlay_push(bar->kids[index], tuip_bar_x(bar, index) - 1, root->fy + 2, index);
}

static void tuip_furniture_draw(TuiNode *root) {
    int row = root->fy + 1;
    TuiNode *bar = tuip_menubar(root);
    TermStyle plain = tui_style(tui_fg, tui_bg, 0);
    TermStyle barst = tui_style(tui_fg, tui_ctl, tui_ctl == TERM_DEFAULT ? TERM_REVERSE : 0);
    if (bar && bar->nkids) {
        tui_fill(root->fx, row, root->fw, 1, barst);
        for (int i = 0; i < bar->nkids; i++) {
            TermStyle st = barst;
            if (tuip_nov && tuip_ov[0].bar_index == i) {
                st = tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? TERM_BOLD : 0);
            }
            tui_put_clipped(tuip_bar_x(bar, i), row, tui_text_cells(bar->kids[i]->title),
                            bar->kids[i]->title, st);
        }
        row++;
    }
    TuiNode *tb = tuip_furniture(root, "toolbar");
    if (tb && tb->visible) {
        int x = root->fx;
        for (int i = 0; i < tb->nkids; i++) {
            TuiNode *e = tb->kids[i];
            e->x = x;
            e->y = row;
            if (!e->visible) {
                e->w = 0;
                continue;
            }
            if (tui_is(e, "separator")) {
                tui_put_clipped(x, row, 1, "\xE2\x94\x82", plain);
                e->w = 1;
                x += 2;
                continue;
            }
            const char *t = e->text ? e->text : (e->label ? e->label : (e->name ? e->name : ""));
            size_t len = strlen(t) + 5;
            char *s = malloc(len);
            if (!s) {
                abort();
            }
            snprintf(s, len, e->checkable && e->checked ? "[*%s]" : "[ %s ]", t);
            e->w = tui_text_cells(s);
            tui_put_clipped(x, row, e->w, s, tui_style(tui_fg, tui_ctl, e->enabled ? 0 : TERM_DIM));
            free(s);
            x += e->w + 1;
        }
        row++;
    }
    TuiNode *st = tuip_furniture(root, "status");
    if (st && st->visible) {
        int y = root->fy + root->fh - 1;
        TermStyle sst = tui_style(tui_fg, tui_ctl, tui_ctl == TERM_DEFAULT ? TERM_REVERSE : 0);
        tui_fill(root->fx, y, root->fw, 1, sst);
        /* the status bar's texts, laid out as a row with its stretches */
        st->furniture = 0;
        tui_arrange_line(st, root->fx, y, root->fw, 1, 1);
        st->furniture = 1;
        for (int i = 0; i < st->nkids; i++) {
            TuiNode *k = st->kids[i];
            if (k->visible && tui_is(k, "text")) {
                tui_put_clipped(k->x, y, k->w, k->text, sst);
            }
        }
    }
}

static int tuip_window_key(TuiNode *root, const TermEvent *ev) {
    TuiNode *bar = tuip_menubar(root);
    if (bar && bar->nkids) {
        if (strcmp(ev->key, "f10") == 0) {
            tuip_open_bar_menu(root, 0);
            return 1;
        }
        if ((ev->mods & TERM_MOD_ALT) && ev->key[0] && !ev->key[1]) {
            for (int i = 0; i < bar->nkids; i++) {
                const char *t = bar->kids[i]->title ? bar->kids[i]->title : "";
                if (tolower((unsigned char)t[0]) == tolower((unsigned char)ev->key[0])) {
                    tuip_open_bar_menu(root, i);
                    return 1;
                }
            }
        }
    }
    /* Ctrl+PgUp and Ctrl+PgDn turn the page of the `tabs` holding the focus */
    if ((ev->mods & TERM_MOD_CTRL) && (strcmp(ev->key, "page_up") == 0 || strcmp(ev->key, "page_down") == 0)) {
        for (TuiNode *p = tui_focus; p; p = p->parent) {
            if (tui_is(p, "tabs") && p->nkids) {
                int to = (p->index + (strcmp(ev->key, "page_down") == 0 ? 1 : -1) + p->nkids) % p->nkids;
                p->index = to;
                tui_focus = p;
                tui_dirty = 1;
                tuip_fire_tab(p->on_changed, to);
                return 1;
            }
        }
    }
    return 0;
}

static int tuip_window_mouse(TuiNode *root, const TermEvent *ev) {
    if (strcmp(ev->action, "press") != 0 || ev->button != 1) {
        return 0;
    }
    int x = ev->column - 1, y = ev->row - 1;
    TuiNode *bar = tuip_menubar(root);
    int row = root->fy + 1;
    if (bar && bar->nkids) {
        if (y == row) {
            for (int i = 0; i < bar->nkids; i++) {
                int bx = tuip_bar_x(bar, i), bw = tui_text_cells(bar->kids[i]->title);
                if (x >= bx && x < bx + bw) {
                    tuip_open_bar_menu(root, i);
                    return 1;
                }
            }
            return 1;
        }
        row++;
    }
    TuiNode *tb = tuip_furniture(root, "toolbar");
    if (tb && tb->visible && y == row) {
        for (int i = 0; i < tb->nkids; i++) {
            TuiNode *e = tb->kids[i];
            if (e->visible && !tui_is(e, "separator") && x >= e->x && x < e->x + e->w) {
                tuip_item_press(e);
                return 1;
            }
        }
        return 1;
    }
    return 0;
}

/* ---- masked input (docs/ui_widgets_1_0.md §3 #11) ------------------------------------
 *
 * A field declaring `mask:` takes Qt's input-mask language, and reads and
 * writes as Qt's QLineEdit does with one (measured, scratchpad maskprobe):
 * the text is every place filled and every literal, the unfilled places left
 * out (`12--` of `999-99-9999` with two digits); a write puts each character
 * in the next place it fits, a literal it meets consumed and a character
 * fitting nowhere skipped; a key typed goes in the next place from the caret
 * that takes it, or nowhere. The field's shown text is the mask with blanks,
 * kept in `text` so drawing and the caret are a field's own. */

typedef struct {
    char cls;       /* 0 a literal; else 9 0 D d # H h B b A a N n X x */
    char cs;        /* '>' upper, '<' lower, 0 as typed */
    char lit[5];    /* a literal's codepoint */
    char val[5];    /* a place's codepoint, "" while empty */
} TuiMaskSlot;

struct TuiMask {
    TuiMaskSlot *slots;
    int n;
    char blank[5];
};

static size_t tuim_cp_len(const char *s) {
    size_t k = 1;
    while (s[k] && ((unsigned char)s[k] & 0xC0) == 0x80) {
        k++;
    }
    return k;
}

static int tuim_required(char c) {
    return c == '9' || c == 'D' || c == 'H' || c == 'B' || c == 'A' || c == 'N' || c == 'X';
}

static void tuim_free(TuiNode *n) {
    if (n->mask) {
        free(n->mask->slots);
        free(n->mask);
        n->mask = NULL;
    }
}

/* Qt's mask letters; anything else is a literal, `\` makes the next one so */
static struct TuiMask *tuim_parse(const char *mask) {
    struct TuiMask *m = calloc(1, sizeof *m);
    if (!m) {
        abort();
    }
    strcpy(m->blank, " ");
    const char *semi = NULL;
    for (const char *p = mask; *p; p += tuim_cp_len(p)) {
        if (*p == '\\' && p[1]) {
            p++;
            continue;
        }
        if (*p == ';') {
            semi = p;
            break;
        }
    }
    size_t end = semi ? (size_t)(semi - mask) : strlen(mask);
    if (semi && semi[1]) {
        size_t k = tuim_cp_len(semi + 1);
        memcpy(m->blank, semi + 1, k < 4 ? k : 4);
        m->blank[k < 4 ? k : 4] = 0;
    }
    m->slots = calloc(end + 1, sizeof *m->slots);
    if (!m->slots) {
        abort();
    }
    char cs = 0;
    for (size_t i = 0; i < end;) {
        char c = mask[i];
        if (c == '>' || c == '<') { cs = c; i++; continue; }
        if (c == '!') { cs = 0; i++; continue; }
        TuiMaskSlot *s = &m->slots[m->n++];
        s->cs = cs;
        if (c == '\\' && i + 1 < end) {
            i++;
            size_t k = tuim_cp_len(mask + i);
            memcpy(s->lit, mask + i, k < 4 ? k : 4);
            i += k;
        } else if (strchr("90Dd#HhBbAaNnXx", c)) {
            s->cls = c;
            i++;
        } else {
            size_t k = tuim_cp_len(mask + i);
            memcpy(s->lit, mask + i, k < 4 ? k : 4);
            i += k;
        }
    }
    return m;
}

/* whether a place takes this codepoint (ASCII classes, as Qt's are) */
static int tuim_takes(const TuiMaskSlot *s, const char *cp) {
    unsigned char c = (unsigned char)cp[0];
    int ascii = c < 0x80 && cp[1] == 0;
    switch (s->cls) {
    case '9': case '0': return ascii && isdigit(c);
    case 'D': case 'd': return ascii && c >= '1' && c <= '9';
    case '#': return ascii && (isdigit(c) || c == '+' || c == '-');
    case 'H': case 'h': return ascii && isxdigit(c);
    case 'B': case 'b': return ascii && (c == '0' || c == '1');
    case 'A': case 'a': return ascii && isalpha(c);
    case 'N': case 'n': return ascii && isalnum(c);
    case 'X': case 'x': return !(ascii && isspace(c));
    }
    return 0;
}

static void tuim_set(TuiMaskSlot *s, const char *cp, size_t k) {
    memcpy(s->val, cp, k < 4 ? k : 4);
    s->val[k < 4 ? k : 4] = 0;
    if (s->cs && k == 1) {
        s->val[0] = (char)(s->cs == '>' ? toupper((unsigned char)s->val[0])
                                        : tolower((unsigned char)s->val[0]));
    }
}

/* what a program reads: places filled and literals, empty places left out */
static char *tuim_text(const TuiNode *n) {
    size_t cap = 1;
    for (int i = 0; i < n->mask->n; i++) cap += 4;
    char *out = calloc(cap, 1);
    if (!out) abort();
    for (int i = 0; i < n->mask->n; i++) {
        const TuiMaskSlot *s = &n->mask->slots[i];
        strcat(out, s->cls ? s->val : s->lit);
    }
    return out;
}

/* the shown text, kept in `text`, the caret a byte offset into it */
static void tuim_show(TuiNode *n, int caret_slot) {
    struct TuiMask *m = n->mask;
    size_t cap = 1 + (size_t)m->n * 4;
    char *shown = calloc(cap, 1);
    if (!shown) abort();
    size_t caret = 0;
    for (int i = 0; i < m->n; i++) {
        if (i == caret_slot) caret = strlen(shown);
        const TuiMaskSlot *s = &m->slots[i];
        strcat(shown, s->cls ? (*s->val ? s->val : m->blank) : s->lit);
    }
    if (caret_slot >= m->n) caret = strlen(shown);
    free(n->text);
    n->text = shown;
    n->caret = caret;
    tui_dirty = 1;
}

static int tuim_slot_of(const TuiNode *n) {
    int at = 0;
    size_t b = 0;
    while (at < n->mask->n && b < n->caret) {
        b += tuim_cp_len(n->text + b);
        at++;
    }
    return at;
}

/* a write: each character in the next place it fits (Qt's setText) */
static void tuim_put(TuiNode *n, const char *text) {
    struct TuiMask *m = n->mask;
    for (int i = 0; i < m->n; i++) m->slots[i].val[0] = 0;
    int pos = 0;
    for (const char *p = text; *p && pos < m->n;) {
        size_t k = tuim_cp_len(p);
        if (!m->slots[pos].cls) {
            if (strncmp(m->slots[pos].lit, p, k) == 0 && m->slots[pos].lit[k] == 0) {
                pos++;
                p += k;
                continue;
            }
            while (pos < m->n && !m->slots[pos].cls) pos++;
            if (pos >= m->n) break;
        }
        char cp[5] = {0};
        memcpy(cp, p, k < 4 ? k : 4);
        if (tuim_takes(&m->slots[pos], cp)) {
            tuim_set(&m->slots[pos], p, k);
            pos++;
        }
        p += k;
    }
    tuim_show(n, m->n);
}

/* a key typed at the caret: the next place from it that takes the key */
static int tuim_type(TuiNode *n, const char *cp) {
    struct TuiMask *m = n->mask;
    int at = tuim_slot_of(n);
    size_t k = strlen(cp);
    if (at < m->n && !m->slots[at].cls && strcmp(m->slots[at].lit, cp) == 0) {
        tuim_show(n, at + 1);   /* a separator typed steps over its own */
        return 0;
    }
    while (at < m->n && !m->slots[at].cls) at++;
    if (at >= m->n || !tuim_takes(&m->slots[at], cp)) {
        return 0;
    }
    tuim_set(&m->slots[at], cp, k);
    tuim_show(n, at + 1);
    return 1;
}

static int tuim_erase(TuiNode *n, int backwards) {
    struct TuiMask *m = n->mask;
    int at = tuim_slot_of(n);
    if (backwards) {
        if (at == 0) return 0;
        at--;
        while (at > 0 && !m->slots[at].cls) at--;
        if (!m->slots[at].cls) { tuim_show(n, at); return 0; }
    } else if (at >= m->n || !m->slots[at].cls) {
        return 0;
    }
    int had = m->slots[at].val[0] != 0;
    m->slots[at].val[0] = 0;
    tuim_show(n, at);
    return had;
}

static int tuim_complete(const TuiNode *n) {
    for (int i = 0; i < n->mask->n; i++) {
        const TuiMaskSlot *s = &n->mask->slots[i];
        if (s->cls && tuim_required(s->cls) && !s->val[0]) return 0;
    }
    return 1;
}

/* a program's write: changed when the text a program reads moved */
static int tuim_write(TuiNode *n, const char *text) {
    char *before = tuim_text(n);
    tuim_put(n, text);
    char *after = tuim_text(n);
    int moved = strcmp(before, after) != 0;
    free(before);
    free(after);
    if (moved) {
        tui_field_changed(n);
    }
    return 1;
}

/* a key on a masked field that may change it; moves are the field's own */
static int tuim_key(TuiNode *f, const TermEvent *ev) {
    const char *k = ev->key;
    char *before = tuim_text(f);
    int used = 1;
    if (strcmp(k, "backspace") == 0 || strcmp(k, "delete") == 0) {
        tuim_erase(f, strcmp(k, "backspace") == 0);
    } else if (strcmp(k, "u") == 0 && (ev->mods & TERM_MOD_CTRL)) {
        tuim_put(f, "");
    } else if (ev->text[0] && !(ev->mods & (TERM_MOD_CTRL | TERM_MOD_ALT))) {
        tuim_type(f, ev->text);
    } else {
        used = 0;
    }
    char *after = tuim_text(f);
    if (strcmp(before, after) != 0) {
        tui_field_changed(f);
    }
    free(before);
    free(after);
    return used;
}

/* ---- tables and trees: layout and drawing ------------------------------------------ */

/* Column widths from the headings and the rows shown; for an asking table
 * the cells shown are asked once, here, and kept in `shown`. */
static void tuip_grid_widths(TuiNode *t, char **shown, long first, int nshown, int *widths) {
    for (int c = 0; c < t->ncols; c++) {
        widths[c] = t->headings ? tui_text_cells(t->headers[c]) : 1;
        if (widths[c] < 3) {
            widths[c] = 3;
        }
    }
    for (int r = 0; r < nshown; r++) {
        for (int c = 0; c < t->ncols; c++) {
            const char *text = shown[(size_t)r * t->ncols + c];
            int w = tui_text_cells(text);
            if (c == 0 && t->is_tree && t->depths && first + r < t->nrows) {
                w += t->indent * t->depths[first + r] + (t->expanders ? 2 : 0);
            }
            if (w > widths[c]) {
                widths[c] = w;
            }
        }
    }
    for (int c = 0; c < t->ncols; c++) {
        if (widths[c] > 40) {
            widths[c] = 40;
        }
    }
}

/* A PICTURE IS NOT A TERMINAL'S (§3 #9, §6.3): it says what it would show,
 * and the window's walk has said so once (2129). Malloc'd. */
static char *tuip_picture_said(const TuiNode *n) {
    const char *f = n->text && *n->text ? n->text : NULL;
    const char *base = f ? strrchr(f, '/') : NULL;
#ifdef _WIN32
    const char *tuip_back = f ? strrchr(f, '\\') : NULL;
    if (f && (!base || (tuip_back && tuip_back > base))) {
        base = tuip_back;     /* either separator read; see eval.c dirname_copy */
    }
#endif
    base = base ? base + 1 : f;
    size_t len = (base ? strlen(base) : 0) + 48;
    char *s = malloc(len);
    if (!s) {
        abort();
    }
    if (base) {
        snprintf(s, len, "[picture %s: not shown in a terminal]", base);
    } else {
        snprintf(s, len, "[picture%s: not shown in a terminal]", n->svg && *n->svg ? " (SVG)" : "");
    }
    return s;
}

static int tuip_measure(TuiNode *n, int *w, int *h) {
    if (tuie_is(n)) {
        tuie_measure(n, w, h);
        return 1;
    }
    if (tuip_is_grid(n)) {
        *w = 0;
        for (int c = 0; c < n->ncols; c++) {
            *w += (tui_text_cells(n->headers[c]) > 6 ? tui_text_cells(n->headers[c]) : 6) + 1;
        }
        *w += n->multi ? 2 : 0;
        long rows = tuip_rows(n);
        *h = (n->headings ? 1 : 0) + (int)(rows < 3 ? 3 : (rows > 8 ? 8 : rows));
        return 1;
    }
    if (tui_is(n, "picture")) {
        char *s = tuip_picture_said(n);
        *w = tui_text_cells(s);
        *h = 1;
        free(s);
        return 1;
    }
    if (tui_is(n, "progress")) {
        /* `[` twenty cells `] 100%` */
        *w = 27 + (n->label && *n->label && n->parent && !tui_is(n->parent, "form")
                   ? tui_text_cells(n->label) + 1 : 0);
        *h = 1;
        return 1;
    }
    if (tui_is(n, "calendar")) {
        *w = 22 + (n->label && *n->label && n->parent && !tui_is(n->parent, "form")
                   ? tui_text_cells(n->label) + 1 : 0);
        *h = 8;
        return 1;
    }
    if (tui_is(n, "choice") && n->radios) {
        /* `(•) item` each, two cells between across; a line each down */
        int lw = n->label && *n->label && n->parent && !tui_is(n->parent, "form")
               ? tui_text_cells(n->label) + 1 : 0;
        int across = 0, widest = 0;
        for (int i = 0; i < n->nitems; i++) {
            int c = 4 + tui_text_cells(n->items[i]);
            across += c + (i ? 2 : 0);
            widest = c > widest ? c : widest;
        }
        *w = lw + (n->radios == 2 ? widest : across);
        *h = n->radios == 2 ? (n->nitems > 0 ? n->nitems : 1) : 1;
        return 1;
    }
    if (tui_is(n, "choice")) {
        int widest = 6;
        for (int i = 0; i < n->nitems; i++) {
            int c = tui_text_cells(n->items[i]);
            if (c > widest) {
                widest = c;
            }
        }
        *w = widest + 4 + (n->label && *n->label && n->parent && !tui_is(n->parent, "form")
                             ? tui_text_cells(n->label) + 1 : 0);
        *h = 1;
        return 1;
    }
    if (tui_is(n, "tabs")) {
        int line = 0;
        *w = *h = 0;
        for (int i = 0; i < n->nkids; i++) {
            int kw, kh;
            line += tui_text_cells(n->kids[i]->title) + 3;
            n->kids[i]->visible = 1;
            tui_measure(n->kids[i], &kw, &kh);
            if (kw > *w) *w = kw;
            if (kh > *h) *h = kh;
        }
        if (line > *w) {
            *w = line;
        }
        *h += 1;
        return 1;
    }
    if (tui_is(n, "tab")) {
        /* a page is a column */
        return 0;
    }
    if (tui_is(n, "split")) {
        *w = *h = 0;
        int panes = 0;
        for (int i = 0; i < n->nkids; i++) {
            int kw, kh;
            tui_measure(n->kids[i], &kw, &kh);
            if (!n->kids[i]->visible) {
                continue;
            }
            if (n->direction == 0) {
                *w += kw;
                if (kh > *h) *h = kh;
            } else {
                *h += kh;
                if (kw > *w) *w = kw;
            }
            panes++;
        }
        if (panes > 1) {
            if (n->direction == 0) *w += panes - 1;
            else *h += panes - 1;
        }
        return 1;
    }
    if (tui_is(n, "scroll")) {
        int kw = 0, kh = 0;
        if (n->nkids) {
            tui_measure(n->kids[0], &kw, &kh);
        }
        *w = kw;
        *h = kh < 3 ? kh : 3;   /* it scrolls, so it asks for little */
        return 1;
    }
    if (tui_is(n, "cells")) {
        int colw[64] = { 0 }, rowh[64] = { 0 };
        for (int r = 0; r < n->nkids && r < 64; r++) {
            TuiNode *row = n->kids[r];
            for (int i = 0; i < row->nkids; i++) {
                TuiNode *k = row->kids[i];
                int kw, kh;
                tui_measure(k, &kw, &kh);
                int c = k->grid_col;
                if (c < 0 || c >= 64) {
                    continue;
                }
                if (tui_has_caption(k)) {
                    int lw = tui_text_cells(k->label) + 1;
                    if (c > 0 && lw > colw[c - 1]) colw[c - 1] = lw;
                    kw -= lw;
                }
                if (k->across == 1 && kw > colw[c]) colw[c] = kw;
                if (k->down == 1 && kh > rowh[r]) rowh[r] = kh;
            }
        }
        *w = *h = 0;
        for (int i = 0; i < 64; i++) {
            *w += colw[i] ? colw[i] + 1 : 0;
            *h += rowh[i];
        }
        return 1;
    }
    return 0;
}

static int tuip_arrange(TuiNode *n, int x, int y, int w, int h) {
    if (tui_is(n, "tabs")) {
        int py = n->tab_side_bottom ? y : y + 1;
        for (int i = 0; i < n->nkids; i++) {
            tui_arrange(n->kids[i], x, py, w, h - 1);
        }
        return 1;
    }
    if (tui_is(n, "tab")) {
        tui_arrange_line(n, x, y, w, h, 0);
        return 1;
    }
    if (tui_is(n, "split")) {
        int panes = 0;
        for (int i = 0; i < n->nkids; i++) {
            panes += n->kids[i]->visible;
        }
        if (!panes) {
            return 1;
        }
        int room = (n->direction == 0 ? w : h) - (panes - 1);
        long weights[16] = { 0 }, total = 0;
        for (int i = 0, p = 0; i < n->nkids && p < 16; i++) {
            if (!n->kids[i]->visible) {
                continue;
            }
            if (n->nsizes == panes) {
                weights[p] = n->sizes[p];
            } else {
                int kw, kh;
                tui_measure(n->kids[i], &kw, &kh);
                weights[p] = (n->direction == 0 ? kw : kh) + 1;
            }
            total += weights[p++];
        }
        int at = n->direction == 0 ? x : y, used = 0;
        for (int i = 0, p = 0; i < n->nkids; i++) {
            TuiNode *k = n->kids[i];
            if (!k->visible) {
                continue;
            }
            int size = p == panes - 1 ? room - used
                                      : (total ? (int)(room * weights[p] / total) : room / panes);
            if (size < 0) {
                size = 0;
            }
            if (n->direction == 0) {
                tui_arrange(k, at, y, size, h);
            } else {
                tui_arrange(k, x, at, w, size);
            }
            at += size + 1;
            used += size;
            p++;
        }
        return 1;
    }
    if (tui_is(n, "scroll")) {
        if (n->nkids) {
            int kw, kh;
            tui_measure(n->kids[0], &kw, &kh);
            int max_off = kh - h;
            if (n->offset > max_off) n->offset = max_off;
            if (n->offset < 0) n->offset = 0;
            tui_arrange(n->kids[0], x, y - n->offset, w - 1, kh > h ? kh : h);
        }
        return 1;
    }
    if (tui_is(n, "cells")) {
        int colw[64] = { 0 }, rowh[64] = { 0 };
        for (int r = 0; r < n->nkids && r < 64; r++) {
            TuiNode *row = n->kids[r];
            for (int i = 0; i < row->nkids; i++) {
                TuiNode *k = row->kids[i];
                int kw, kh;
                tui_measure(k, &kw, &kh);
                int c = k->grid_col;
                if (c < 0 || c >= 64) {
                    continue;
                }
                if (tui_has_caption(k)) {
                    int lw = tui_text_cells(k->label) + 1;
                    if (c > 0 && lw > colw[c - 1]) colw[c - 1] = lw;
                    kw -= lw;
                }
                if (k->across == 1 && kw > colw[c]) colw[c] = kw;
                if (k->down == 1 && kh > rowh[r]) rowh[r] = kh;
            }
            if (!rowh[r]) rowh[r] = 1;
        }
        int colx[65];
        colx[0] = x;
        for (int c = 0; c < 64; c++) {
            colx[c + 1] = colx[c] + (colw[c] ? colw[c] + 1 : 0);
        }
        int rowy[65];
        rowy[0] = y;
        for (int r = 0; r < 64; r++) {
            rowy[r + 1] = rowy[r] + rowh[r];
        }
        for (int r = 0; r < n->nkids && r < 64; r++) {
            TuiNode *row = n->kids[r];
            row->x = x; row->y = rowy[r]; row->w = w; row->h = rowh[r];
            for (int i = 0; i < row->nkids; i++) {
                TuiNode *k = row->kids[i];
                int c = k->grid_col;
                if (c < 0 || c >= 64) {
                    continue;
                }
                int c0 = tui_has_caption(k) && c > 0 ? c - 1 : c;
                int c1 = c + k->across;
                int r1 = r + k->down;
                if (c1 > 64) c1 = 64;
                if (r1 > 64) r1 = 64;
                tui_arrange(k, colx[c0], rowy[r], colx[c1] - colx[c0] - 1, rowy[r1] - rowy[r]);
            }
        }
        return 1;
    }
    return 0;
}

static const char *tuip_align_of(TuiNode *t, int c) {
    char a = c < (int)sizeof t->aligns ? t->aligns[c] : 0;
    return a == 'r' ? "right" : a == 'c' ? "center" : "left";
}

static void tuip_put_aligned(int x, int y, int w, const char *text, char align, TermStyle st) {
    int tw = tui_text_cells(text);
    int pad = tw >= w ? 0 : (align == 'r' ? w - tw : align == 'c' ? (w - tw) / 2 : 0);
    tui_put_clipped(x + pad, y, w - pad, text, st);
}

static void tuip_grid_widths(TuiNode *t, char **shown, long first, int nshown, int *widths);

/* the column a press at screen column x lands in, from the widths the grid
   is drawn with, or -1 */
static int tuip_grid_col_at(TuiNode *t, int x) {
    int body = t->h - (t->headings ? 1 : 0);
    long rows = tuip_rows(t);
    int nshown = rows - t->top < body ? (int)(rows - t->top) : body;
    if (nshown < 0) nshown = 0;
    char **shown = calloc((size_t)(nshown ? nshown : 1) * (size_t)(t->ncols ? t->ncols : 1), sizeof(char *));
    if (!shown) {
        abort();
    }
    for (int r = 0; r < nshown; r++) {
        for (int c = 0; c < t->ncols; c++) {
            shown[(size_t)r * t->ncols + c] = tuip_shown(t, t->top + r, c);
        }
    }
    int widths[64] = { 0 };
    tuip_grid_widths(t, shown, t->top, nshown, widths);
    for (long i = 0; i < (long)nshown * t->ncols; i++) {
        free(shown[i]);
    }
    free(shown);
    int cx = t->x + (t->multi ? 2 : 0);
    for (int c = 0; c < t->ncols && c < 64; c++) {
        if (x >= cx && x < cx + widths[c] + 1) {
            return c;
        }
        cx += widths[c] + 1;
    }
    return -1;
}

static void tuip_draw_grid(TuiNode *t) {
    int body = t->h - (t->headings ? 1 : 0);
    if (body < 0) {
        body = 0;
    }
    long rows = tuip_rows(t);
    if (t->top > rows - body) t->top = (int)(rows - body);
    if (t->top < 0) t->top = 0;
    int nshown = rows - t->top < body ? (int)(rows - t->top) : body;
    if (nshown < 0) nshown = 0;
    char **shown = calloc((size_t)(nshown ? nshown : 1) * (size_t)(t->ncols ? t->ncols : 1), sizeof(char *));
    if (!shown) {
        abort();
    }
    for (int r = 0; r < nshown; r++) {
        for (int c = 0; c < t->ncols; c++) {
            shown[(size_t)r * t->ncols + c] = tuip_shown(t, t->top + r, c);
        }
    }
    int widths[64] = { 0 };
    tuip_grid_widths(t, shown, t->top, nshown, widths);
    int focused = tui_focus == t;
    TermStyle head = tui_style(tui_fg, tui_bg, TERM_BOLD | TERM_UNDERLINE);
    int y = t->y;
    int sx0 = tui_clip_x0, sy0 = tui_clip_y0, sx1 = tui_clip_x1, sy1 = tui_clip_y1;
    if (t->x > tui_clip_x0) tui_clip_x0 = t->x;
    if (t->y > tui_clip_y0) tui_clip_y0 = t->y;
    if (t->x + t->w < tui_clip_x1) tui_clip_x1 = t->x + t->w;
    if (t->y + t->h < tui_clip_y1) tui_clip_y1 = t->y + t->h;
    /* a table choosing many keeps two cells down its left for its marks */
    int gutter = t->multi ? 2 : 0;
    if (t->headings) {
        int x = t->x + gutter;
        for (int c = 0; c < t->ncols && c < 64; c++) {
            tuip_put_aligned(x, y, widths[c], t->headers[c], t->aligns[c], head);
            x += widths[c] + 1;
        }
        y++;
    }
    for (int r = 0; r < nshown; r++) {
        long row = t->top + r;
        unsigned attrs = (t->enabled ? 0 : TERM_DIM) | (t->striped && row % 2 ? TERM_DIM : 0);
        TermStyle st = tui_style(tui_fg, tui_bg, attrs);
        if (row == t->selected) {
            st = tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? (focused ? TERM_REVERSE : TERM_BOLD | TERM_UNDERLINE) : 0);
            tui_fill(t->x, y, t->w, 1, st);
        }
        if (gutter) {
            tui_put_clipped(t->x, y, 2, tuip_marked(t, row) ? "\xE2\x9C\x93 " : "  ",
                            tuip_marked(t, row) ? tui_style(tui_fg, tui_bg, TERM_BOLD) : st);
        }
        int x = t->x + gutter;
        for (int c = 0; c < t->ncols && c < 64; c++) {
            const char *text = shown[(size_t)r * t->ncols + c];
            int cx = x, cw = widths[c];
            if (c == 0 && t->is_tree && t->depths && row < t->nrows) {
                int d = t->depths[row] > 0 ? t->depths[row] : 0;
                cx += d * t->indent;
                cw -= d * t->indent;
                if (t->expanders) {
                    int parent = row + 1 < t->nrows && t->depths[row + 1] > t->depths[row];
                    tui_put_clipped(cx, y, 2, parent ? "\xE2\x96\xBE " : "  ", st);
                    cx += 2;
                    cw -= 2;
                }
            }
            TermStyle cs = st;
            if (row == t->selected && c == t->current_col && t->ncols > 1) {
                /* the current cell, within its row */
                cs = tui_style(tui_on_sel, tui_sel, TERM_BOLD | TERM_UNDERLINE | (focused ? TERM_REVERSE : 0));
            }
            if (t->editing && row == t->selected && c == t->current_col) {
                /* the cell being typed into: its text so far, the caret in it */
                TermStyle es = tui_style(tui_fg, tui_base, tui_base == TERM_DEFAULT ? TERM_UNDERLINE : 0);
                const char *et = t->etext ? t->etext : "";
                int caret = (int)term_text_width(et, t->ecaret, NULL);
                int skip = caret >= cw ? caret - cw + 1 : 0;
                const char *p = et;
                for (int sk = 0; *p && sk < skip;) {
                    size_t k = 1;
                    while (p[k] && ((unsigned char)p[k] & 0xC0) == 0x80) k++;
                    long kw = term_text_width(p, k, NULL);
                    sk += kw < 0 ? 1 : (int)kw;
                    p += k;
                }
                tui_fill(cx, y, cw, 1, es);
                tui_put_clipped(cx, y, cw, p, es);
                if (focused) {
                    tui_screen.cursor_column = cx + 1 + caret - skip;
                    tui_screen.cursor_row = y + 1;
                    tui_screen.cursor_visible = 1;
                }
            } else {
                tuip_put_aligned(cx, y, cw, text, t->aligns[c], cs);
            }
            x += widths[c] + 1;
        }
        y++;
    }
    tui_clip_x0 = sx0; tui_clip_y0 = sy0; tui_clip_x1 = sx1; tui_clip_y1 = sy1;
    for (long i = 0; i < (long)nshown * t->ncols; i++) {
        free(shown[i]);
    }
    free(shown);
}

static int tuip_draw(TuiNode *n) {
    if (tuie_is(n)) {
        tuie_draw(n);
        return 1;
    }
    if (tuip_is_grid(n)) {
        tuip_draw_grid(n);
        return 1;
    }
    if (tui_is(n, "progress")) {
        tuip_progress_draw(n);
        return 1;
    }
    if (tui_is(n, "picture")) {
        char *s = tuip_picture_said(n);
        tui_put_clipped(n->x, n->y, n->w, s, tui_style(tui_faint, tui_bg, tui_faint == TERM_DEFAULT ? TERM_DIM : 0));
        free(s);
        return 1;
    }
    if (tui_is(n, "calendar")) {
        int x = n->x, focused = tui_focus == n;
        TermStyle plain = tui_style(tui_fg, tui_bg, n->enabled ? 0 : TERM_DIM);
        if (n->label && *n->label && n->parent && !tui_is(n->parent, "form")) {
            int lw = tui_text_cells(n->label) + 1;
            tui_put_clipped(x, n->y, lw, n->label, plain);
            x += lw;
        }
        TermStyle sel = focused ? tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? TERM_REVERSE : 0)
                                : tui_style(tui_fg, tui_bg, TERM_BOLD | TERM_UNDERLINE);
        int y, m, d;
        tuip_calendar_ymd(n, &y, &m, &d);
        tuip_month_draw(x, n->y, y, m, d, plain, sel);
        return 1;
    }
    if (tui_is(n, "choice") && n->radios) {
        int x = n->x, focused = tui_focus == n;
        TermStyle plain = tui_style(tui_fg, tui_bg, n->enabled ? 0 : TERM_DIM);
        if (n->label && *n->label && n->parent && !tui_is(n->parent, "form")) {
            int lw = tui_text_cells(n->label) + 1;
            tui_put_clipped(x, n->y, lw, n->label, plain);
            x += lw;
        }
        int cx = x, cy = n->y;
        for (int i = 0; i < n->nitems; i++) {
            int on = i == n->index;
            /* the focused radio is the checked one, as a radio group's is */
            TermStyle st = focused && on ? tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? TERM_REVERSE : 0)
                                         : plain;
            char mark[8];
            snprintf(mark, sizeof mark, "(%s) ", on ? "\xE2\x80\xA2" : " ");
            int cw = 4 + tui_text_cells(n->items[i]);
            int room = n->x + n->w - cx;
            if (room <= 0) {
                break;
            }
            tui_put_clipped(cx, cy, room < 4 ? room : 4, mark, st);
            if (room > 4) {
                tui_put_clipped(cx + 4, cy, room - 4, n->items[i], st);
            }
            if (n->radios == 2) {
                cy++;
            } else {
                cx += cw + 2;
            }
        }
        return 1;
    }
    if (tui_is(n, "choice")) {
        int x = n->x, w = n->w, focused = tui_focus == n;
        TermStyle plain = tui_style(tui_fg, tui_bg, n->enabled ? 0 : TERM_DIM);
        if (n->label && *n->label && n->parent && !tui_is(n->parent, "form")) {
            int lw = tui_text_cells(n->label) + 1;
            tui_put_clipped(x, n->y, lw, n->label, plain);
            x += lw;
            w -= lw;
        }
        TermStyle box = focused ? tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? TERM_REVERSE : 0)
                                : tui_style(tui_fg, tui_base, (tui_base == TERM_DEFAULT ? TERM_UNDERLINE : 0) |
                                                               (n->enabled ? 0 : TERM_DIM));
        if (n->editable) {
            /* typed into as a field is, its ▾ at the end */
            unsigned attrs = (n->enabled ? 0 : TERM_DIM) | (tui_base == TERM_DEFAULT ? TERM_UNDERLINE : 0) |
                             (focused ? TERM_BOLD : 0);
            box = tui_style(tui_fg, tui_base, attrs);
        }
        tui_fill(x, n->y, w, 1, box);
        if (n->editable) {
            const char *t = n->text ? n->text : "";
            int tw = w - 2, caret = (int)term_text_width(t, n->caret <= strlen(t) ? n->caret : strlen(t), NULL);
            if (caret < n->scroll) n->scroll = caret;
            if (tw > 0 && caret - n->scroll >= tw) n->scroll = caret - tw + 1;
            const char *p = t;
            int skipped = 0;
            while (*p && skipped < n->scroll) {
                size_t k = 1;
                while (p[k] && ((unsigned char)p[k] & 0xC0) == 0x80) k++;
                long cw = term_text_width(p, k, NULL);
                skipped += cw < 0 ? 1 : (int)cw;
                p += k;
            }
            tui_put_clipped(x, n->y, tw, p, box);
            if (focused) {
                tui_screen.cursor_column = x + 1 + caret - n->scroll;
                tui_screen.cursor_row = n->y + 1;
                tui_screen.cursor_visible = 1;
            }
        } else if (n->index >= 0 && n->index < n->nitems) {
            tui_put_clipped(x, n->y, w - 2, n->items[n->index], box);
        }
        tui_put_clipped(x + w - 1, n->y, 1, "\xE2\x96\xBE", box);
        return 1;
    }
    if (tui_is(n, "tabs")) {
        int ly = n->tab_side_bottom ? n->y + n->h - 1 : n->y, x = n->x;
        for (int i = 0; i < n->nkids; i++) {
            const char *t = n->kids[i]->title ? n->kids[i]->title : "";
            TermStyle st = i == n->index
                ? tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? (tui_focus == n ? TERM_REVERSE : TERM_BOLD | TERM_UNDERLINE) : 0)
                : tui_style(tui_fg, tui_bg, TERM_DIM);
            size_t len = strlen(t) + 3;
            char *s = malloc(len);
            if (!s) {
                abort();
            }
            snprintf(s, len, " %s ", t);
            int tw = tui_text_cells(s);
            tui_put_clipped(x, ly, tw, s, st);
            n->kids[i]->grid_col = x;      /* where its caption is, for a press */
            x += tw + 1;
            free(s);
        }
        if (n->index >= 0 && n->index < n->nkids) {
            tui_draw(n->kids[n->index]);
        }
        return 1;
    }
    if (tui_is(n, "split")) {
        TermStyle st = tui_style(tui_line, tui_bg, tui_line == TERM_DEFAULT ? TERM_DIM : 0);
        TuiNode *prev = NULL;
        for (int i = 0; i < n->nkids; i++) {
            TuiNode *k = n->kids[i];
            if (!k->visible) {
                continue;
            }
            if (prev) {
                if (n->direction == 0) {
                    for (int r = 0; r < n->h; r++) {
                        tui_put_clipped(k->x - 1, n->y + r, 1, "\xE2\x94\x82", st);
                    }
                } else {
                    for (int c = 0; c < n->w; c++) {
                        tui_put_clipped(n->x + c, k->y - 1, 1, "\xE2\x94\x80", st);
                    }
                }
            }
            int sx0 = tui_clip_x0, sy0 = tui_clip_y0, sx1 = tui_clip_x1, sy1 = tui_clip_y1;
            if (k->x > tui_clip_x0) tui_clip_x0 = k->x;
            if (k->y > tui_clip_y0) tui_clip_y0 = k->y;
            if (k->x + k->w < tui_clip_x1) tui_clip_x1 = k->x + k->w;
            if (k->y + k->h < tui_clip_y1) tui_clip_y1 = k->y + k->h;
            tui_draw(k);
            tui_clip_x0 = sx0; tui_clip_y0 = sy0; tui_clip_x1 = sx1; tui_clip_y1 = sy1;
            prev = k;
        }
        return 1;
    }
    if (tui_is(n, "scroll")) {
        int sx0 = tui_clip_x0, sy0 = tui_clip_y0, sx1 = tui_clip_x1, sy1 = tui_clip_y1;
        if (n->x > tui_clip_x0) tui_clip_x0 = n->x;
        if (n->y > tui_clip_y0) tui_clip_y0 = n->y;
        if (n->x + n->w < tui_clip_x1) tui_clip_x1 = n->x + n->w;
        if (n->y + n->h < tui_clip_y1) tui_clip_y1 = n->y + n->h;
        if (n->nkids) {
            tui_draw(n->kids[0]);
            int kw, kh;
            tui_measure(n->kids[0], &kw, &kh);
            if (kh > n->h && n->h > 0) {
                /* where the view is, in the right-hand column */
                int at = n->y + (int)((long)n->offset * (n->h - 1) / (kh - n->h > 0 ? kh - n->h : 1));
                for (int r = 0; r < n->h; r++) {
                    tui_put_clipped(n->x + n->w - 1, n->y + r, 1,
                                    n->y + r == at ? "\xE2\x96\x88" : "\xE2\x94\x82",
                                    tui_style(tui_line, tui_bg, TERM_DIM));
                }
            }
        }
        tui_clip_x0 = sx0; tui_clip_y0 = sy0; tui_clip_x1 = sx1; tui_clip_y1 = sy1;
        return 1;
    }
    if (tui_is(n, "cells")) {
        for (int r = 0; r < n->nkids; r++) {
            TuiNode *row = n->kids[r];
            for (int i = 0; i < row->nkids; i++) {
                tui_draw(row->kids[i]);
            }
        }
        return 1;
    }
    return 0;
}

/* A focused part inside a scrolled region is scrolled into view. */
static void tuip_reveal(TuiNode *n) {
    for (TuiNode *p = n ? n->parent : NULL; p; p = p->parent) {
        if (tui_is(p, "tabs")) {
            for (int i = 0; i < p->nkids; i++) {
                if (tui_within(n, p->kids[i])) {
                    p->index = i;
                }
            }
        }
        if (tui_is(p, "scroll") && p->h > 0) {
            if (n->y < p->y) {
                p->offset -= p->y - n->y;
            } else if (n->y + 1 > p->y + p->h) {
                p->offset += n->y + 1 - (p->y + p->h);
            }
            if (p->offset < 0) {
                p->offset = 0;
            }
        }
    }
}

/* ---- keys and the mouse on these parts ---------------------------------------------- */

static int tuip_focusable(const TuiNode *n) {
    return tuie_is(n) || tuip_is_grid(n) || tui_is(n, "choice") || tui_is(n, "calendar") ||
           (tui_is(n, "group") && n->collapsible) ||
           (tui_is(n, "tabs") && n->nkids > 0);
}

static int tuip_key(TuiNode *f, const TermEvent *ev) {
    if (tuie_is(f)) {
        return tuie_key(f, ev);
    }
    if (tui_is(f, "field") && f->stepper) {
        return tuip_step_key(f, ev);
    }
    if (tui_is(f, "field") && f->mask && !f->read_only && f->enabled && tuim_key(f, ev)) {
        return 1;
    }
    if (tui_is(f, "field") && f->clearable && strcmp(ev->key, "escape") == 0 && !ev->mods &&
        f->text && *f->text && !f->read_only && f->enabled) {
        /* Escape empties a clearable field holding text, as its × does */
        tuip_field_clear(f);
        return 1;
    }
    const char *k = ev->key;
    if (tui_is(f, "field") && (f->datekind == 1 || f->datekind == 3) && strcmp(k, "f4") == 0 &&
        f->enabled && !f->read_only) {
        tuip_cal_open(f);
        return 1;
    }
    if (tuip_is_grid(f) && f->editing) {
        if (tuip_cell_key(f, ev)) {
            return 1;
        }
    } else if (tuip_is_grid(f) && tuip_grid_editable(f) && f->selected >= 0 && f->selected < f->nrows &&
               !tuip_is_check(f, f->selected, f->current_col) &&
               (strcmp(ev->key, "f2") == 0 ||
                (ev->text[0] && strcmp(ev->text, " ") != 0 && !(ev->mods & (TERM_MOD_CTRL | TERM_MOD_ALT))))) {
        tuip_cell_begin(f, strcmp(ev->key, "f2") == 0 ? NULL : ev->text);
        return 1;
    }
    if (tuip_is_grid(f)) {
        long rows = tuip_rows(f);
        int page = f->h - (f->headings ? 1 : 0);
        if (page < 1) page = 1;
        long to = f->selected;
        if (strcmp(k, "down") == 0) to = f->selected < 0 ? 0 : f->selected + 1;
        else if (strcmp(k, "up") == 0) to = f->selected <= 0 ? 0 : f->selected - 1;
        else if (strcmp(k, "page_down") == 0 && !ev->mods) to = (f->selected < 0 ? 0 : f->selected) + page;
        else if (strcmp(k, "page_up") == 0 && !ev->mods) to = f->selected - page;
        else if (strcmp(k, "home") == 0) to = 0;
        else if (strcmp(k, "end") == 0) to = rows - 1;
        else if ((strcmp(k, "right") == 0 || strcmp(k, "left") == 0) && f->selected >= 0 && f->ncols > 0) {
            /* the cursor along the row: a `chosen` too (Studio's data view) */
            int c = f->current_col + (strcmp(k, "right") == 0 ? 1 : -1);
            if (c >= 0 && c < f->ncols && c != f->current_col) {
                f->current_col = c;
                tui_dirty = 1;
                tuip_fire_copy(f->on_chosen);
            }
            return 1;
        }
        else if (strcmp(k, "space") == 0 && f->selected >= 0 &&
                 tuip_is_check(f, f->selected, f->current_col) && tuip_grid_editable(f)) {
            /* Space on a check cell ticks it, as Qt's Space does */
            tuip_check_toggle(f, f->selected, f->current_col);
            return 1;
        }
        else if (strcmp(k, "space") == 0 && f->multi) {
            /* Space marks a row of a table choosing many, as Qt's toggles */
            if (f->selected >= 0) {
                tuip_mark_toggle(f, f->selected);
            }
            return 1;
        }
        else if (strcmp(k, "enter") == 0 || strcmp(k, "space") == 0) {
            if (f->selected >= 0) {
                tuip_fire_copy(f->on_activated);
            }
            return 1;
        } else {
            return 0;
        }
        if (rows <= 0) {
            return 1;
        }
        if (to < 0) to = 0;
        if (to >= rows) to = rows - 1;
        tuip_select(f, to, 1);
        return 1;
    }
    if (tui_is(f, "calendar") && f->enabled) {
        return tuip_calendar_key(f, k);
    }
    if (tui_is(f, "group") && f->collapsible) {
        /* Enter or Space opens and shuts it, as a press on its title does */
        if ((strcmp(k, "enter") == 0 || strcmp(k, "space") == 0) && f->enabled) {
            tuip_group_turn(f, !f->collapsed);
            return 1;
        }
        return 0;
    }
    if (tui_is(f, "choice") && f->radios) {
        /* the arrows along the radios move the pick, as a radio group's do */
        const char *next = f->radios == 2 ? "down" : "right";
        const char *prev = f->radios == 2 ? "up" : "left";
        if (strcmp(k, next) == 0 && f->index + 1 < f->nitems) {
            tuip_choice_pick(f, f->index + 1);
            return 1;
        }
        if (strcmp(k, prev) == 0 && f->index > 0) {
            tuip_choice_pick(f, f->index - 1);
            return 1;
        }
        return 0;
    }
    if (tui_is(f, "choice") && f->editable) {
        /* F4 or Alt+Down opens the list and Down/Up move along it, as Qt's
           editable combo box; every other key is the field's typing */
        if (strcmp(k, "down") == 0 && !(ev->mods & TERM_MOD_ALT) && f->enabled) {
            if (f->index + 1 < f->nitems) {
                tuip_choice_pick(f, f->index + 1);
            }
            return 1;
        }
        if (strcmp(k, "up") == 0 && f->enabled) {
            if (f->index > 0) {
                tuip_choice_pick(f, f->index - 1);
            }
            return 1;
        }
        if ((strcmp(k, "down") == 0 || strcmp(k, "f4") == 0) && f->enabled) {
            int lw = f->label && *f->label && f->parent && !tui_is(f->parent, "form") ? tui_text_cells(f->label) + 1 : 0;
            tuip_overlay_push(f, f->x + lw, f->y + 1, -1);
            return 1;
        }
        return 0;
    }
    if (tui_is(f, "choice")) {
        if (strcmp(k, "enter") == 0 || strcmp(k, "space") == 0) {
            int lw = f->label && *f->label && f->parent && !tui_is(f->parent, "form") ? tui_text_cells(f->label) + 1 : 0;
            tuip_overlay_push(f, f->x + lw, f->y + 1, -1);
            return 1;
        }
        if (strcmp(k, "down") == 0 && f->index + 1 < f->nitems) {
            tuip_choice_pick(f, f->index + 1);
            return 1;
        }
        if (strcmp(k, "up") == 0 && f->index > 0) {
            tuip_choice_pick(f, f->index - 1);
            return 1;
        }
        return 0;
    }
    if (tui_is(f, "tabs")) {
        int to = f->index;
        if (strcmp(k, "right") == 0) to = (f->index + 1) % f->nkids;
        else if (strcmp(k, "left") == 0) to = (f->index - 1 + f->nkids) % f->nkids;
        else return 0;
        f->index = to;
        tui_dirty = 1;
        tuip_fire_tab(f->on_changed, to);
        return 1;
    }
    return 0;
}

static TuiNode *tuip_scrollable(TuiNode *n) {
    for (; n; n = n->parent) {
        if (tui_is(n, "scroll") || tuip_is_grid(n) || tuie_is(n)) {
            return n;
        }
    }
    return NULL;
}

/* A wheel turn over a part: its `wheel` handler first, which may swallow it;
 * then the nearest scrolling region scrolls three rows a notch. Answers
 * whether the handler claimed it. */
static int tuip_wheel_at(TuiNode *n, double notches, int mods) {
    int claimed = 0;
    for (TuiNode *p = n; p; p = p->parent) {
        if (p->on_wheel) {
            tuip_wheel_live = 1;
            tuip_wheel_swallowed = 0;
            tuip_wheel_dy = notches;
            tuip_wheel_dx = 0;
            tuip_wheel_ctrl = (mods & GB_UI_MOD_CTRL) != 0;
            tuip_wheel_shift = (mods & GB_UI_MOD_SHIFT) != 0;
            tuip_wheel_alt = (mods & GB_UI_MOD_ALT) != 0;
            tuip_fire_copy(p->on_wheel);
            claimed = tuip_wheel_swallowed;
            tuip_wheel_live = 0;
            break;
        }
    }
    if (!claimed) {
        TuiNode *s = tuip_scrollable(n);
        int rows = (int)(notches > 0 ? notches * 3 + 0.5 : notches * 3 - 0.5);
        if (s && tui_is(s, "scroll")) {
            s->offset -= rows;
            if (s->offset < 0) s->offset = 0;
        } else if (s && tuie_is(s)) {
            tuie_scroll_rows(s, rows);
        } else if (s) {
            s->top -= rows;
            if (s->top < 0) s->top = 0;
        }
        tui_dirty = 1;
    }
    return claimed;
}

static int tuip_mouse(TuiNode *hit, const TermEvent *ev) {
    if (strcmp(ev->action, "wheel") == 0) {
        tuip_wheel_at(hit, ev->button == 4 ? 1 : -1, (ev->mods & TERM_MOD_CTRL ? GB_UI_MOD_CTRL : 0) |
                                                      (ev->mods & TERM_MOD_SHIFT ? GB_UI_MOD_SHIFT : 0) |
                                                      (ev->mods & TERM_MOD_ALT ? GB_UI_MOD_ALT : 0));
        return 1;
    }
    if (tuie_is(hit) && tuie_mouse(hit, ev)) {
        return 1;
    }
    if (strcmp(ev->action, "press") != 0) {
        return 0;
    }
    int x = ev->column - 1, y = ev->row - 1;
    if (tui_is(hit, "field") && (hit->datekind == 1 || hit->datekind == 3) && ev->button == 1 &&
        x == hit->x + hit->w - 1 && y == hit->y && hit->enabled && !hit->read_only) {
        /* a press on a date field's ▾ opens its month, as F4 does */
        tui_focus = hit;
        tuip_cal_open(hit);
        return 1;
    }
    if (tui_is(hit, "field") && hit->clearable && ev->button == 1 && x == hit->x + hit->w - 1 &&
        y == hit->y && hit->text && *hit->text && !hit->read_only && hit->enabled) {
        tui_focus = hit;
        tuip_field_clear(hit);
        return 1;
    }
    for (TuiNode *p = hit; p; p = p->parent) {
        if (tui_is(p, "group") && p->collapsible && y == p->y && p->enabled) {
            /* a press on a collapsible group's title opens or shuts it */
            tui_focus = p;
            tuip_group_turn(p, !p->collapsed);
            return 1;
        }
        if (tuip_is_grid(p)) {
            int body_y = p->y + (p->headings ? 1 : 0);
            if (y >= body_y) {
                long row = p->top + (y - body_y);
                if (row < tuip_rows(p)) {
                    tui_focus = p;
                    int col = tuip_grid_col_at(p, x);
                    int moved_col = row == p->selected && col >= 0 && col != p->current_col;
                    if (col >= 0) {
                        p->current_col = col;
                    }
                    tuip_select(p, row, 1);
                    if (moved_col) {
                        tuip_fire_copy(p->on_chosen);
                    }
                    /* a press toggles a row of a table choosing many, as Qt's
                       click does, and ticks a check cell where it lands */
                    if (ev->button == 1 && p->multi) {
                        tuip_mark_toggle(p, row);
                    }
                    if (ev->button == 1 && col >= 0 && tuip_is_check(p, row, col) &&
                        tuip_grid_editable(p)) {
                        tuip_check_toggle(p, row, col);
                    }
                    if (ev->button == 1) {
                        tuip_fire_copy(p->on_activated);
                    } else if (ev->button == 3) {
                        tuip_fire_copy(p->on_context);
                    }
                }
            }
            return 1;
        }
        if (tui_is(p, "tabs")) {
            int ly = p->tab_side_bottom ? p->y + p->h - 1 : p->y;
            if (y == ly) {
                for (int i = p->nkids - 1; i >= 0; i--) {
                    if (x >= p->kids[i]->grid_col) {
                        if (ev->button == 3) {
                            tuip_fire_tab(p->on_context, i);
                        } else if (p->index != i) {
                            p->index = i;
                            tui_focus = p;
                            tui_dirty = 1;
                            tuip_fire_tab(p->on_changed, i);
                        }
                        return 1;
                    }
                }
                return 1;
            }
            if (ev->button == 3 && p->on_context && hit == p) {
                tuip_fire_tab(p->on_context, -1);
                return 1;
            }
        }
        if (tui_is(p, "field") && p->stepper && ev->button == 1 && p->enabled && hit == p) {
            /* a press on ▲ or ▼ steps a spin box; one on a slider's track
               puts the knob there */
            int x = p->x + (tui_has_caption(p) ? tui_text_cells(p->label) + 1 : 0);
            int w = p->x + p->w - x, c = ev->column - 1;
            tui_focus = p;
            if (p->stepper == 1 && w > 3 && !p->read_only && (c == x + w - 2 || c == x + w - 1)) {
                tuip_step_set(p, p->svalue + (c == x + w - 2 ? 1 : -1) * p->sstep, 0);
            } else if (p->stepper == 1) {
                return 0;   /* in the text: a field's own press puts the caret */
            } else if (!p->read_only) {
                int tx, tw, vw;
                tuip_slider_track(p, x, w, &tx, &tw, &vw);
                int inner = tw - 2, at = c - (tx + 1);
                if (at >= 0 && at < inner) {
                    long last = tuip_slider_places(p);
                    double place = inner > 1 ? (double)at * last / (inner - 1) : 0;
                    tuip_step_set(p, p->smin + (double)lround(place) * p->sstep, 0);
                }
            }
            tui_dirty = 1;
            return 1;
        }
        if (tui_is(p, "calendar") && ev->button == 1 && p->enabled) {
            tui_focus = p;
            int x = p->x + (p->label && *p->label && p->parent && !tui_is(p->parent, "form")
                            ? tui_text_cells(p->label) + 1 : 0);
            int y, m, d;
            tuip_calendar_ymd(p, &y, &m, &d);
            for (int day = 1; day <= days_in_month(y, m); day++) {
                int cx, cy;
                tuip_month_cell(x, p->y, y, m, day, &cx, &cy);
                if (ev->row - 1 == cy && ev->column - 1 >= cx && ev->column - 1 < cx + 2) {
                    tuip_calendar_set(p, y, m, day);
                    break;
                }
            }
            tui_dirty = 1;
            return 1;
        }
        if (tui_is(p, "choice") && p->radios && ev->button == 1) {
            /* the radio under the press */
            tui_focus = p;
            int x = p->x + (p->label && *p->label && p->parent && !tui_is(p->parent, "form")
                            ? tui_text_cells(p->label) + 1 : 0);
            for (int i = 0; i < p->nitems; i++) {
                int cw = 4 + tui_text_cells(p->items[i]);
                int hit = p->radios == 2 ? (ev->row - 1) == p->y + i : (ev->column - 1 >= x && ev->column - 1 < x + cw);
                if (hit) {
                    tuip_choice_pick(p, i);
                    break;
                }
                x += cw + 2;
            }
            tui_dirty = 1;
            return 1;
        }
        if (tui_is(p, "choice") && ev->button == 1) {
            tui_focus = p;
            int lw = p->label && *p->label && p->parent && !tui_is(p->parent, "form") ? tui_text_cells(p->label) + 1 : 0;
            tuip_overlay_push(p, p->x + lw, p->y + 1, -1);
            return 1;
        }
    }
    return 0;
}


/* ---- a date's calendar (docs/ui_widgets_1_0.md §3 #2) -------------------------------
 *
 * A `field` typed {date} or {datetime} opens a month by F4 or a press on its
 * ▾: the arrows move by a day and a week, PgUp/PgDn by a month, Enter picks
 * (a datetime keeps its time of day), Escape leaves it as it was, a press on
 * a day picks it. One at a time, over everything else. */

static struct {
    TuiNode *owner;
    int year, month, day;
    int x, y;
} tuip_cal;

static int tuip_cal_is_open(void) {
    return tuip_cal.owner != NULL;
}

/* text for a typed field: what gBASIC prints for the kind, from what it
   reads (its own parser), or 0 when it is not one; "" stays "" */
static int tuip_date_normal(const TuiNode *n, const char *text, char *out, size_t cap) {
    while (*text == ' ') text++;
    if (!*text) {
        out[0] = '\0';
        return 1;
    }
    DateTime d;
    if (n->datekind == 2) {
        if (!parse_time_value(text, &d) || d.precision < PREC_MINUTE) return 0;
        snprintf(out, cap, "%02d:%02d:%02d", d.hour, d.minute, d.precision >= PREC_SECOND ? d.second : 0);
        return 1;
    }
    if (!parse_date_value(text, &d) || d.time_only) return 0;
    if (n->datekind == 1) {
        if (d.precision != PREC_DAY) return 0;
        snprintf(out, cap, "%04d-%02d-%02d", d.year, d.month, d.day);
        return 1;
    }
    if (d.precision < PREC_DAY) return 0;
    snprintf(out, cap, "%04d-%02d-%02d %02d:%02d:%02d", d.year, d.month, d.day,
             d.precision >= PREC_HOUR ? d.hour : 0, d.precision >= PREC_MINUTE ? d.minute : 0,
             d.precision >= PREC_SECOND ? d.second : 0);
    return 1;
}

static void tuip_cal_open(TuiNode *f) {
    DateTime d;
    time_t now = time(NULL);
    struct tm t;
    gb_gmtime(&now, &t);
    tuip_cal.year = t.tm_year + 1900;
    tuip_cal.month = t.tm_mon + 1;
    tuip_cal.day = t.tm_mday;
    if (f->text && *f->text && parse_date_value(f->text, &d) && !d.time_only) {
        tuip_cal.year = d.year;
        tuip_cal.month = d.month;
        tuip_cal.day = d.day;
    }
    tuip_cal.owner = f;
    tuip_cal.x = f->x + f->w - 22;
    if (tuip_cal.x < 0) tuip_cal.x = 0;
    tuip_cal.y = f->y + 1;
    if (tuip_cal.y + 9 > tui_screen.rows) tuip_cal.y = f->y - 9 < 0 ? 0 : f->y - 9;
    tui_dirty = 1;
}

static void tuip_cal_move(int days) {
    tuip_cal.day += days;
    while (tuip_cal.day < 1) {
        if (--tuip_cal.month < 1) { tuip_cal.month = 12; tuip_cal.year--; }
        tuip_cal.day += days_in_month(tuip_cal.year, tuip_cal.month);
    }
    while (tuip_cal.day > days_in_month(tuip_cal.year, tuip_cal.month)) {
        tuip_cal.day -= days_in_month(tuip_cal.year, tuip_cal.month);
        if (++tuip_cal.month > 12) { tuip_cal.month = 1; tuip_cal.year++; }
    }
    tui_dirty = 1;
}

static void tuip_cal_month(int dir) {
    tuip_cal.month += dir;
    if (tuip_cal.month < 1) { tuip_cal.month = 12; tuip_cal.year--; }
    if (tuip_cal.month > 12) { tuip_cal.month = 1; tuip_cal.year++; }
    int last = days_in_month(tuip_cal.year, tuip_cal.month);
    if (tuip_cal.day > last) tuip_cal.day = last;
    tui_dirty = 1;
}

static void tuip_cal_pick(void) {
    TuiNode *f = tuip_cal.owner;
    char text[64];
    if (f->datekind == 3 && f->text && strlen(f->text) >= 19) {
        snprintf(text, sizeof text, "%04d-%02d-%02d%s", tuip_cal.year, tuip_cal.month, tuip_cal.day,
                 f->text + 10);
    } else if (f->datekind == 3) {
        snprintf(text, sizeof text, "%04d-%02d-%02d 00:00:00", tuip_cal.year, tuip_cal.month, tuip_cal.day);
    } else {
        snprintf(text, sizeof text, "%04d-%02d-%02d", tuip_cal.year, tuip_cal.month, tuip_cal.day);
    }
    tuip_cal.owner = NULL;
    tui_dirty = 1;
    if (!f->text || strcmp(f->text, text) != 0) {
        tui_set(&f->text, text);
        f->caret = strlen(text);
        f->scroll = 0;
        tui_field_changed(f);
    }
}

static int tuip_cal_key(const TermEvent *ev) {
    const char *k = ev->key;
    if (strcmp(k, "left") == 0) tuip_cal_move(-1);
    else if (strcmp(k, "right") == 0) tuip_cal_move(1);
    else if (strcmp(k, "up") == 0) tuip_cal_move(-7);
    else if (strcmp(k, "down") == 0) tuip_cal_move(7);
    else if (strcmp(k, "page_up") == 0) tuip_cal_month(-1);
    else if (strcmp(k, "page_down") == 0) tuip_cal_month(1);
    else if (strcmp(k, "enter") == 0 || strcmp(k, "space") == 0) tuip_cal_pick();
    else if (strcmp(k, "escape") == 0) { tuip_cal.owner = NULL; tui_dirty = 1; }
    return 1;
}

/* the column and row a day is drawn at, Monday first */
static void tuip_cal_cell(int day, int *cx, int *cy) {
    tuip_month_cell(tuip_cal.x, tuip_cal.y, tuip_cal.year, tuip_cal.month, day, cx, cy);
}

static void tuip_cal_mouse(const TermEvent *ev) {
    /* a press only: the release of the press on ▾ that opened it lands
       outside it, and closed it at once */
    if (ev->button != 1 || strcmp(ev->action, "press") != 0) {
        return;
    }
    int x = ev->column - 1, y = ev->row - 1;
    if (x < tuip_cal.x || x >= tuip_cal.x + 22 || y < tuip_cal.y || y >= tuip_cal.y + 9) {
        tuip_cal.owner = NULL;   /* a press elsewhere closes it, as a list's does */
        tui_dirty = 1;
        return;
    }
    for (int d = 1; d <= days_in_month(tuip_cal.year, tuip_cal.month); d++) {
        int cx, cy;
        tuip_cal_cell(d, &cx, &cy);
        if (y == cy && x >= cx && x < cx + 2) {
            tuip_cal.day = d;
            tuip_cal_pick();
            return;
        }
    }
}

/* A MONTH, Monday first, at (x, y), 22 cells wide and 8 high: its name,
   the days' heads, then six weeks; `day` drawn chosen. The popup and the
   `calendar` part both draw this. */
static void tuip_month_cell(int x, int y, int year, int month, int day, int *cx, int *cy) {
    int at = datetime_weekday_iso(year, month, 1) - 1 + day - 1;
    *cx = x + 1 + (at % 7) * 3;
    *cy = y + 2 + at / 7;
}

static void tuip_month_draw(int x, int y, int year, int month, int day, TermStyle box, TermStyle sel) {
    static const char *const months[] = { "January", "February", "March", "April", "May", "June", "July",
                                          "August", "September", "October", "November", "December" };
    char head[32];
    snprintf(head, sizeof head, "%s %d", months[month - 1], year);
    int hw = tui_text_cells(head);
    tui_put_clipped(x + (22 - hw) / 2, y, hw, head, box);
    tui_put_clipped(x + 1, y + 1, 20, "Mo Tu We Th Fr Sa Su", box);
    for (int d = 1; d <= days_in_month(year, month); d++) {
        int cx, cy;
        char num[12];
        tuip_month_cell(x, y, year, month, d, &cx, &cy);
        snprintf(num, sizeof num, "%2d", d);
        tui_put_clipped(cx, cy, 2, num, d == day ? sel : box);
    }
}

static void tuip_cal_draw(void) {
    if (!tuip_cal.owner) {
        return;
    }
    TermStyle box = tui_style(tui_fg, tui_ctl, tui_ctl == TERM_DEFAULT ? TERM_REVERSE : 0);
    TermStyle sel = tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? TERM_BOLD : 0);
    tui_fill(tuip_cal.x, tuip_cal.y, 22, 9, box);
    tuip_month_draw(tuip_cal.x, tuip_cal.y, tuip_cal.year, tuip_cal.month, tuip_cal.day, box, sel);
}

/* ---- the `calendar` part (docs/ui_widgets_1_0.md §3 #3): a month always
 * shown, holding a date as text; the arrows move a day and a week,
 * PgUp/PgDn a month, a press picks a day, and each move says `changed` ---- */

static void tuip_calendar_ymd(const TuiNode *n, int *y, int *m, int *d) {
    DateTime dt;
    if (n->text && *n->text && parse_date_value(n->text, &dt) && !dt.time_only) {
        *y = dt.year; *m = dt.month; *d = dt.day;
        return;
    }
    time_t now = time(NULL);
    struct tm t;
    gb_gmtime(&now, &t);
    *y = t.tm_year + 1900; *m = t.tm_mon + 1; *d = t.tm_mday;
}

static void tuip_calendar_set(TuiNode *n, int y, int m, int d) {
    char text[16];
    snprintf(text, sizeof text, "%04d-%02d-%02d", y, m, d);
    if (!n->text || strcmp(n->text, text) != 0) {
        tui_set(&n->text, text);
        tui_dirty = 1;
        tui_field_changed(n);
    }
}

static int tuip_calendar_key(TuiNode *n, const char *k) {
    int y, m, d;
    tuip_calendar_ymd(n, &y, &m, &d);
    int step = strcmp(k, "left") == 0 ? -1 : strcmp(k, "right") == 0 ? 1
             : strcmp(k, "up") == 0 ? -7 : strcmp(k, "down") == 0 ? 7 : 0;
    if (step) {
        d += step;
        while (d < 1) { if (--m < 1) { m = 12; y--; } d += days_in_month(y, m); }
        while (d > days_in_month(y, m)) { d -= days_in_month(y, m); if (++m > 12) { m = 1; y++; } }
    } else if (strcmp(k, "page_up") == 0 || strcmp(k, "page_down") == 0) {
        m += strcmp(k, "page_up") == 0 ? -1 : 1;
        if (m < 1) { m = 12; y--; }
        if (m > 12) { m = 1; y++; }
        if (d > days_in_month(y, m)) d = days_in_month(y, m);
    } else {
        return 0;
    }
    tuip_calendar_set(n, y, m, d);
    return 1;
}

/* ---- building ------------------------------------------------------------------------ */

/* the words a container may be, beyond increment 3's boxes; NULL when this
 * file does not build it */
static void *tuip_container(TuiNode *p, const char *word, const char *name, const char *title,
                            char *err, size_t err_size) {
    if (strcmp(word, "docks") == 0 || strcmp(word, "dock") == 0) {
        TUI_ERR("the tui backend has no `docking` group");
        return NULL;
    }
    if (strcmp(word, "toolbar") == 0 || strcmp(word, "status") == 0) {
        TuiNode *n = tui_node_new(word, name, NULL);
        n->furniture = 1;
        n->title = tui_dup(name);
        tui_add_kid(p, n, -1);
        return n;
    }
    if (strcmp(word, "tab") == 0) {
        if (!tui_is(p, "tabs")) {
            TUI_ERR("a `tab` belongs in a `tabs`");
            return NULL;
        }
        TuiNode *n = tui_node_new(word, name, NULL);
        n->title = tui_dup(title);
        tui_add_kid(p, n, -1);
        return n;
    }
    if (!(strcmp(word, "tabs") == 0 || strcmp(word, "split") == 0 || strcmp(word, "scroll") == 0 ||
          strcmp(word, "cells") == 0 || (strcmp(word, "row") == 0 && tui_is(p, "cells")))) {
        return NULL;
    }
    if (tui_is(p, "tabs")) {
        TUI_ERR("a `tabs` holds `tab`s");
        return NULL;
    }
    TuiNode *n = tui_node_new(word, strcmp(word, "split") == 0 ? NULL : name, NULL);
    if (strcmp(word, "split") == 0) {
        n->direction = title && strcmp(title, "down") == 0;
    }
    if (strcmp(word, "scroll") == 0) {
        /* the scrolled content is a column of its own */
        tui_add_kid(p, n, -1);
        TuiNode *inner = tui_node_new("column", NULL, NULL);
        tui_add_kid(n, inner, -1);
        return inner;
    }
    tui_add_kid(p, n, -1);
    return n;
}

/* A part's place in a `cells` row: the next column, a captioned field
 * taking two (its caption, then itself), as Qt's grid does. */
static void tuip_place_in_grid(TuiNode *row, TuiNode *n) {
    int col = 0;
    for (int i = 0; i < row->nkids; i++) {
        TuiNode *k = row->kids[i];
        if (k == n) {
            break;
        }
        int end = k->grid_col + k->across;
        if (end > col) {
            col = end;
        }
    }
    n->grid_col = col + (tui_has_caption(n) ? 1 : 0);
    TuiNode *cells = row->parent;
    for (int r = 0; cells && r < cells->nkids; r++) {
        if (cells->kids[r] == row) {
            n->grid_row = r;
        }
    }
}

/* the leaves this file adds: `choice`, and a status bar's `text`/`stretch` */
/* ---- a number stepped or slid (docs/ui_widgets_1_0.md §3 #4, #5) --------------- */

/* to the declared decimals, as Qt's QDoubleSpinBox rounds (its text, read
   back): the same libc both ways */
static double tuip_step_round(const TuiNode *n, double v) {
    char t[64];
    snprintf(t, sizeof t, "%.*f", n->decimals, v);
    return strtod(t, NULL);
}

/* a slider's places: min, min + step, ... up to max */
static long tuip_slider_places(const TuiNode *n) {
    return (long)floor((n->smax - n->smin) / n->sstep + 1e-9);
}

static long tuip_slider_place(const TuiNode *n, double v) {
    long last = tuip_slider_places(n);
    long at = lround((v - n->smin) / n->sstep);
    return at < 0 ? 0 : at > last ? last : at;
}

/* a value as the part holds it: within min and max, a slider's on its
   places, to the decimals */
static double tuip_step_normal(const TuiNode *n, double v) {
    if (n->stepper == 2) {
        return tuip_step_round(n, n->smin + (double)tuip_slider_place(n, v) * n->sstep);
    }
    v = v < n->smin ? n->smin : v > n->smax ? n->smax : v;
    return tuip_step_round(n, v);
}

/* as gBASIC writes the number: no trailing zeros, no "-0" */
static void tuip_step_text(const TuiNode *n, double v, char *t, size_t size) {
    snprintf(t, size, "%.*f", n->decimals, v);
    if (strchr(t, '.')) {
        size_t len = strlen(t);
        while (len > 0 && t[len - 1] == '0') {
            t[--len] = '\0';
        }
        if (len > 0 && t[len - 1] == '.') {
            t[--len] = '\0';
        }
    }
    if (strcmp(t, "-0") == 0) {
        snprintf(t, size, "0");
    }
}

/* the value moved: shown, and `changed` said when it is another number, as
   Qt's valueChanged is, a program's move too */
static void tuip_step_set(TuiNode *n, double v, int keep_text) {
    v = tuip_step_normal(n, v);
    int moved = v != n->svalue;
    n->svalue = v;
    if (!keep_text) {
        char t[64];
        tuip_step_text(n, v, t, sizeof t);
        tui_set(&n->text, t);
        n->caret = strlen(t);
        n->scroll = 0;
    }
    tui_dirty = 1;
    if (moved) {
        tui_field_changed(n);
    }
}

static char *tuip_step_read(const TuiNode *n) {
    char t[64];
    tuip_step_text(n, n->svalue, t, sizeof t);
    return copy_string(t);
}

static int tuip_step_write(TuiNode *n, const char *text, char *err, size_t err_size) {
    if (!*text) {
        return 1;   /* nothing, as a form shows it: the number shown stays, as a calendar's date does */
    }
    char *end = NULL;
    double v = strtod(text, &end);
    while (end && *end == ' ') {
        end++;
    }
    if (!*text || !end || *end || !isfinite(v)) {
        return TUI_ERR("`%s` takes a number, not `%s`", n->name ? n->name : "field", text);
    }
    tuip_step_set(n, v, 0);
    return 1;
}

/* a bound moved, as Qt's setMinimum/setMaximum move the other past it */
static int tuip_step_bound(TuiNode *n, const char *prop, double value, char *err, size_t err_size) {
    if (!isfinite(value)) {
        return TUI_ERR("`%s` is a number", prop);
    }
    if (strcmp(prop, "decimals") == 0) {
        n->decimals = (int)value;
    } else if (strcmp(prop, "step") == 0) {
        if (!(value > 0)) {
            return TUI_ERR("`step` is a number above 0");
        }
        n->sstep = tuip_step_round(n, value);
    } else if (strcmp(prop, "min") == 0) {
        n->smin = tuip_step_round(n, value);
        if (n->smax < n->smin) {
            n->smax = n->smin;
        }
    } else {
        n->smax = tuip_step_round(n, value);
        if (n->smin > n->smax) {
            n->smin = n->smax;
        }
    }
    tuip_step_set(n, n->svalue, 0);
    return 1;
}

/* where a slider's track is: its first cell and how many, the value shown
   after it in as many cells as the widest bound takes */
static void tuip_slider_track(const TuiNode *n, int x, int w, int *tx, int *tw, int *vw) {
    char a[64], b[64];
    tuip_step_text(n, n->smin, a, sizeof a);
    tuip_step_text(n, n->smax, b, sizeof b);
    *vw = (int)(strlen(a) > strlen(b) ? strlen(a) : strlen(b));
    *tx = x;
    *tw = w - *vw - 1;
    if (*tw < 3) {
        *tw = 3;
    }
}

/* `├────●────┤ 42` */
static void tuip_slider_draw(const TuiNode *n, int x, int w, int focused) {
    int tx, tw, vw;
    tuip_slider_track(n, x, w, &tx, &tw, &vw);
    TermStyle plain = tui_style(tui_fg, tui_bg, n->enabled ? 0 : TERM_DIM);
    TermStyle knob = focused ? tui_style(tui_on_sel, tui_sel, tui_sel == TERM_DEFAULT ? TERM_REVERSE : 0) : plain;
    int inner = tw - 2;
    long last = tuip_slider_places(n), at = tuip_slider_place(n, n->svalue);
    int k = last > 0 ? (int)((double)at * (inner - 1) / last + 0.5) : 0;
    tui_put_clipped(tx, n->y, 1, "\xE2\x94\x9C", plain);
    for (int i = 0; i < inner; i++) {
        tui_put_clipped(tx + 1 + i, n->y, 1, i == k ? "\xE2\x97\x8F" : "\xE2\x94\x80", i == k ? knob : plain);
    }
    tui_put_clipped(tx + tw - 1, n->y, 1, "\xE2\x94\xA4", plain);
    char t[64], shown[80];
    tuip_step_text(n, n->svalue, t, sizeof t);
    snprintf(shown, sizeof shown, "%*s", vw, t);
    tui_put_clipped(tx + tw + 1, n->y, vw, shown, plain);
}

/* typed into a spin box: kept while it can still become a number in range
   (a sign only where min is below 0, a point only with decimals), the value
   moving when it is one -- a key that would pass max is not taken, as Qt's
   validator refuses it */
static int tuip_spin_typed(TuiNode *f, const char *now) {
    const char *p = now;
    if (*p == '-') {
        if (f->smin >= 0) {
            return 0;
        }
        p++;
    }
    int digits = 0, after = -1;
    for (; *p; p++) {
        if (*p >= '0' && *p <= '9') {
            digits++;
            after += after >= 0;
        } else if (*p == '.' && after < 0 && f->decimals > 0) {
            after = 0;
        } else {
            return 0;
        }
    }
    if (after > f->decimals) {
        return 0;
    }
    if (!digits) {
        return 1;   /* "", "-", "." on the way to a number */
    }
    double v = strtod(now, NULL);
    if (v > f->smax && f->smax >= 0) {
        return 0;
    }
    if (v >= f->smin && v <= f->smax) {
        tuip_step_set(f, v, 1);
    }
    return 1;
}

/* the keys a stepped field takes: ↑/↓ a step and PgUp/PgDn ten on both; on
   a slider ←/→ too and Home/End its ends, and nothing typed */
static int tuip_step_key(TuiNode *f, const TermEvent *ev) {
    const char *k = ev->key;
    if (!f->enabled || f->read_only) {
        return 0;
    }
    int up = strcmp(k, "up") == 0 || (f->stepper == 2 && strcmp(k, "right") == 0);
    int down = strcmp(k, "down") == 0 || (f->stepper == 2 && strcmp(k, "left") == 0);
    int pg = strcmp(k, "page_up") == 0 ? 1 : strcmp(k, "page_down") == 0 ? -1 : 0;
    if (up || down || pg) {
        double by = (pg ? 10.0 * pg : up ? 1.0 : -1.0) * f->sstep;
        tuip_step_set(f, f->svalue + by, 0);
        return 1;
    }
    if (f->stepper == 2) {
        if (strcmp(k, "home") == 0 || strcmp(k, "end") == 0) {
            tuip_step_set(f, k[0] == 'h' ? f->smin : f->smax, 0);
        }
        /* typing into a slider does nothing; every other key (Tab, Enter,
           Ctrl-Q) is the window's */
        return strcmp(k, "home") == 0 || strcmp(k, "end") == 0 ||
               (ev->text[0] && !(ev->mods & (TERM_MOD_CTRL | TERM_MOD_ALT)));
    }
    /* a spin box's text: typed, rubbed out or emptied, kept only while it
       can be a number */
    unsigned m = ev->mods;
    const char *t = f->text ? f->text : "";
    size_t len = strlen(t), caret = f->caret > len ? len : f->caret;
    char now[128];
    if (strcmp(k, "backspace") == 0 || strcmp(k, "delete") == 0) {
        size_t from = caret, to = caret;
        if (k[0] == 'b' ? from == 0 : to >= len) {
            return 1;
        }
        if (k[0] == 'b') from--; else to++;
        snprintf(now, sizeof now, "%.*s%s", (int)from, t, t + to);
        caret = from;
    } else if (strcmp(k, "u") == 0 && (m & TERM_MOD_CTRL)) {
        now[0] = '\0';
        caret = 0;
    } else if (ev->text[0] && !(m & (TERM_MOD_CTRL | TERM_MOD_ALT))) {
        if (len + strlen(ev->text) + 1 > sizeof now) {
            return 1;
        }
        snprintf(now, sizeof now, "%.*s%s%s", (int)caret, t, ev->text, t + caret);
        caret += strlen(ev->text);
    } else {
        return 0;   /* the caret's keys and the rest are a field's */
    }
    if (tuip_spin_typed(f, now)) {
        tui_set(&f->text, now);
        f->caret = caret;
        tui_dirty = 1;
    }
    return 1;
}

/* ---- progress (docs/ui_widgets_1_0.md §3 #6) ---------------------------------- */

/* how far, as gBASIC writes a number; nothing while the length is unknown */
static char *tuip_progress_read(const TuiNode *n) {
    char t[16] = "";
    if (n->pmax > 0) {
        snprintf(t, sizeof t, "%d", n->pvalue);
    }
    return copy_string(t);
}

/* a number of steps done: a fraction dropped towards zero, and below 0 or
   past `max` the bar's end, as a count that overshoots is shown full; while
   the length is unknown there is nothing to move */
static int tuip_progress_write(TuiNode *n, const char *text, char *err, size_t err_size) {
    char *end = NULL;
    double v = strtod(text, &end);
    while (end && *end == ' ') {
        end++;
    }
    if (!*text || !end || *end || !isfinite(v)) {
        return TUI_ERR("`%s` takes a number of steps done, not `%s`", n->name ? n->name : "progress", text);
    }
    v = trunc(v);
    n->pvalue = v < 0 ? 0 : v > n->pmax ? n->pmax : (int)v;
    tui_dirty = 1;
    return 1;
}

/* `[█████░░░░░]  52%`, the bar as wide as the part is laid out; while the
   length is unknown, `[░░ working ░░]` and no share */
static void tuip_progress_draw(const TuiNode *n) {
    int x = n->x, w = n->w;
    TermStyle plain = tui_style(tui_fg, tui_bg, n->enabled ? 0 : TERM_DIM);
    if (n->label && *n->label && n->parent && !tui_is(n->parent, "form")) {
        int lw = tui_text_cells(n->label) + 1;
        tui_put_clipped(x, n->y, lw, n->label, plain);
        x += lw;
        w -= lw;
    }
    int inner = w - 7;
    if (inner < 1) {
        inner = 1;
    }
    char bar[512];
    size_t at = 0;
    bar[at++] = '[';
    int filled = n->pmax > 0 ? (int)((double)n->pvalue * inner / n->pmax) : 0;
    const char *word = " working ";
    int wl = (int)strlen(word), from = (inner - wl) / 2;
    for (int i = 0; i < inner && at + 4 < sizeof bar; i++) {
        if (n->pmax == 0 && inner >= wl && i >= from && i < from + wl) {
            bar[at++] = word[i - from];
        } else {
            const char *cell = n->pmax > 0 && i < filled ? "\xE2\x96\x88" : "\xE2\x96\x91";
            memcpy(bar + at, cell, 3);
            at += 3;
        }
    }
    bar[at++] = ']';
    bar[at] = '\0';
    tui_put_clipped(x, n->y, inner + 2, bar, plain);
    char pct[16] = "";
    if (n->pmax > 0) {
        snprintf(pct, sizeof pct, "%4d%%", (int)((double)n->pvalue * 100.0 / n->pmax));
    }
    if (*pct && w >= inner + 2 + 5) {
        tui_put_clipped(x + inner + 2, n->y, 5, pct, plain);
    }
}

static int tuip_part(TuiNode *p, const char *word, TuiNode *n, char *err, size_t err_size) {
    if (strcmp(word, "memo") == 0 || strcmp(word, "source") == 0) {
        if (tui_is(p, "status")) {
            return TUI_ERR("a status bar holds `text` and `stretch`, and `%s` is neither", word);
        }
        tuie_part(p, word, n);
        if (tui_is(p, "row") && p->parent && tui_is(p->parent, "cells")) {
            tuip_place_in_grid(p, n);
        }
        return 1;
    }
    if (tui_is(p, "status") && strcmp(word, "text") != 0 && strcmp(word, "stretch") != 0) {
        return TUI_ERR("a status bar holds `text` and `stretch`, and `%s` is neither", word);
    }
    if (tui_is(p, "split") && strcmp(word, "field") == 0 && n->label && *n->label) {
        return TUI_ERR("a `field` that is a pane of a `split` has nowhere to put a label -- "
                       "put it in a `row` or a `form` in that pane");
    }
    if (strcmp(word, "choice") == 0) {
        n->index = -1;
    }
    if (tui_is(p, "row") && p->parent && tui_is(p->parent, "cells")) {
        tuip_place_in_grid(p, n);
    }
    return 1;
}

static void *tuip_grid_new(void *parent, const char *word, const char *name, const char *const *headers,
                           int columns, char *err, size_t err_size) {
    TuiNode *p = parent;
    if (!tui_box(p)) {
        TUI_ERR("that container cannot hold anything");
        return NULL;
    }
    if (columns < 0 || columns > 64) {
        TUI_ERR("a table has at most 64 columns here");
        return NULL;
    }
    TuiNode *t = tui_node_new(word, name, NULL);
    t->ncols = columns;
    t->headers = calloc((size_t)(columns ? columns : 1), sizeof(char *));
    if (!t->headers) {
        abort();
    }
    for (int c = 0; c < columns; c++) {
        t->headers[c] = copy_string(headers && headers[c] ? headers[c] : "");
        t->aligns[c] = 'l';
    }
    t->is_tree = strcmp(word, "tree") == 0;
    tui_add_kid(p, t, -1);
    if (tui_is(p, "row") && p->parent && tui_is(p->parent, "cells")) {
        tuip_place_in_grid(p, t);
    }
    return t;
}

static void *tui_table(void *parent, const char *name, const char *const *headers, int columns,
                       char *err, size_t err_size) {
    return tuip_grid_new(parent, "table", name, headers, columns, err, err_size);
}

static void *tui_tree(void *parent, const char *name, const char *const *headers, int columns,
                      char *err, size_t err_size) {
    return tuip_grid_new(parent, "tree", name, headers, columns, err, err_size);
}

static void *tui_virtual_table(void *parent, const char *name, const char *const *headers, int ncols,
                               const char *cell_fn, char *err, size_t err_size) {
    TuiNode *t = tuip_grid_new(parent, "table", name, headers, ncols, err, err_size);
    if (t) {
        t->is_virtual = 1;
        t->cell_fn = tui_dup(cell_fn);
    }
    return t;
}

static TuiNode *tuip_grid_named(void *window, const char *name) {
    TuiNode *t = tui_find(window, name);
    return t && tuip_is_grid(t) ? t : NULL;
}

static int tui_virtual_rows(void *window, const char *name, int rows, char *err, size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || !t->is_virtual) {
        return TUI_ERR("`%s` is not a table that asks for its rows", name);
    }
    t->vrows = rows;
    t->top = 0;
    if (t->selected >= rows) {
        t->selected = -1;
    }
    /* Qt's model is reset, which forgets its selection without a word */
    tuip_marks_cut(t, 0);
    tui_dirty = 1;
    return 1;
}

static int tui_virtual_row_count(void *window, const char *name, int *rows, char *err, size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || !t->is_virtual) {
        return TUI_ERR("`%s` is not a table that asks for its rows", name);
    }
    *rows = (int)t->vrows;
    return 1;
}

static int tui_table_size(void *window, const char *name, int rows, char *err, size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || t->is_virtual || t->is_tree) {
        return TUI_ERR("`%s` is not a table here", name);
    }
    if (rows < 0) {
        return TUI_ERR("a table cannot have fewer than no rows");
    }
    t->editing = 0;   /* a refresh ends a cell being typed into, its rows moved */
    size_t old = (size_t)t->nrows * (size_t)t->ncols, now = (size_t)rows * (size_t)t->ncols;
    for (size_t i = now; i < old; i++) {
        free(t->cells[i]);
    }
    char **cells = realloc(t->cells, (now ? now : 1) * sizeof(char *));
    if (!cells) {
        abort();
    }
    for (size_t i = old; i < now; i++) {
        cells[i] = copy_string("");
    }
    t->cells = cells;
    unsigned char *checks = realloc(t->checks, now ? now : 1);
    if (!checks) {
        abort();
    }
    if (now > old) {
        memset(checks + old, 0, now - old);
    }
    t->checks = checks;
    int lost = t->selected >= rows;
    t->nrows = rows;
    tui_dirty = 1;
    if (tuip_marks_cut(t, rows) && t->multi) {
        tuip_fire_copy(t->on_chosen);
    }
    if (lost) {
        /* the selection went with the rows, and that is announced once the
         * rows are gone, as Qt does after a shrink */
        tuip_select(t, rows ? rows - 1 : -1, 1);
    }
    return 1;
}

static int tui_table_set(void *window, const char *name, int row, int col, const char *text, char *err,
                         size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || t->is_virtual || t->is_tree) {
        return TUI_ERR("`%s` is not a table here", name);
    }
    if (row < 0 || col < 0 || row >= t->nrows || col >= t->ncols) {
        return TUI_ERR("that cell is outside the table");
    }
    tui_set(&t->cells[(size_t)row * t->ncols + col], text);
    if (t->checks) {
        t->checks[(size_t)row * t->ncols + col] = 0;
    }
    tui_dirty = 1;
    return 1;
}

static char *tui_table_get(void *window, const char *name, int row, int col) {
    TuiNode *t = tuip_grid_named(window, name);
    return t ? tuip_cell(t, row, col) : NULL;
}

static int tui_table_rows(void *window, const char *name) {
    TuiNode *t = tuip_grid_named(window, name);
    return t ? (int)tuip_rows(t) : -1;
}

static int tui_table_selected(void *window, const char *name) {
    TuiNode *t = tuip_grid_named(window, name);
    return t ? t->selected : -1;
}

static char *tui_table_heading(void *window, const char *name, int col) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || col < 0 || col >= t->ncols) {
        return NULL;
    }
    return copy_string(t->headers[col]);
}

static int tui_table_choose(void *window, const char *name, const int *rows, int n, char *err,
                            size_t err_size);

static int tui_table_select(void *window, const char *name, int row, char *err, size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t) {
        return TUI_ERR("`%s` is not a table here", name);
    }
    if (row >= tuip_rows(t)) {
        return TUI_ERR(t->is_tree ? "that tree has no such row" : "that row is outside the table");
    }
    if (t->multi) {
        /* a table choosing many: that row alone, the cursor on it */
        tuip_select(t, row < 0 ? -1 : row, 0);
        return tui_table_choose(window, name, &row, row < 0 ? 0 : 1, err, err_size);
    }
    tuip_select(t, row < 0 ? -1 : row, 1);
    return 1;
}

static int tui_table_current(void *window, const char *name, int *row, int *col) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || t->selected < 0) {
        return 0;
    }
    *row = t->selected;
    *col = t->current_col < t->ncols ? t->current_col : 0;
    return 1;
}

static int tui_table_select_cell(void *window, const char *name, int row, int col, char *err,
                                 size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t) {
        return TUI_ERR("`%s` is not a table here", name);
    }
    if (col < 0 || col >= t->ncols) {
        return TUI_ERR("`%s` has no column %d", name, col);
    }
    if (row >= tuip_rows(t)) {
        return TUI_ERR(t->is_tree ? "that tree has no such row" : "that row is outside the table");
    }
    int same_row = row == t->selected;
    int moved_col = col != t->current_col;
    t->current_col = col;
    tuip_select(t, row < 0 ? -1 : row, 1);
    if (same_row && moved_col && row >= 0) {
        tuip_fire_copy(t->on_chosen);
    }
    tui_dirty = 1;
    return 1;
}

static int tui_table_chosen(void *window, const char *name, int *rows, int cap) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || t->is_tree) {
        return -1;
    }
    if (!t->multi) {
        if (t->selected < 0) {
            return 0;
        }
        if (cap > 0) {
            rows[0] = t->selected;
        }
        return 1;
    }
    int n = 0;
    long have = tuip_rows(t);
    for (long i = 0; i < t->marks_cap && i < have; i++) {
        if (t->marks[i]) {
            if (n < cap) {
                rows[n] = (int)i;
            }
            n++;
        }
    }
    return n;
}

static int tui_table_choose(void *window, const char *name, const int *rows, int n, char *err,
                            size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || t->is_tree) {
        return TUI_ERR("`%s` is not a table here", name);
    }
    long have = tuip_rows(t);
    for (int i = 0; i < n; i++) {
        if (rows[i] < 0 || rows[i] >= have) {
            return TUI_ERR("that row is outside the table");
        }
    }
    int moved = 0;
    unsigned char *want = calloc((size_t)(have ? have : 1), 1);
    if (!want) {
        abort();
    }
    for (int i = 0; i < n; i++) {
        want[rows[i]] = 1;
    }
    for (long i = 0; i < have; i++) {
        if (tuip_marked(t, i) != want[i]) {
            tuip_mark(t, i, want[i]);
            moved = 1;
        }
    }
    free(want);
    if (moved) {
        tuip_fire_copy(t->on_chosen);
    }
    return 1;
}

static int tui_table_put(void *window, const char *name, int row, int col, const char *text, int check,
                         int announce, char *err, size_t err_size) {
    TuiNode *t = tuip_grid_named(window, name);
    if (t && t->is_virtual) {
        return TUI_ERR("`%s` asks its function for its cells, so a cell cannot be put -- change what the "
                       "function answers", name);
    }
    if (t && t->is_tree) {
        return TUI_ERR("`%s` is a tree, whose cells are its rows' -- change the rows and refresh it", name);
    }
    if (!t) {
        return TUI_ERR("`%s` is not a table here", name);
    }
    if (row < 0 || col < 0 || row >= t->nrows || col >= t->ncols) {
        return TUI_ERR("that cell is outside the table");
    }
    size_t at = (size_t)row * t->ncols + col;
    const char *now = check >= 0 ? (check ? "true" : "false") : (text ? text : "");
    int moved = strcmp(t->cells[at] ? t->cells[at] : "", now) != 0;
    tui_set(&t->cells[at], now);
    t->checks[at] = check >= 0;
    tui_dirty = 1;
    if (announce && moved) {
        tuip_fire_copy(t->on_changed);
    }
    return 1;
}

static int tui_column_align(void *table_node, int col, const char *align, char *err, size_t err_size) {
    TuiNode *t = table_node;
    if (!tuip_is_grid(t) || col < 0 || col >= t->ncols) {
        return TUI_ERR("that column is outside the table");
    }
    t->aligns[col] = strcmp(align, "right") == 0 ? 'r' : strcmp(align, "center") == 0 ? 'c' : 'l';
    tui_dirty = 1;
    return 1;
}

static const char *tui_cell_alignment(void *window, const char *name, int row, int col) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || row < 0 || row >= tuip_rows(t) || col < 0 || col >= t->ncols) {
        return NULL;
    }
    return tuip_align_of(t, col);
}

static int tui_column_count(void *window, const char *name) {
    TuiNode *t = tuip_grid_named(window, name);
    return t ? t->ncols : -1;
}

static int tui_tree_clear(void *window, const char *name) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || !t->is_tree) {
        return 0;
    }
    for (long i = 0; i < (long)t->nrows * t->ncols; i++) {
        free(t->cells[i]);
    }
    t->nrows = 0;
    t->top = 0;
    tui_dirty = 1;
    if (t->selected >= 0) {
        tuip_select(t, -1, 1);
    }
    return 1;
}

static int tui_tree_add(void *window, const char *name, int depth, const char *const *cells, int columns) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || !t->is_tree) {
        return 0;
    }
    /* deeper than one below the last row: under the deepest there is */
    int prev = t->nrows ? t->depths[t->nrows - 1] : -1;
    if (depth < 0) depth = 0;
    if (depth > prev + 1) depth = prev + 1;
    if (t->nrows == t->rows_cap) {
        t->rows_cap = t->rows_cap ? t->rows_cap * 2 : 16;
        t->depths = realloc(t->depths, sizeof(int) * (size_t)t->rows_cap);
        if (!t->depths) {
            abort();
        }
    }
    char **grown = realloc(t->cells, sizeof(char *) * (size_t)(t->nrows + 1) * (size_t)(t->ncols ? t->ncols : 1));
    if (!grown) {
        abort();
    }
    t->cells = grown;
    for (int c = 0; c < t->ncols; c++) {
        t->cells[(size_t)t->nrows * t->ncols + c] = copy_string(c < columns && cells[c] ? cells[c] : "");
    }
    t->depths[t->nrows++] = depth;
    tui_dirty = 1;
    return 1;
}

static int tui_tree_depth(void *window, const char *name, int row) {
    TuiNode *t = tuip_grid_named(window, name);
    if (!t || !t->is_tree) {
        return -2;
    }
    if (row < 0 || row >= t->nrows) {
        return -1;
    }
    return t->depths[row];
}

/* the tree members the front reaches through the table ones */
static int tui_tree_rows(void *window, const char *name) {
    return tui_table_rows(window, name);
}

static char *tui_tree_get(void *window, const char *name, int row, int col) {
    return tui_table_get(window, name, row, col);
}

static char *tui_tree_heading(void *window, const char *name, int col) {
    return tui_table_heading(window, name, col);
}

static int tui_tree_selected(void *window, const char *name) {
    return tui_table_selected(window, name);
}

static int tui_tree_select(void *window, const char *name, int row, char *err, size_t err_size) {
    return tui_table_select(window, name, row, err, err_size);
}

/* ---- choice ---------------------------------------------------------------------- */

static TuiNode *tuip_choice_named(void *window, const char *name, char *err, size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (n && !tui_is(n, "choice")) {
        TUI_ERR("`%s` is not a `choice`, so it holds no list", name);
        return NULL;
    }
    return n;
}

static int tui_choice_clear(void *window, const char *name, char *err, size_t err_size) {
    TuiNode *c = tuip_choice_named(window, name, err, err_size);
    if (!c) {
        return 0;
    }
    for (int i = 0; i < c->nitems; i++) {
        free(c->items[i]);
    }
    c->nitems = 0;
    int had = c->index >= 0;
    c->index = -1;
    tui_dirty = 1;
    if (c->editable) {
        /* a combo box's clear() empties what it shows, typed or picked */
        tuip_combo_put(c, "", -1);
        return 1;
    }
    if (had) {
        tuip_fire_copy(c->on_changed);   /* as a combo box's clear() says it */
    }
    return 1;
}

static int tui_choice_add(void *window, const char *name, const char *item, char *err, size_t err_size) {
    TuiNode *c = tuip_choice_named(window, name, err, err_size);
    if (!c) {
        return 0;
    }
    char **items = realloc(c->items, sizeof(char *) * (size_t)(c->nitems + 1));
    if (!items) {
        abort();
    }
    c->items = items;
    c->items[c->nitems++] = copy_string(item);
    int first = c->index < 0;
    if (c->editable && c->nitems == 1) {
        /* an empty editable box takes its first item as Qt's does; one
           holding typed text keeps it */
        if (!c->text || !*c->text) {
            tuip_combo_put(c, item, 0);
        }
        return 1;
    }
    if (c->editable) {
        return 1;
    }
    if (first) {
        c->index = 0;    /* the first item shows, as a combo box shows it */
    }
    tui_dirty = 1;
    if (first) {
        tuip_fire_copy(c->on_changed);   /* and says so, as it does */
    }
    return 1;
}

/* ---- menus and popups ---------------------------------------------------------------- */

static void *tui_menu(void *window, void *parent_menu, const char *title, char *err, size_t err_size) {
    TuiNode *root = window;
    TuiNode *parent = parent_menu;
    if (!parent) {
        parent = tuip_menubar(root);
        if (!parent) {
            parent = tui_node_new("menubar", NULL, NULL);
            parent->furniture = 1;
            tui_add_kid(root, parent, -1);
        }
    } else if (!(tui_is(parent, "menu") || tui_is(parent, "popup"))) {
        TUI_ERR("a menu belongs on the window, in a menu or in a popup");
        return NULL;
    }
    TuiNode *m = tui_node_new("menu", NULL, NULL);
    m->title = tui_dup(title);
    tui_add_kid(parent, m, -1);
    return m;
}

static void *tui_menu_item(void *window, void *menu, const char *name, const char *label, char *err,
                           size_t err_size) {
    (void)window;
    TuiNode *m = menu;
    if (!(tui_is(m, "menu") || tui_is(m, "popup") || tui_is(m, "toolbar"))) {
        TUI_ERR("an item belongs in a menu, a popup or a toolbar");
        return NULL;
    }
    TuiNode *it = tui_node_new("item", name, label);
    it->text = tui_dup(label ? label : "");
    tui_add_kid(m, it, -1);
    return it;
}

static int tui_menu_separator(void *menu, char *err, size_t err_size) {
    TuiNode *m = menu;
    if (!(tui_is(m, "menu") || tui_is(m, "popup") || tui_is(m, "toolbar"))) {
        return TUI_ERR("a separator here belongs in a menu, a popup or a toolbar");
    }
    tui_add_kid(m, tui_node_new("separator", NULL, NULL), -1);
    return 1;
}

static void *tui_popup_menu(void *window, const char *name, char *err, size_t err_size) {
    (void)err;
    (void)err_size;
    TuiNode *p = tui_node_new("popup", name, NULL);
    p->furniture = 1;
    tui_add_kid(window, p, -1);
    return p;
}

static int tui_menu_count(void *window) {
    TuiNode *bar = tuip_menubar(window);
    return bar ? bar->nkids : 0;
}

static char *tui_menu_title(void *window, int index) {
    TuiNode *bar = tuip_menubar(window);
    if (!bar || index < 0 || index >= bar->nkids) {
        return NULL;
    }
    return copy_string(bar->kids[index]->title ? bar->kids[index]->title : "");
}

static int tuip_entries(TuiNode *m) {
    return m ? m->nkids : -1;
}

static char *tuip_entry_title(TuiNode *m, int entry, int *is_separator) {
    if (!m || entry < 0 || entry >= m->nkids) {
        return NULL;
    }
    TuiNode *e = m->kids[entry];
    *is_separator = tui_is(e, "separator");
    if (*is_separator) {
        return NULL;
    }
    return copy_string(tui_is(e, "menu") ? (e->title ? e->title : "") : (e->text ? e->text : ""));
}

static int tui_menu_entry_count(void *window, int index) {
    TuiNode *bar = tuip_menubar(window);
    if (!bar || index < 0 || index >= bar->nkids) {
        return -1;
    }
    return tuip_entries(bar->kids[index]);
}

static char *tui_menu_entry_title(void *window, int index, int entry, int *is_separator) {
    TuiNode *bar = tuip_menubar(window);
    if (!bar || index < 0 || index >= bar->nkids) {
        return NULL;
    }
    return tuip_entry_title(bar->kids[index], entry, is_separator);
}

static TuiNode *tuip_popup_named(void *window, const char *name) {
    TuiNode *n = tui_find(window, name);
    return n && tui_is(n, "popup") ? n : NULL;
}

static int tui_popup_entry_count(void *window, const char *name) {
    TuiNode *p = tuip_popup_named(window, name);
    return p ? tuip_entries(p) : -1;
}

static char *tui_popup_entry_title(void *window, const char *name, int entry, int *is_separator) {
    return tuip_entry_title(tuip_popup_named(window, name), entry, is_separator);
}

/* whether a menu would show anything: a visible item, or a submenu that would */
static int tuip_shows_anything(TuiNode *m) {
    for (int i = 0; i < m->nkids; i++) {
        TuiNode *e = m->kids[i];
        if (!e->visible) {
            continue;
        }
        if (tui_is(e, "item") || (tui_is(e, "menu") && tuip_shows_anything(e))) {
            return 1;
        }
    }
    return 0;
}

static int tui_popup(void *window, const char *name, const char *under, int *shown, char *err,
                     size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (!n) {
        return 0;
    }
    if (!tui_is(n, "popup")) {
        return TUI_ERR("`%s` is a `%s`, not a popup menu", name, tui_is(n, "window") ? "window" : n->word);
    }
    int x = 2, y = 2;
    if (under) {
        TuiNode *u = tui_find(window, under);
        if (!u) {
            return TUI_ERR("there is nothing called `%s` to pop under", under);
        }
        tui_render();
        x = u->x;
        y = u->y + 1;
    }
    *shown = tuip_shows_anything(n);
    n->x = x * 8;
    n->y = y * 16;
    if (*shown) {
        tuip_overlay_close_all();
        tuip_overlay_push(n, x, y, -1);
        tui_render();
    }
    return 1;
}

/* ---- tabs ------------------------------------------------------------------------- */

static int tui_which_tab(void) {
    return tuip_which;
}

static int tui_tab_count(void *window, const char *name) {
    TuiNode *n = tui_find(window, name);
    return n && tui_is(n, "tabs") ? n->nkids : -1;
}

static char *tui_tab_caption(void *window, const char *name, int index) {
    TuiNode *n = tui_find(window, name);
    if (!n || !tui_is(n, "tabs") || index < 0 || index >= n->nkids) {
        return NULL;
    }
    return copy_string(n->kids[index]->title ? n->kids[index]->title : "");
}

/* ---- split, scroll, cells -------------------------------------------------------------- */

/* The nearest split or scroll above a part, and which of its panes holds it. */
static TuiNode *tuip_region(TuiNode *n, int *index) {
    TuiNode *child = n;
    for (TuiNode *p = n->parent; p; child = p, p = p->parent) {
        if (tui_is(p, "split")) {
            *index = 0;
            for (int i = 0; i < p->nkids; i++) {
                if (p->kids[i] == child) {
                    *index = i;
                }
            }
            return p;
        }
        if (tui_is(p, "scroll")) {
            *index = 0;
            return p;
        }
    }
    return NULL;
}

static int tui_pane_of(void *window, const char *name, char **kind, char **direction, int *panes,
                       int *index, int *resizable) {
    TuiNode *n = tui_find(window, name);
    if (!n) {
        return 0;
    }
    int at = 0;
    TuiNode *r = tuip_region(n, &at);
    if (!r) {
        return 0;
    }
    if (tui_is(r, "split")) {
        *kind = copy_string("split");
        *direction = copy_string(r->direction ? "down" : "across");
        *panes = r->nkids;
        *index = at;
        *resizable = 1;
    } else {
        *kind = copy_string("scroll");
        *direction = NULL;
        *panes = 1;
        *index = 0;
        *resizable = 1;
    }
    return 1;
}

static int tui_pane_sizes(void *window, const char *name, int *out, int *count, char *err, size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (!n) {
        return 0;
    }
    int at;
    TuiNode *r = tuip_region(n, &at);
    if (!r || !tui_is(r, "split")) {
        return TUI_ERR("`%s` is not in a split", name);
    }
    if (*count == 0) {
        *count = r->nkids;
        return 1;
    }
    tui_render();
    for (int i = 0; i < r->nkids && i < *count; i++) {
        TuiNode *k = r->kids[i];
        out[i] = r->direction ? k->h * 16 : k->w * 8;
    }
    *count = r->nkids;
    return 1;
}

static int tui_resize_panes(void *window, const char *name, const int *sizes, int count, char *err,
                            size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (!n) {
        return 0;
    }
    int at;
    TuiNode *r = tuip_region(n, &at);
    if (!r || !tui_is(r, "split")) {
        return TUI_ERR("`%s` is not in a split", name);
    }
    if (count != r->nkids) {
        return TUI_ERR("that split has %d panes and %d size%s given", r->nkids, count,
                       count == 1 ? " was" : "s were");
    }
    for (int i = 0; i < count; i++) {
        if (sizes[i] < 0) {
            return TUI_ERR("a pane cannot be %d %s", sizes[i], r->direction ? "high" : "wide");
        }
    }
    for (int i = 0; i < count && i < 16; i++) {
        r->sizes[i] = sizes[i];
    }
    r->nsizes = count;
    tui_dirty = 1;
    tui_render();
    return 1;
}

static int tui_scrolled(void *window, const char *name, double *at, char *err, size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (!n) {
        return 0;
    }
    if (tui_is(n, "column") && n->parent && tui_is(n->parent, "scroll")) {
        n = n->parent;
    }
    if (tui_is(n, "scroll")) {
        *at = n->offset * 16;
        return 2;
    }
    if (tuip_is_grid(n)) {
        *at = n->top * 16;
        return 2;
    }
    if (tuie_is(n)) {
        *at = n->ed->top;   /* an editor's scrollbar counts lines, on Qt too */
        return 2;
    }
    return 1;
}

static int tui_append_text(void *window, const char *name, const char *text, char *err,
                           size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (!n) {
        return 0;
    }
    if (!tuie_is(n)) {
        return TUI_ERR("a `%s` has no `append` -- write its whole text", n->word);
    }
    tuie_append(n, text ? text : "");
    return 1;
}

static int tui_scroll_to(void *window, const char *name, double at, char *err, size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (!n) {
        return 0;
    }
    if (tui_is(n, "scroll")) {
        n->offset = (int)(at / 16);
        tui_dirty = 1;
        tui_render();
        return 1;
    }
    if (tuip_is_grid(n)) {
        n->top = (int)(at / 16);
        tui_dirty = 1;
        tui_render();
        return 1;
    }
    if (tuie_is(n)) {
        n->ed->top = at > 0 ? (int)at : 0;
        tui_dirty = 1;
        tui_render();
        return 1;
    }
    return TUI_ERR("`%s` does not scroll", name);
}

static int tui_scroll(void *window, const char *name, double notches, int mods, int *claimed, char *err,
                      size_t err_size) {
    TuiNode *n = tui_named(window, name, err, err_size);
    if (!n) {
        return 0;
    }
    tui_render();
    *claimed = tuip_wheel_at(n, notches, mods);
    tui_render();
    return 1;
}

static int tui_wheel_event(int *dy, int *dx, int *ctrl, int *shift, int *alt) {
    if (!tuip_wheel_live) {
        return 0;
    }
    *dy = (int)(tuip_wheel_dy >= 0 ? ceil(tuip_wheel_dy) : floor(tuip_wheel_dy));
    *dx = (int)(tuip_wheel_dx >= 0 ? ceil(tuip_wheel_dx) : floor(tuip_wheel_dx));
    *ctrl = tuip_wheel_ctrl;
    *shift = tuip_wheel_shift;
    *alt = tuip_wheel_alt;
    return 1;
}

static int tui_wheel_exact(double *dy, double *dx) {
    if (!tuip_wheel_live) {
        return 0;
    }
    *dy = tuip_wheel_dy;
    *dx = tuip_wheel_dx;
    return 1;
}

static int tui_swallow(char *err, size_t err_size) {
    if (!tuip_wheel_live) {
        return TUI_ERR("no event is being handled");
    }
    tuip_wheel_swallowed = 1;
    return 1;
}

static int tui_span(void *widget, long across, long down, char *err, size_t err_size) {
    TuiNode *n = widget;
    if (!(n->parent && tui_is(n->parent, "row") && n->parent->parent && tui_is(n->parent->parent, "cells"))) {
        return TUI_ERR("`across:` and `down:` only mean something inside `cells`");
    }
    if (across < 1 || down < 1) {
        return TUI_ERR("a span covers at least one cell");
    }
    n->across = (int)across;
    n->down = (int)down;
    tui_dirty = 1;
    return 1;
}

static int tui_cell_of(void *window, const char *name, int *row, int *col, int *across, int *down) {
    TuiNode *n = tui_find(window, name);
    if (!n || n->grid_col < 0 || n->grid_row < 0) {
        return 0;
    }
    *row = n->grid_row;
    *col = n->grid_col;
    *across = n->across;
    *down = n->down;
    return 1;
}

/* ---- properties, events and drive verbs for these parts -------------------------------- */

/* Each answers -1 when the part or word is not this file's, so the core's
 * own answer stands. */
static int tuip_set_text(TuiNode *n, const char *prop, const char *value, char *err, size_t err_size) {
    if (n->stepper && (strcmp(prop, "min") == 0 || strcmp(prop, "max") == 0 || strcmp(prop, "step") == 0)) {
        return TUI_ERR("`%s` is a number", prop);
    }
    if (tui_is(n, "progress") && strcmp(prop, "max") == 0) {
        return TUI_ERR("`max` is a whole number of steps, 0 or more (0: the length is unknown)");
    }
    if (strcmp(prop, "notice") == 0) {
        return TUI_ERR("`notice` is read only: ui.notify shows one");
    }
    if (tui_is(n, "picture") && (strcmp(prop, "file") == 0 || strcmp(prop, "svg") == 0)) {
        /* kept as Qt keeps them; a file that is not there is refused in Qt's
           words, as a person would want told on either */
        if (strcmp(prop, "file") == 0 && *value && access(value, F_OK) != 0) {
            return TUI_ERR("there is no file `%s` to show", value);
        }
        int file = strcmp(prop, "file") == 0;
        tui_set(&n->text, file ? value : "");
        tui_set(&n->svg, file ? "" : value);
        tui_dirty = 1;
        return 1;
    }
    if (tui_is(n, "field") && strcmp(prop, "mask") == 0) {
        /* an input mask (§3 #11), Qt's language; "" takes it away. The text
           it held is put back through it, as Qt's setInputMask does. */
        if (n->stepper || n->datekind) {
            return TUI_ERR("`mask` shapes a text field's typing, and a stepped, slid or dated field is not one");
        }
        char *had = n->mask ? tuim_text(n) : copy_string(n->text ? n->text : "");
        tuim_free(n);
        free(n->mask_src);
        n->mask_src = NULL;
        int moved = 0;
        if (*value) {
            n->mask = tuim_parse(value);
            n->mask_src = copy_string(value);
            tuim_put(n, had);
            char *now = tuim_text(n);
            moved = strcmp(now, had) != 0;   /* what it held, refused by the mask */
            free(now);
        } else {
            tui_set(&n->text, had);
            n->caret = strlen(had);
        }
        free(had);
        tui_dirty = 1;
        if (moved) {
            tui_field_changed(n);
        }
        return 1;
    }
    if (tui_is(n, "field") && n->mask && strcmp(prop, "text") == 0) {
        return tuim_write(n, value);
    }
    if (strcmp(prop, "radios") == 0) {
        if (!tui_is(n, "choice") || !n->radios) {
            return TUI_ERR("`radios` belongs to a choice drawn as radios");
        }
        n->radios = strcmp(value, "down") == 0 ? 2 : 1;
        return 1;
    }
    if (tuie_is(n)) {
        int own = tuie_set_text_prop(n, prop, value);
        if (own != -1) {
            return own;
        }
    }
    if (tui_is(n, "item") && strcmp(prop, "text") == 0) {
        tui_set(&n->text, value);
        return 1;
    }
    if (tui_is(n, "item") && strcmp(prop, "shortcut") == 0) {
        tui_set(&n->shortcut, value);
        return 1;
    }
    if (tui_is(n, "item") && strcmp(prop, "icon") == 0) {
        return 1;
    }
    if (tui_is(n, "choice") && n->editable && strcmp(prop, "text") == 0) {
        tuip_combo_put(n, value, tuip_combo_find(n, value));
        return 1;
    }
    if (tui_is(n, "choice") && strcmp(prop, "text") == 0) {
        for (int i = 0; i < n->nitems; i++) {
            if (strcmp(n->items[i], value) == 0) {
                /* a program's pick is a change too, as Qt's currentIndexChanged
                   says it, and as a field's text already is here */
                int changed = n->index != i;
                n->index = i;
                tui_dirty = 1;
                if (changed) {
                    tuip_fire_copy(n->on_changed);
                }
                return 1;
            }
        }
        return TUI_ERR("`%s` has no choice `%s` -- fill its list with ui.options first",
                       n->name ? n->name : "choice", value);
    }
    if (tui_is(n, "tabs") && strcmp(prop, "tab_side") == 0) {
        if (strcmp(value, "top") && strcmp(value, "bottom")) {
            return TUI_ERR("`tab_side:` is top or bottom here");
        }
        n->tab_side_bottom = strcmp(value, "bottom") == 0;
        tui_dirty = 1;
        return 1;
    }
    if (tui_is(n, "toolbar") && strcmp(prop, "toolbar_shows") == 0) {
        snprintf(n->toolbar_shows, sizeof n->toolbar_shows, "%s", value);
        return 1;
    }
    if (tui_is(n, "toolbar") && strcmp(prop, "title") == 0) {
        tui_set(&n->title, value);
        return 1;
    }
    return -1;
}

static int tuip_set_bool(TuiNode *n, const char *prop, int value, char *err, size_t err_size) {
    if (tuie_is(n)) {
        int own = tuie_set_bool(n, prop, value);
        if (own != -1) {
            return own;
        }
    } else if (strcmp(prop, "whitespace") == 0) {
        return TUI_ERR("`whitespace` is a setting of a `source` or a `memo`, and `%s` is neither",
                       n->name ? n->name : n->word);
    }
    int *slot = NULL;
    if (tuip_is_grid(n)) {
        if (strcmp(prop, "headings") == 0) slot = &n->headings;
        else if (strcmp(prop, "striped") == 0) slot = &n->striped;
        else if (strcmp(prop, "sortable") == 0) slot = &n->sortable;
        else if (strcmp(prop, "expanders") == 0 && n->is_tree) slot = &n->expanders;
        else if (strcmp(prop, "read_only") == 0) slot = &n->display_only;
        else if (strcmp(prop, "multi") == 0 && !n->is_tree) {
            /* on, the row chosen is the first mark; off, the first mark is
               the row chosen, as Qt keeps it */
            if (value && !n->multi) {
                tuip_marks_cut(n, 0);
                tuip_mark(n, n->selected, 1);
            } else if (!value && n->multi) {
                long first = -1, count = 0;
                for (long i = 0; i < n->marks_cap; i++) {
                    if (n->marks[i]) {
                        if (first < 0) first = i;
                        count++;
                    }
                }
                tuip_marks_cut(n, 0);
                if (first >= 0) {
                    n->selected = (int)first;
                }
                n->multi = 0;
                tui_dirty = 1;
                if (count > 1) {
                    /* the rows let go are a change of what is chosen */
                    tuip_fire_copy(n->on_chosen);
                }
                return 1;
            }
            n->multi = value != 0;
            tui_dirty = 1;
            return 1;
        }
    } else if (tui_is(n, "item")) {
        if (strcmp(prop, "checkable") == 0) slot = &n->checkable;
        else if (strcmp(prop, "checked") == 0) slot = &n->checked;
    } else if (tui_is(n, "field") && strcmp(prop, "complete") == 0) {
        return TUI_ERR("`complete` is read only: it says whether every place a mask needs is filled");
    } else if (tui_is(n, "field") && strcmp(prop, "clearable") == 0) {
        if (n->stepper || n->datekind) {
            return TUI_ERR("`clearable` gives a text field a clear button, and a stepped, slid or dated field "
                           "is not one");
        }
        n->clearable = value != 0;
        tui_dirty = 1;
        return 1;
    } else if (tui_is(n, "group") && strcmp(prop, "collapsible") == 0) {
        n->collapsible = value != 0;
        tui_dirty = 1;
        return 1;
    } else if (tui_is(n, "group") && strcmp(prop, "collapsed") == 0) {
        if (!n->collapsible) {
            return TUI_ERR("`collapsed` opens and shuts a group declared `collapsible: true`");
        }
        tuip_group_turn(n, value);
        return 1;
    } else if (tui_is(n, "tabs")) {
        if (strcmp(prop, "movable") == 0) slot = &n->movable;
        else if (strcmp(prop, "closable") == 0) slot = &n->closable;
    }
    if (!slot) {
        return -1;
    }
    *slot = value;
    tui_dirty = 1;
    return 1;
}

static int tuip_set_number(TuiNode *n, const char *prop, double value, char *err, size_t err_size) {
    if (n->stepper && (strcmp(prop, "min") == 0 || strcmp(prop, "max") == 0 || strcmp(prop, "step") == 0 ||
                       strcmp(prop, "decimals") == 0)) {
        return tuip_step_bound(n, prop, value, err, err_size);
    }
    if (tui_is(n, "progress") && strcmp(prop, "max") == 0) {
        if (!(value >= 0) || value != floor(value) || value > 2147483647.0) {
            return TUI_ERR("`max` is a whole number of steps, 0 or more (0: the length is unknown)");
        }
        n->pmax = (int)value;
        if (n->pvalue > n->pmax) {
            n->pvalue = n->pmax;   /* a value past the new end shows the bar full */
        }
        tui_dirty = 1;
        return 1;
    }
    if (tuie_is(n)) {
        int own = tuie_set_number(n, prop, value);
        if (own != -1) {
            return own;
        }
    }
    if (tuip_is_grid(n) && n->is_tree && strcmp(prop, "indent") == 0) {
        n->indent = tui_cells_across(value);
        if (n->indent < 1) n->indent = 1;
        tui_dirty = 1;
        return 1;
    }
    if (tui_is(n, "tabs") && strcmp(prop, "index") == 0) {
        int to = (int)value;
        if (to < 0 || to >= n->nkids) {
            return TUI_ERR("that `tabs` has no tab %d", to);
        }
        int changed = to != n->index;
        n->index = to;
        tui_dirty = 1;
        if (changed) {
            tuip_fire_tab(n->on_changed, to);
        }
        return 1;
    }
    if (tui_is(n, "choice") && strcmp(prop, "index") == 0) {
        int to = (int)value;
        if (to < 0 || to >= n->nitems) {
            return TUI_ERR("that `choice` has no item %d", to);
        }
        if (n->editable) {
            tuip_combo_put(n, n->items[to], to);
            return 1;
        }
        int changed = to != n->index;
        n->index = to;
        tui_dirty = 1;
        if (changed) {
            tuip_fire_copy(n->on_changed);
        }
        return 1;
    }
    return -1;
}

static int tuip_get(TuiNode *n, const char *prop, char *kind, double *num, char **text) {
    if (tuie_is(n) && tuie_get(n, prop, kind, num, text)) {
        return 1;
    }
#define TUIP_B(v) do { *kind = 'b'; *num = (v); return 1; } while (0)
#define TUIP_N(v) do { *kind = 'n'; *num = (v); return 1; } while (0)
    if (tui_is(n, "progress") && strcmp(prop, "max") == 0) {
        TUIP_N(n->pmax);
    }
    if (n->stepper && strcmp(prop, "min") == 0) {
        TUIP_N(n->smin);
    }
    if (n->stepper && strcmp(prop, "max") == 0) {
        TUIP_N(n->stepper == 2 ? tuip_step_normal(n, n->smax) : n->smax);
    }
    if (n->stepper && strcmp(prop, "step") == 0) {
        TUIP_N(n->sstep);
    }
    if (tui_is(n, "progress") && strcmp(prop, "text") == 0) {
        /* what the bar says, as Qt's QProgressBar text: the share done,
           truncated, or nothing while the length is unknown */
        char t[16] = "";
        if (n->pmax > 0) {
            snprintf(t, sizeof t, "%d%%", (int)((double)n->pvalue * 100.0 / n->pmax));
        }
        *kind = 't';
        *text = copy_string(t);
        return 1;
    }
    if (tui_is(n, "choice") && n->radios && strcmp(prop, "checked") == 0) {
        *kind = 't';
        *text = copy_string(n->index >= 0 && n->index < n->nitems ? n->items[n->index] : "");
        return 1;
    }
    if (tui_is(n, "choice") && n->radios && strcmp(prop, "direction") == 0) {
        *kind = 't';
        *text = copy_string(n->radios == 2 ? "down" : "across");
        return 1;
    }
#define TUIP_T(v) do { *kind = 't'; *text = copy_string((v) ? (v) : ""); return 1; } while (0)
    if (tuip_is_grid(n)) {
        if (strcmp(prop, "columns") == 0) TUIP_N(n->ncols);
        if (strcmp(prop, "count") == 0) {
            if (n->is_tree) {
                int top = 0;
                for (int i = 0; i < n->nrows; i++) {
                    top += n->depths[i] == 0;
                }
                TUIP_N(top);
            }
            TUIP_N(tuip_rows(n));
        }
        if (strcmp(prop, "read_only") == 0) TUIP_B(n->display_only || n->is_virtual || n->is_tree);
        if (strcmp(prop, "headings") == 0) TUIP_B(n->headings);
        if (strcmp(prop, "striped") == 0) TUIP_B(n->striped);
        if (strcmp(prop, "sortable") == 0) TUIP_B(n->sortable);
        if (!n->is_tree && strcmp(prop, "multi") == 0) TUIP_B(n->multi);
        if (n->is_tree && strcmp(prop, "expanders") == 0) TUIP_B(n->expanders);
        if (n->is_tree && strcmp(prop, "indent") == 0) TUIP_N(n->indent * 8);
    }
    if (tui_is(n, "group") && strcmp(prop, "collapsed") == 0) TUIP_B(n->collapsed);
    if (tui_is(n, "picture") && strcmp(prop, "file") == 0) TUIP_T(n->text);
    if (tui_is(n, "picture") && strcmp(prop, "svg") == 0) TUIP_T(n->svg);
    if (tui_is(n, "window") && strcmp(prop, "notice") == 0) TUIP_T(tui_notice_now(n) ? n->notice : "");
    if (tui_is(n, "field") && !n->stepper && !n->datekind && strcmp(prop, "clearable") == 0) TUIP_B(n->clearable);
    if (tui_is(n, "field") && !n->stepper && !n->datekind && strcmp(prop, "mask") == 0) TUIP_T(n->mask_src ? n->mask_src : "");
    if (tui_is(n, "field") && !n->stepper && !n->datekind && strcmp(prop, "complete") == 0) TUIP_B(n->mask ? tuim_complete(n) : 1);
    if (tui_is(n, "choice")) {
        if (strcmp(prop, "index") == 0) TUIP_N(n->index);
        if (strcmp(prop, "count") == 0) TUIP_N(n->nitems);
        if (strcmp(prop, "text") == 0 && n->editable) TUIP_T(n->text);
        if (strcmp(prop, "text") == 0) TUIP_T(n->index >= 0 && n->index < n->nitems ? n->items[n->index] : "");
    }
    if (tui_is(n, "item")) {
        if (strcmp(prop, "text") == 0) TUIP_T(n->text);
        if (strcmp(prop, "shortcut") == 0) TUIP_T(n->shortcut);
        if (strcmp(prop, "checkable") == 0) TUIP_B(n->checkable);
        if (strcmp(prop, "checked") == 0) TUIP_B(n->checked);
    }
    if (tui_is(n, "tabs")) {
        if (strcmp(prop, "count") == 0) TUIP_N(n->nkids);
        if (strcmp(prop, "index") == 0) TUIP_N(n->index);
        if (strcmp(prop, "movable") == 0) TUIP_B(n->movable);
        if (strcmp(prop, "closable") == 0) TUIP_B(n->closable);
        if (strcmp(prop, "tab_side") == 0) TUIP_T(n->tab_side_bottom ? "bottom" : "top");
    }
    if (tui_is(n, "toolbar")) {
        if (strcmp(prop, "title") == 0) TUIP_T(n->title);
        if (strcmp(prop, "toolbar_shows") == 0) TUIP_T(n->toolbar_shows[0] ? n->toolbar_shows : "icons");
    }
    if (tui_is(n, "popup")) {
        if (strcmp(prop, "x") == 0) TUIP_N(n->x);
        if (strcmp(prop, "y") == 0) TUIP_N(n->y);
    }
#undef TUIP_B
#undef TUIP_N
#undef TUIP_T
    return -1;
}

static char **tuip_event_slot(TuiNode *n, const char *signal) {
    if (strcmp(signal, "changed") == 0 && tuie_is(n)) return &n->on_changed;
    if (strcmp(signal, "gutter") == 0 && tuie_is(n) && n->ed->source) return &n->ed->on_gutter;
    if (strcmp(signal, "chosen") == 0 && tuip_is_grid(n)) return &n->on_chosen;
    if (strcmp(signal, "changed") == 0 && tuip_is_grid(n) && !n->is_tree && !n->is_virtual) return &n->on_changed;
    if (strcmp(signal, "activated") == 0 && (tuip_is_grid(n) || tui_is(n, "choice"))) return &n->on_activated;
    if (strcmp(signal, "changed") == 0 && (tui_is(n, "choice") || tui_is(n, "tabs") || tui_is(n, "item") ||
                                           tui_is(n, "group"))) return &n->on_changed;
    if (strcmp(signal, "pressed") == 0 && tui_is(n, "item")) return &n->on_pressed;
    if (strcmp(signal, "wheel") == 0) return &n->on_wheel;
    return NULL;
}

/* ui.click and ui.right_click aimed at a row or a tab */
static int tuip_click_row(TuiNode *n, int row, int right, char *err, size_t err_size) {
    if (tuip_is_grid(n)) {
        if (row >= tuip_rows(n)) {
            return TUI_ERR(n->is_tree ? "that tree has no such row" : "that table has no such row");
        }
        tui_focus = n;
        tuip_select(n, row, 1);
        if (!right && n->multi) {
            tuip_mark_toggle(n, row);
        }
        tuip_fire_copy(right ? n->on_context : n->on_activated);
        return 1;
    }
    if (tui_is(n, "tabs")) {
        if (row >= n->nkids) {
            return TUI_ERR("that has no such tab");
        }
        if (right) {
            tuip_fire_tab(n->on_context, row);
        } else if (n->index != row) {
            n->index = row;
            tui_dirty = 1;
            tuip_fire_tab(n->on_changed, row);
        }
        return 1;
    }
    if (tui_is(n, "item")) {
        return TUI_ERR("`%s` is an `item`, which has nothing to click", n->name ? n->name : "item");
    }
    return TUI_ERR("`%s` is not a table, a tree or a `tabs`, so it has no row or tab to click",
                   n->name ? n->name : n->word);
}
