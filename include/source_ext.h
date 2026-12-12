#ifndef GBASIC_SOURCE_EXT_H
#define GBASIC_SOURCE_EXT_H

#include <stddef.h>
#include <string.h>

/* WHAT A gBASIC SOURCE FILE IS CALLED, in the order the loader prefers.
 *
 * `.gbas` IS THE DEFAULT since 2026-12-12 (Matthew's ruling). `.bas` is read
 * for good: it is what 1,915 files in this tree are called, what the books
 * teach, and what every gBASIC program written before that day is named. `.gb`
 * -- the first alternative, from the language's early days -- still RUNS as a
 * program and is still highlighted.
 *
 * WHY A NEW ONE. `.bas` is shared by VB/VBA, QB64 and FreeBASIC, so a file
 * manager, an editor and a web search all guess wrong about it; the VS Code
 * extension had already stopped claiming it globally for exactly that reason
 * (editors/vscode/gbasic/README.md, "The .bas ambiguity"). `.gb` was not made
 * the default because it is the Game Boy ROM extension, and `.gbs`/`.gbc` are
 * Game Boy Sound and Game Boy Color; `.gbas` reads as what it is and collides
 * with nothing.
 *
 * THE THREE ARE NOT INTERCHANGEABLE IN ONE RESPECT. A LIBRARY is found by its
 * name plus an extension in THIS list, so `load util` reads `util.gbas` and
 * then `util.bas`. A `util.gb` is reached only by a path the author writes
 * (`load util from "util.gb"`), which is how it has always been -- `.gb` was
 * never a library name, because library_filename only ever built `NAME.bas`.
 *
 * ORDER IS PREFERENCE, NOT readdir's. Where both `util.gbas` and `util.bas`
 * sit in one directory the first in this list wins and warning 2103 names the
 * other, which is the rule a local library beside the loading file already
 * follows against the stdlib's copy. The search makes one pass per extension
 * so that the winner is this list's choice and not the filesystem's order.
 *
 * ONE PLACE. Four files asked this question with a hand-written `strcmp(path +
 * len - 4, ".bas")`: src/eval.c (twice), src/main.c (four times) and
 * src/docindex.c. A second extension means a list, and a list in five places
 * is a list that rots. */

#define GB_SOURCE_EXT_DEFAULT ".gbas"

static const char *const gb_source_exts[] = { ".gbas", ".bas", NULL };

/* The extension `path` ends in, or NULL. The comparison is the one it replaced:
 * a name that is nothing BUT the extension counts, as `len >= 4` did. */
static inline const char *gb_source_ext_of(const char *path) {
    size_t len = strlen(path);
    for (size_t i = 0; gb_source_exts[i]; i++) {
        size_t n = strlen(gb_source_exts[i]);
        if (len >= n && strcmp(path + len - n, gb_source_exts[i]) == 0) {
            return gb_source_exts[i];
        }
    }
    return NULL;
}

#endif
