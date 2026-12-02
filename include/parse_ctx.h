#ifndef GBASIC_PARSE_CTX_H
#define GBASIC_PARSE_CTX_H

#include "ast.h"
#include "lexer.h"
#include "diagnostics.h"

/* Per-parse state for the reentrant Bison parser (PLAN.md Phase 2).
 *
 * Everything the grammar and its lexer glue mutate lives here. It is stack-
 * allocated per parse (see parse_source_reentrant / parse_source in parser.y)
 * and threaded through yyparse/yylex/yyerror via Bison's %param, so concurrent
 * parses in one process share nothing. This replaces the four former file-scope
 * parser globals (active_lexer, lexer_error_reported, active_parse_path,
 * parsed_program) plus a per-parse diagnostics sink.
 *
 * This header is included from BOTH the parser's %code requires block (so the
 * generated header's yyparse(gb_parse_ctx*) prototype sees the type) and the
 * prologue (so the parser's helper functions see it). The include guard makes
 * the eventual re-include via parser.tab.h harmless. */
typedef struct {
    Lexer          *active_lexer;          /* current lexer (borrowed) */
    int             lexer_error_reported;  /* a lexer error already reported; suppress the
                                              redundant syntax error Bison would raise next */
    const char     *active_parse_path;     /* path for diagnostic locations (borrowed, may be NULL) */
    AstStmtList     parsed_program;        /* parse result, filled by the top rule */
    gb_diagnostics *diags;                 /* diagnostic sink; NULL => immediate stderr (legacy) */

    /* Location of the most recently lexed token, mirroring exactly what yylex
     * writes to *llocp. The former global yyerror read the offending token's
     * location from the global yylloc; recording it here lets action-level error
     * reporting reproduce that identical location without a global. */
    int la_line;
    int la_column;
    int la_end_line;
    int la_end_column;

    /* THE LAST TWO TOKENS, so a syntax error can say WHICH WORD was the
     * problem (DOGFOOD 43). `on = 0` reported `unexpected OP_EQ, expecting
     * IDENT or ERROR_VALUE` -- the position was right and the message was
     * about the `=`, the one token on that line that is NOT the problem, while
     * nothing said `on` is reserved. Bison knows the token; naming it is a
     * message, not an analysis.
     *
     * Two tokens rather than one, because the reserved word is the UNEXPECTED
     * token in a parameter list (`function f(a, each)`) and the one BEFORE it
     * in an assignment (`on = 0`). Spelled as the AUTHOR typed it, not as the
     * grammar names it -- a reader should not have to know that `EACH` is the
     * spelling of their own word. */
    TokenType       tok_type;              /* most recent token */
    TokenType       tok_prev_type;
    char            tok_word[40];          /* its source spelling, "" if not word-shaped */
    char            tok_prev_word[40];
    const char     *tok_after;             /* source just past the token (borrowed) */
    const char     *tok_start;             /* the token's first byte, at (la_line, la_column) */
    const char     *tok_prev_start;        /* the token before's first byte and */
    const char     *tok_prev_after;        /* just past it */

    /* A MACHINE-APPLICABLE FIX OFFERED FOR THE NEXT SYNTAX ERROR (2026-11-26):
     * replace the bytes in `span` with `text`. Set by an advice function that
     * knows the rewrite for certain, taken by report_syntax_error onto the
     * diagnostic it reports (gb_diag.fix_text), and cleared there. */
    struct {
        int     set;
        gb_span span;
        char    text[256];
    } fix;

    /* A declarative block whose head word is not `server`, remembered rather
     * than refused (DOGFOOD 31). The frontend's load-time pass already
     * reports this and reports it BETTER -- it is a checker, so it can name
     * several problems in one file, where the parser stops at the first. But
     * it only ever sees blocks that PARSED, and `sub greet()` followed by
     * `print "hi"` does not parse.
     *
     * So the head is noted here and the parse CARRIES ON. If the body parses,
     * the note is dropped at the reduction and the load-time pass does its
     * job unchanged. If the body fails, this is what gets reported, at the
     * head's own position, instead of a complaint about a line two below the
     * mistake. The parser speaks only when it is about to fail anyway. */
    char            bad_block_word[40];
    int             bad_block_line;
    int             bad_block_column;

    /* HOW DEEP INSIDE A `window` DECLARATION THE PARSER IS, which is what makes
     * `type: {USD}` a declaration-only form rather than a new value kind
     * (docs/qt_gui_design.md §5.2, decided 2026-10-17).
     *
     * A bare modifier naming a type is a MODIFIER_VALUE token from the lexer,
     * admitted as a primary expression at zero grammar conflicts -- but it is
     * refused unless it appears inside a declaration, so `m = {USD}` is still
     * a located PARSE error rather than something that fails later at run time.
     * The alternative was a 28th value kind, with answers owed for rendering,
     * `encode` and comparison; this costs one counter.
     *
     * A DEPTH RATHER THAN A FLAG, because a window's items nest. */
    int             window_depth;
    /* a container word written with empty parentheses, `column()`: read as a
       part, so its `end column` closes the window early and the error lands
       lines later; report_syntax_error names this instead */
    char            empty_container[24];
    int             empty_container_line;
    int             empty_container_parens, empty_container_parens_end; /* columns of `(` and past `)` */
    /* and the other way about, a PART written with a name and no
       parentheses, `memo draft`: read as the head of a named container, so
       the `end` lines after it close the wrong blocks and the error lands
       lines later (2026-12-02, writing a cookbook recipe: on `function`,
       nineteen lines on) */
    char            leaf_container[24];
    char            leaf_container_name[40];
    int             leaf_container_line, leaf_container_after; /* the column past the name */
    /* A STRING HOLDING `\"` (scifi-writer's findings, 2026-11-28): `"\"`
       written for a backslash, from C or Python, escapes its own closing
       quote, so the string runs on and the error comes after it, lines later
       when the string spans them. Where the last such string began; cleared
       by the first token of the next line */
    int             escaped_quote_line, escaped_quote_column;
    const char     *escaped_quote_after;   /* just past that string's last quote */

    /* A BARE `stretch` OR `separator` IN A WINDOW (DOGFOOD 2026-11-19): read
     * as the head of a bare container, it was reported lines later at the
     * wrong word. The grammar cannot take it (one token of lookahead cannot
     * tell `stretch NEWLINE` from `row NEWLINE ... end row`), so yylex follows
     * the word with the `(` and `)` it was written without: this counts the
     * two still to give. */
    int             synth_parens;

    /* INSIDE A SHAPE'S BODY and how many of its methods deep (2026-11-26), so
     * a line that is neither a field nor a method is told what a shape
     * holds, rather than bison's sentence about the word it tripped on. */
    int             shape_open;
    int             shape_fn_depth;

    /* A LOCK NAMING A SHAPE (docs/shapes_design.md §5): a lock's name that is
     * not a data type may name a shape declared anywhere in the file, even
     * below it (shapes are hoisted), so each is kept here and checked once the
     * parse is done against the shapes it declared (or, at the prompt, those
     * already declared: gb_parse_shape_known). Owned by the ctx. */
    struct gb_shape_ref {
        char *name;
        int   line, column, end_line, end_column;
        /* a variable's lock in a body (an assignment or a `for each`), which
           may name a variable of that body holding a shape (§6.4); `slot` is
           the AST's lock, marked by_value when it does */
        int   in_body;
        AstTypeLock *slot;
    }              *shape_refs;
    size_t          shape_ref_count;
    char          **shape_decls;
    size_t          shape_decl_count;
    /* every name a body binds (a parameter, an assignment's variable, a loop's)
       with its line, and each function's or program's lines, so a lock is
       matched with the names of the body it is written in */
    struct gb_bound_name {
        char *name;
        int   line;
    }              *bound_names;
    size_t          bound_name_count;
    struct gb_body_span {
        int first, last;
    }              *body_spans;
    size_t          body_span_count;
} gb_parse_ctx;

#endif
