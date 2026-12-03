#ifndef GBASIC_H
#define GBASIC_H

#include "ast.h"
#include "diagnostics.h"

/* THE EMBEDDING API IS EXPERIMENTAL in 1.0 (docs/compatibility_1_0.md §6
 * question 4, ruled 2026-12-02): it may change in a 1.x release. Nothing
 * embeds gBASIC yet -- Studio and the other consumers run the `gbasic`
 * binary, whose command line and `--kernel` protocol ARE promised -- so the
 * first real embedder shapes it, and it is promised from the release that
 * settles it. tests/run_frontend.sh holds what it does today.
 *
 * Parse `source` (a NUL-terminated buffer) into an AST. `path` is used only for
 * diagnostic locations and may be NULL. Structured diagnostics are appended to
 * `diags`. Returns 0 on a clean parse, non-zero if any error diagnostics were
 * produced. */
int gb_parse(const char *source, const char *path,
             AstStmtList *out_program, gb_diagnostics *diags);

/* As gb_parse, for a buffer that is an EXCERPT of something larger: `first_line`
 * is the line number its first character really has, and every position in the
 * resulting AST and in `diags` is numbered from there. gb_parse is this with 1.
 *
 * It exists because a host that WRAPS the author's text -- the prompt runs a
 * question as `print (\n<text>\n)` -- otherwise reports every diagnostic
 * against a line the author never typed, and no wrapper can avoid it: a shorter
 * opener on the same line fixes the line and breaks the column instead. The
 * offsets are stamped onto AST nodes as they are built and both parse-time and
 * run-time diagnostics read them from there, so this is the only place the
 * question can be answered once. */
int gb_parse_at(const char *source, const char *path, int first_line,
                AstStmtList *out_program, gb_diagnostics *diags);

#endif
