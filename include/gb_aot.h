#ifndef GB_AOT_H
#define GB_AOT_H

/* AHEAD-OF-TIME COMPILING (docs/aot_design.md): `gbasic --build FILE -o OUT`
 * writes an executable holding the program's text, every library it loads,
 * and each body compiled to machine code at build time. The executable parses
 * its text as gbasic would, then each body's first call takes its compiled
 * code instead of compiling it: LLVM is not in it.
 *
 * Compiled code points at the interpreter's nodes. Their addresses are not
 * known until the executable has parsed, so each body reads them from a
 * table of its own, filled on its first call from the refs below: a node by
 * (segment, ordinal, offset) in the node registry (include/ast.h), a body's
 * held names, or a counter of the runtime's. */

#include <stddef.h>
#include <stdint.h>

#include "ast.h"
#include "gb_jit.h"

#include "gb_aot_image.h"

/* A BUILT PROGRAM'S EVERY ARGUMENT IS THE PROGRAM'S (Matthew, 2026-12-05),
 * so the runtime's own re-launches -- an actor, a G-SQL owner -- are told
 * apart by argv[0], which the program never sees: this name, given by the
 * launcher, with `--actor ...` or `--gsql-owner ...` after it as gbasic
 * takes them. */
#define GB_AOT_INTERNAL_ARGV0 "gbasic-internal"

/* nonzero while a built program runs */
int gb_aot_active(void);
/* the compiled entry for a list, or NULL to interpret it; kept in *slot */
uintptr_t gb_aot_entry(AstStmt *fn, AstStmtList *list, void **slot);
/* the text of a source file the build read, or NULL */
char *gb_aot_source(const char *path);
/* a library's data file the build carried (a file under X/ beside a loaded
 * X.bas), its bytes and length, or NULL */
char *gb_aot_data(const char *path, long *size);
/* the directory the build ran in, against which a built program's relative
 * paths are its build's */
const char *gb_aot_build_dir(void);
/* src/eval.c: `path` absolute against `base` (NULL: the working directory),
 * normalized lexically; malloc'd */
char *gb_path_normal_absolute(const char *base, const char *path);
/* the path the build found `load NAME` at from a file in `base`, or NULL */
const char *gb_aot_resolved(const char *base, const char *name);

/* src/jit.c, at build time: each unit's body compiled into one object file */
typedef struct {
    const char *name;
    AstStmt *fn;              /* a function, or NULL for a list compiled whole */
    AstStmtList *list;
    int top;
    /* filled by gb_aot_compile */
    char symbol[48];
    int failed;
    GbAotRef *refs;
    size_t ref_count;
    size_t held;
    unsigned seg, ord;        /* where the list is, unless top */
    size_t off;
    int located;
} GbAotUnit;
/* NULL when this gbasic can build, else the sentence saying why not and how to
 * get a gbasic that can */
const char *gb_aot_unavailable(void);
/* NULL when written, else why not */
const char *gb_aot_compile(GbAotUnit *units, size_t count, const char *object_path);

#endif
