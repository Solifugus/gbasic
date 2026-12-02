/* A Bison parser, made by GNU Bison 3.8.2.  */

/* Bison implementation for Yacc-like parsers in C

   Copyright (C) 1984, 1989-1990, 2000-2015, 2018-2021 Free Software Foundation,
   Inc.

   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <https://www.gnu.org/licenses/>.  */

/* As a special exception, you may create a larger work that contains
   part or all of the Bison parser skeleton and distribute that work
   under terms of your choice, so long as that work isn't itself a
   parser generator using the skeleton or a modified version thereof
   as a parser skeleton.  Alternatively, if you modify or redistribute
   the parser skeleton itself, you may (at your option) remove this
   special exception, which will cause the skeleton and the resulting
   Bison output files to be licensed under the GNU General Public
   License without this special exception.

   This special exception was added by the Free Software Foundation in
   version 2.2 of Bison.  */

/* C LALR(1) parser skeleton written by Richard Stallman, by
   simplifying the original so-called "semantic" parser.  */

/* DO NOT RELY ON FEATURES THAT ARE NOT DOCUMENTED in the manual,
   especially those whose name start with YY_ or yy_.  They are
   private implementation details that can be changed or removed.  */

/* All symbols defined below should begin with yy or YY, to avoid
   infringing on user name space.  This should be done even for local
   variables, as they might otherwise be expanded by user macros.
   There are some unavoidable exceptions within include files to
   define necessary library symbols; they are noted "INFRINGES ON
   USER NAME SPACE" below.  */

/* Identify Bison output, and Bison version.  */
#define YYBISON 30802

/* Bison version string.  */
#define YYBISON_VERSION "3.8.2"

/* Skeleton name.  */
#define YYSKELETON_NAME "yacc.c"

/* Pure parsers.  */
#define YYPURE 2

/* Push parsers.  */
#define YYPUSH 0

/* Pull parsers.  */
#define YYPULL 1




/* First part of user prologue.  */
#line 1 "src/parser.y"

#include <math.h>
#include "ast.h"
#include "gb_decimal.h"
#include "builtins.h"
#include "diagnostics.h"
#include "lexer.h"
#include "parse_ctx.h"
#include "window_check.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

/* A keyword used as a FIELD NAME arrives as its own token, carrying no text,
 * so the spelling is supplied here. Local rather than reusing eval.c's
 * copy_string: the parser is a separate translation unit and strdup is not in
 * strict C11. */
static char *kw_name(const char *s) {
    size_t n = strlen(s) + 1;
    char *out = malloc(n);
    if (!out) abort();
    memcpy(out, s, n);
    return out;
}

/* Report a diagnostic with an explicit span. Routes through gb_report_to, which
 * pushes to the per-parse sink (ctx->diags) or, when that is NULL, prints in the
 * legacy stderr format. */
static void report_diag(gb_parse_ctx *ctx, gb_diag_code code, int line, int column,
                        int end_line, int end_column, const char *message) {
    gb_span span = { line, column, end_line, end_column };
    gb_report_to(ctx->diags, code, 0, ctx->active_parse_path, span, message);
}


/* PLAT-WARN: `on warning ...` and `warning <expr>` carry NO reserved word --
 * the channel is an ordinary IDENT recognized by POSITION (the technique the
 * server block proved) and validated here. A word that is not "warning" is
 * named in the diagnostic rather than producing a bare syntax error, because
 * `on wanring stop` should say so. */
static void report_syntax_error(gb_parse_ctx *ctx, int line, int column,
                                int end_line, int end_column, const char *message);

/* PLAT-NEXT: `next NAME` must name the loop it closes.
 *
 * Classic BASIC let `next x` close an inner `y` loop by implicitly closing
 * both, so a one-letter typo silently restructured the program. Refused here:
 * either name this loop, or write `next` with no name at all. Consumes the
 * closer's name either way. */
static int for_end_matches(gb_parse_ctx *ctx, const char *loop_variable,
                           char *closer, int line, int column) {
    int ok;
    if (!closer) {
        return 1;
    }
    ok = loop_variable && strcmp(loop_variable, closer) == 0;
    if (!ok) {
        char message[256];
        snprintf(message, sizeof(message),
                 "next %s does not close this loop: it iterates %s "
                 "(write `next %s`, `next`, or `end for`)",
                 closer, loop_variable ? loop_variable : "another variable",
                 loop_variable ? loop_variable : "");
        report_syntax_error(ctx, line, column, line, column, message);
        return 0;       /* the closer is the refusing rule's, freed by GB_REFUSE */
    }
    free(closer);
    return ok;
}

/* `for each item, item in list` -- the element and the index cannot share a
 * name. Neither binding is wrong on its own, so nothing would raise: the index
 * is assigned second and would simply overwrite the element, giving a loop
 * whose variable is a number and whose body reads nonsense from it. Refused at
 * parse time, where the typo is visible. */
static int for_each_index_distinct(gb_parse_ctx *ctx, const char *value_name,
                                   const char *index_name, int line, int column) {
    if (!value_name || !index_name || strcmp(value_name, index_name) != 0) {
        return 1;
    }
    char message[192];
    snprintf(message, sizeof(message),
             "`for each %s, %s` names the element and the index the same thing; "
             "the index would overwrite the element",
             value_name, index_name);
    report_syntax_error(ctx, line, column, line, column, message);
    return 0;
}

/* THE HEAD IS CHECKED WHERE IT IS WRITTEN (DOGFOOD 31).
 *
 * The server block is `IDENT IDENT ( ... )` with ZERO reserved words, which is
 * the right design -- `server = webserver.listen(...)` appears in
 * stdlib/web.bas and thirty-odd fixtures, so reserving the word would have
 * broken all of it -- and it has one consequence nobody had paid for: ANY two
 * identifiers followed by `()` open a server block. `sub greet()` does.
 * `def greet()`, `procedure greet()` and `foo bar()` do too; measured, all
 * four behave identically.
 *
 * The parser then demanded a body and an `end`, swallowing following lines
 * while it looked, and reported wherever that search failed -- one or more
 * lines BELOW the mistake. At the prompt the head alone reads as "unexpected
 * end of file", which the continuation logic takes for an unfinished
 * statement, so it waits and eats whatever is typed next.
 *
 * A MID-RULE ACTION, so this runs the moment the parser has committed to the
 * production and before a single body line is read. The alternative -- naming
 * the cause from the failure site -- means guessing from bison's expected set,
 * and a diagnostic that guesses is what this whole cluster was about.
 *
 * `sub` IS NOT RESERVED AND MUST NOT BE: it is a variable in `forensics`,
 * `ari` and `mdna`. The fix is a message, not a keyword. */
static void server_head_note(gb_parse_ctx *ctx, const char *name,
                             int line, int column) {
    ctx->bad_block_word[0] = '\0';
    if (!name || strcmp(name, "server") == 0) {
        return;
    }
    if (strlen(name) < sizeof(ctx->bad_block_word)) {
        snprintf(ctx->bad_block_word, sizeof(ctx->bad_block_word), "%s", name);
        ctx->bad_block_line = line;
        ctx->bad_block_column = column;
    }
}


static int warn_channel_ok(gb_parse_ctx *ctx, const char *word,
                           int line, int column) {
    if (word && strcmp(word, "warning") == 0) {
        return 1;
    }
    char message[192];
    snprintf(message, sizeof(message),
             "unknown diagnostic channel '%s'; `on` takes `error` or `warning`",
             word ? word : "");
    report_diag(ctx, GB_DIAG_PARSE_ERROR, line, column, line, column, message);
    return 0;
}

static int warn_mode_word(gb_parse_ctx *ctx, const char *word,
                          int line, int column) {
    if (word && strcmp(word, "ignore") == 0) {
        return WARN_MODE_IGNORE;
    }
    char message[192];
    snprintf(message, sizeof(message),
             "unknown warning mode '%s'; expected print, ignore, stop, or goto next",
             word ? word : "");
    report_diag(ctx, GB_DIAG_PARSE_ERROR, line, column, line, column, message);
    return -1;
}

/* Same, computing the end position by walking `len` bytes of the lexeme exactly
 * as the lexer's advance() does (byte-based columns, '\n' resets to column 1). */
/* A WARNING-severity diagnostic, which the sink has been able to carry since it
 * was written (gb_severity has ERROR/WARNING/NOTE, gb_severity_str renders all
 * three, and the JSON writer emits the field) and which NOTHING had ever
 * emitted. It does not set *ok, so the parse continues and the program runs.
 *
 * WHAT THIS CANNOT DO, stated because the limitation is real: `on warning stop`
 * does NOT escalate it. That channel is dynamically scoped over CALL FRAMES and
 * this fires while the file is being parsed, before any statement has run, so
 * there are no frames to consult. A project that wants unknown escapes to be
 * fatal has no switch for that today. Filed rather than papered over. */
static void report_diag_warning(gb_parse_ctx *ctx, gb_diag_code code, int line, int column,
                                int end_line, int end_column, const char *message) {
    gb_span span = { line, column, end_line, end_column };
    gb_diagnostics_add(ctx->diags, GB_SEVERITY_WARNING, code, 0,
                       ctx->active_parse_path, span, message);
}

static void report_diag_warning_lexeme(gb_parse_ctx *ctx, gb_diag_code code, int line, int column,
                                       const char *text, int len, const char *message) {
    int end_line = line;
    int end_column = column;
    for (int i = 0; i < len; i++) {
        if (text[i] == '\n') { end_line++; end_column = 1; } else { end_column++; }
    }
    report_diag_warning(ctx, code, line, column, end_line, end_column, message);
}

static void report_diag_lexeme(gb_parse_ctx *ctx, gb_diag_code code, int line, int column,
                               const char *text, int len, const char *message) {
    int end_line = line;
    int end_column = column;
    for (int i = 0; i < len; i++) {
        if (text[i] == '\n') {
            end_line++;
            end_column = 1;
        } else {
            end_column++;
        }
    }
    report_diag(ctx, code, line, column, end_line, end_column, message);
}

static char *copy_text(const char *start, int length) {
    char *text = malloc((size_t)length + 1);
    if (!text) {
        abort();
    }
    memcpy(text, start, (size_t)length);
    text[length] = '\0';
    return text;
}

static int hex_digit_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

/* Encode a Unicode scalar value as UTF-8 into out (up to 4 bytes); returns the
 * byte count. Caller guarantees a valid scalar (0..0x10FFFF, no surrogate). */
static int utf8_encode_literal(unsigned cp, char out[4]) {
    if (cp <= 0x7fu) {
        out[0] = (char)cp;
        return 1;
    } else if (cp <= 0x7ffu) {
        out[0] = (char)(0xc0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3fu));
        return 2;
    } else if (cp <= 0xffffu) {
        out[0] = (char)(0xe0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3fu));
        out[2] = (char)(0x80u | (cp & 0x3fu));
        return 3;
    }
    out[0] = (char)(0xf0u | (cp >> 18));
    out[1] = (char)(0x80u | ((cp >> 12) & 0x3fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3fu));
    out[3] = (char)(0x80u | (cp & 0x3fu));
    return 4;
}

static char *copy_string_literal(gb_parse_ctx *ctx, const char *start, int length, int line, int column, int *ok) {
    *ok = 1;
    if (length < 2) {
        return copy_text("", 0);
    }

    char *text = malloc((size_t)length - 1);
    if (!text) {
        abort();
    }
    int out = 0;
    for (int i = 1; i < length - 1; i++) {
        if (start[i] == '\\') {
            if (i + 1 >= length - 1) {
                report_diag_lexeme(ctx, GB_DIAG_STRING_LITERAL, line, column, start, length, "unterminated escape sequence");
                *ok = 0;
                free(text);
                return NULL;
            }
            i++;
            if (start[i] == 'n') {
                text[out++] = '\n';
            } else if (start[i] == 't') {
                text[out++] = '\t';
            } else if (start[i] == 'r') {
                /* CRLF is the line ending of most files a business receives,
                 * so `"\r\n"` is written often enough to need no chr(13)
                 * (gbasic-books volume 3, gap G5). It used to be an unknown
                 * escape: the two characters, and a warning. */
                text[out++] = '\r';
            } else if (start[i] == 'f') {
                /* A form feed is how a print-image report marks a page, and
                 * reading those reports is ARI's whole job (gap G29). */
                text[out++] = '\f';
            } else if (start[i] == '"' || start[i] == '\\') {
                text[out++] = start[i];
            } else if (start[i] == 'u') {
                /* \u{HHHH}: decode a Unicode scalar to UTF-8. The lexer already
                 * guaranteed the { hexdigits } shape, so just read it. */
                i++; /* the '{' */
                unsigned cp = 0;
                int digits = 0;
                i++; /* first hex digit */
                while (i < length - 1 && start[i] != '}') {
                    cp = cp * 16u + (unsigned)hex_digit_value(start[i]);
                    digits++;
                    i++;
                }
                /* i now points at '}', which the for-loop's i++ will consume. */
                if (digits > 6 || cp > 0x10FFFFu) {
                    report_diag_lexeme(ctx, GB_DIAG_STRING_LITERAL, line, column, start, length,
                                       "invalid unicode escape: codepoint must be between 0 and 0x10FFFF");
                    *ok = 0;
                    free(text);
                    return NULL;
                }
                if (cp >= 0xD800u && cp <= 0xDFFFu) {
                    report_diag_lexeme(ctx, GB_DIAG_STRING_LITERAL, line, column, start, length,
                                       "invalid unicode escape: surrogate codepoints (0xD800..0xDFFF) are not valid");
                    *ok = 0;
                    free(text);
                    return NULL;
                }
                if (cp == 0) {
                    report_diag_lexeme(ctx, GB_DIAG_STRING_LITERAL, line, column, start, length,
                                       "invalid unicode escape: \\u{0} is not allowed in a literal; use chr(0)");
                    *ok = 0;
                    free(text);
                    return NULL;
                }
                char utf8[4];
                int n = utf8_encode_literal(cp, utf8);
                for (int b = 0; b < n; b++) {
                    text[out++] = utf8[b];
                }
            } else {
                /* AN UNKNOWN ESCAPE KEEPS BOTH CHARACTERS AND WARNS (2026-09-30).
                 *
                 * It used to fail the parse, which made every regex in
                 * docs/text_design.md untypable -- `"\\$([0-9,]+)"` died on the
                 * `\\$` before the regex engine saw it, while the same document
                 * correctly states the regex dialect accepts `\\d`. Two true
                 * statements about different layers, and nothing said so.
                 *
                 * KEEPING BOTH CHARACTERS is what makes those patterns work:
                 * `\\d` in the source becomes the two bytes the regex engine
                 * wants. Passing them through SILENTLY was the other option and
                 * was rejected -- an unknown escape is also a good typo
                 * detector, so it is reported and the author decides.
                 *
                 * The pass-through never grows the buffer: two characters in,
                 * two out, where every other escape shrinks. */
                char message[96];
                snprintf(message, sizeof(message),
                         "unknown escape \\%c kept as the two characters; write \\\\%c to say so",
                         start[i], start[i]);
                report_diag_warning_lexeme(ctx, GB_DIAG_STRING_LITERAL, line, column,
                                           start, length, message);
                text[out++] = '\\';
                text[out++] = start[i];
            }
        } else {
            text[out++] = start[i];
        }
    }
    text[out] = '\0';
    return text;
}

static char *copy_const(const char *text) {
    return copy_text(text, (int)strlen(text));
}

static char *join_watch_path(char *left, char *right) {
    size_t left_len = strlen(left);
    size_t right_len = strlen(right);
    char *text = malloc(left_len + 1 + right_len + 1);
    if (!text) {
        abort();
    }
    memcpy(text, left, left_len);
    text[left_len] = '.';
    memcpy(text + left_len + 1, right, right_len + 1);
    free(left);
    free(right);
    return text;
}

static void split_qualified_ident(char *text, char **library, char **name) {
    char *dot = strchr(text, '.');
    if (!dot) {
        *library = text;
        *name = copy_const("");
        return;
    }
    *dot = '\0';
    *library = text;
    *name = copy_const(dot + 1);
}

static int is_modifier_target_expr(AstExpr *expr) {
    if (!expr) {
        return 0;
    }
    if (expr->kind == AST_EXPR_IDENT) {
        return 1;
    }
    if (expr->kind == AST_EXPR_FIELD) {
        return is_modifier_target_expr(expr->as.field.object);
    }
    if (expr->kind == AST_EXPR_INDEX) {
        return is_modifier_target_expr(expr->as.index.array);
    }
    return 0;
}

static AstExpr *expr_at(AstExpr *expr, int line, int column) {
    return ast_expr_position(expr, line, column);
}

static char *join_words(char *left, char *right) {
    size_t left_len = strlen(left);
    size_t right_len = strlen(right);
    char *joined = malloc(left_len + right_len + 2);
    if (!joined) {
        abort();
    }
    memcpy(joined, left, left_len);
    joined[left_len] = ' ';
    memcpy(joined + left_len + 1, right, right_len + 1);
    free(left);
    free(right);
    return joined;
}

/* The next `;` that SEPARATES STAGES, i.e. one not inside a string literal, or
 * NULL if there is none.
 *
 * DELIBERATELY A SECOND COPY of the same walk `modifier_args_next_comma` does
 * in src/eval.c, on the same terms the file already states for
 * `eval_modifier_arg_text` mirroring `copy_string_literal`: the eval-side
 * scanner cannot be reached from here. Held in step BY TEST rather than by
 * hope -- a clause carrying a `;` inside an argument (`{join "; "; trimmed}`)
 * drives both, and a change to one that is not made to the other fails. */
static const char *modifier_next_stage(const char *text) {
    int in_string = 0;
    int escape = 0;
    for (const char *p = text; *p; p++) {
        if (escape) {
            escape = 0;
            continue;
        }
        if (*p == '\\' && in_string) {
            escape = 1;
            continue;
        }
        if (*p == '"') {
            in_string = !in_string;
            continue;
        }
        if (*p == ';' && !in_string) {
            return p;
        }
    }
    return NULL;
}

static AstModifierUse parse_modifier_use_one(char *text);

/* A clause is a CHAIN OF STAGES separated by a top-level `;`, applied left to
 * right. The comma could not be used: it is already the ARGUMENT separator
 * (`{between "a", "b"}`), and arity cannot disambiguate the two because
 * optional arguments exist -- measured, see §9 of
 * docs/brace_modifier_design.md. `;` is unclaimed in gBASIC: it is not a token
 * at all, so `x = 1; y = 2` is a LEXER error, and nothing in the language
 * competes for it.
 *
 * SPLIT HERE RATHER THAN AT APPLY TIME because each stage may carry its own
 * library qualifier (`{housestyle.shout; trimmed}`), and the qualifier split
 * below would otherwise take the first `.` in the whole phrase. */
static AstModifierUse parse_modifier_use(char *text) {
    const char *sep = modifier_next_stage(text);
    if (!sep) {
        return parse_modifier_use_one(text);
    }

    /* EACH STAGE IS TRIMMED. `{trimmed; caseless}` is how anybody writes it, and
     * the space after the `;` would otherwise ride along in the name: declared
     * modifiers survive that (`modifier_phrase_matches` skips leading space)
     * but the BUILT-IN lenses are compared exactly, so the first run of this
     * reported `compare modifier not found:  caseless` -- with the space
     * visible in the message, naming a modifier that exists. */
    const char *head_start = text;
    while (*head_start == ' ' || *head_start == '\t') {
        head_start++;
    }
    const char *head_end = sep;
    while (head_end > head_start &&
           (head_end[-1] == ' ' || head_end[-1] == '\t')) {
        head_end--;
    }
    size_t head_len = (size_t)(head_end - head_start);
    char *head = malloc(head_len + 1);
    if (!head) {
        abort();
    }
    memcpy(head, head_start, head_len);
    head[head_len] = '\0';

    const char *tail_start = sep + 1;
    while (*tail_start == ' ' || *tail_start == '\t') {
        tail_start++;
    }
    char *tail = copy_const(tail_start);
    free(text);

    AstModifierUse first = parse_modifier_use_one(head);
    AstModifierUse rest = parse_modifier_use(tail);
    AstModifierUse *stage = malloc(sizeof(AstModifierUse));
    if (!stage) {
        abort();
    }
    *stage = rest;
    first.next = stage;
    return first;
}

static AstModifierUse parse_modifier_use_one(char *text) {
    AstModifierUse modifier = ast_modifier_use(text, ast_expr_list_empty());
    char *dot = strchr(modifier.name, '.');
    if (!dot) {
        return modifier;
    }

    char *start = modifier.name;
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    char *library_end = dot;
    while (library_end > start && (library_end[-1] == ' ' || library_end[-1] == '\t')) {
        library_end--;
    }
    char *name_start = dot + 1;
    while (*name_start == ' ' || *name_start == '\t') {
        name_start++;
    }
    if (library_end == start || *name_start == '\0') {
        return modifier;
    }

    size_t library_len = (size_t)(library_end - start);
    char *library = malloc(library_len + 1);
    if (!library) {
        abort();
    }
    memcpy(library, start, library_len);
    library[library_len] = '\0';

    char *name = copy_const(name_start);
    free(modifier.name);
    modifier.library = library;
    modifier.name = name;
    return modifier;
}

/* The message NAMES the units that exist, because the commonest cause is a
 * unit this language does not have (`fortnight`, `ms`) and the second
 * commonest is a plural nobody is sure about. It also names the one shape a
 * reader is most likely to have meant instead: before 2026-09-23 `1e20` came
 * down this path as the number 1 beside the "unit" e20. */
/* An OPERATOR WORD is not a duration unit, and the reader who wrote one was not
 * writing a duration at all. `7 mod 3` is the case that matters: MOD is an infix
 * operator in QBasic, so it is what a reader of the Core Language book types
 * first, and answering it with "the units are year, month, week..." names seven
 * things none of which is the problem. The reference already knows this trap --
 * "`7 mod 2` is duration syntax, not modulo -- `mod` is a call" -- so the page
 * was right and only the binary was unhelpful.
 *
 * Each entry names a call that EXISTS, measured 2026-09-30: mod(-7,3) is 2,
 * bxor(6,3) is 5, floor(7/2) is 3. `shl`/`shr` are deliberately ABSENT: gBASIC
 * has no shift builtin, so there is nothing to name, and a hint pointing at
 * something that does not exist is the web.configure mistake. They keep the
 * duration message, which is at least true.
 *
 * This cannot fire wrongly: every word here is one no duration unit spells. */
static const char *operator_word_remedy(const char *unit) {
    if (strcmp(unit, "mod") == 0) return "the remainder is mod(a, b)";
    if (strcmp(unit, "xor") == 0) return "bitwise XOR is bxor(a, b)";
    if (strcmp(unit, "div") == 0) return "integer division is floor(a / b)";
    return NULL;
}

static void duration_unit_error(gb_parse_ctx *ctx, char *unit,
                                int line, int column, int end_line, int end_column) {
    char message[256];
    char lowered[32];
    size_t i = 0;
    for (; unit[i] && i + 1 < sizeof(lowered); i++) {
        lowered[i] = (char)tolower((unsigned char)unit[i]);
    }
    lowered[i] = '\0';

    const char *remedy = operator_word_remedy(lowered);
    if (remedy != NULL) {
        /* Named in the spelling the AUTHOR typed -- `7 MOD 3` is how it is
         * written in the language they are coming from, and nobody should have to
         * discover that the diagnostic lower-cased their word. Same rule the
         * reserved-word diagnostics follow. */
        snprintf(message, sizeof(message),
                 "'%s' is not an operator in gBASIC; %s", unit, remedy);
    } else {
        snprintf(message, sizeof(message),
                 "unknown duration unit '%s' -- the units are year, month, week, day, "
                 "hour, minute and second, singular or plural", unit);
    }
    free(unit);
    report_syntax_error(ctx, line, column, end_line, end_column, message);
}

static int unit_is(const char *text, const char *unit) {
    return strcmp(text, unit) == 0;
}

/* An unknown unit is REPORTED BACK rather than printed. It used to
 * `fprintf` an unlocated line to stderr, answer `0 seconds` and carry on with
 * EXIT 0 -- the exact signature run_silent_traps.sh was built for: a bare
 * line, a plausible value and a successful exit. It bypassed the diagnostics
 * sink too, so `--json-diagnostics` emitted a non-JSON line into a JSON
 * stream, which is the defect run_parse_exit.sh exists for. `1 fortnight` was
 * a duration of zero that nothing downstream could detect. It is a LOCATED
 * parse error now, so nothing runs. */
static AstDuration duration_add_unit(AstDuration duration, double amount, char *unit,
                                     char **bad_unit) {
    int value = (int)amount;
    int was_cells = duration.cells;
    int terms_before = duration.years || duration.months || duration.weeks || duration.days ||
                       duration.hours || duration.minutes || duration.seconds || was_cells;
    if (unit_is(unit, "columns") || unit_is(unit, "column") ||
        unit_is(unit, "rows") || unit_is(unit, "row")) {
        /* a size in characters (docs/tui_design.md §8.1): one term, alone */
        if (terms_before) {
            duration.cells_mixed = 1;
        }
        duration.cells = unit[0] == 'c' ? 1 : 2;
        duration.cells_amount = amount;
        free(unit);
        return duration;
    }
    if (was_cells) {
        duration.cells_mixed = 1;
    }
    if (unit_is(unit, "year") || unit_is(unit, "years")) {
        duration.years += value;
    } else if (unit_is(unit, "month") || unit_is(unit, "months")) {
        duration.months += value;
    } else if (unit_is(unit, "week") || unit_is(unit, "weeks")) {
        duration.weeks += value;
    } else if (unit_is(unit, "day") || unit_is(unit, "days")) {
        duration.days += value;
    } else if (unit_is(unit, "hour") || unit_is(unit, "hours")) {
        duration.hours += value;
    } else if (unit_is(unit, "minute") || unit_is(unit, "minutes")) {
        duration.minutes += value;
    } else if (unit_is(unit, "second") || unit_is(unit, "seconds")) {
        duration.seconds += value;
    } else {
        if (bad_unit && !*bad_unit) {
            *bad_unit = unit;   /* ownership moves to the caller, which frees it */
            return duration;
        }
    }
    free(unit);
    return duration;
}



#line 729 "src/parser.tab.c"

# ifndef YY_CAST
#  ifdef __cplusplus
#   define YY_CAST(Type, Val) static_cast<Type> (Val)
#   define YY_REINTERPRET_CAST(Type, Val) reinterpret_cast<Type> (Val)
#  else
#   define YY_CAST(Type, Val) ((Type) (Val))
#   define YY_REINTERPRET_CAST(Type, Val) ((Type) (Val))
#  endif
# endif
# ifndef YY_NULLPTR
#  if defined __cplusplus
#   if 201103L <= __cplusplus
#    define YY_NULLPTR nullptr
#   else
#    define YY_NULLPTR 0
#   endif
#  else
#   define YY_NULLPTR ((void*)0)
#  endif
# endif

#include "parser.tab.h"
/* Symbol kind.  */
enum yysymbol_kind_t
{
  YYSYMBOL_YYEMPTY = -2,
  YYSYMBOL_YYEOF = 0,                      /* "end of file"  */
  YYSYMBOL_YYerror = 1,                    /* error  */
  YYSYMBOL_YYUNDEF = 2,                    /* "invalid token"  */
  YYSYMBOL_NUMBER = 3,                     /* NUMBER  */
  YYSYMBOL_IDENT = 4,                      /* IDENT  */
  YYSYMBOL_STRING = 5,                     /* STRING  */
  YYSYMBOL_LENS_CONTENT = 6,               /* LENS_CONTENT  */
  YYSYMBOL_QUALIFIED_IDENT = 7,            /* QUALIFIED_IDENT  */
  YYSYMBOL_MODIFIER_PREFIX = 8,            /* MODIFIER_PREFIX  */
  YYSYMBOL_MODIFIER_VALUE = 9,             /* MODIFIER_VALUE  */
  YYSYMBOL_WINDOW_OPEN = 10,               /* WINDOW_OPEN  */
  YYSYMBOL_DATABASE_OPEN = 11,             /* DATABASE_OPEN  */
  YYSYMBOL_SQL_OPEN = 12,                  /* SQL_OPEN  */
  YYSYMBOL_SHAPE_OPEN = 13,                /* SHAPE_OPEN  */
  YYSYMBOL_SQL_TEXT = 14,                  /* SQL_TEXT  */
  YYSYMBOL_AS = 15,                        /* AS  */
  YYSYMBOL_DIM = 16,                       /* DIM  */
  YYSYMBOL_PLUS_EQ = 17,                   /* PLUS_EQ  */
  YYSYMBOL_MINUS_EQ = 18,                  /* MINUS_EQ  */
  YYSYMBOL_STAR_EQ = 19,                   /* STAR_EQ  */
  YYSYMBOL_SLASH_EQ = 20,                  /* SLASH_EQ  */
  YYSYMBOL_EXCLUDING = 21,                 /* EXCLUDING  */
  YYSYMBOL_INTERSECTING = 22,              /* INTERSECTING  */
  YYSYMBOL_IF = 23,                        /* IF  */
  YYSYMBOL_CONSIDER_IF = 24,               /* CONSIDER_IF  */
  YYSYMBOL_THEN = 25,                      /* THEN  */
  YYSYMBOL_ELSE = 26,                      /* ELSE  */
  YYSYMBOL_CONSIDER_ELSE = 27,             /* CONSIDER_ELSE  */
  YYSYMBOL_END = 28,                       /* END  */
  YYSYMBOL_END_CONSIDER = 29,              /* END_CONSIDER  */
  YYSYMBOL_PRINT = 30,                     /* PRINT  */
  YYSYMBOL_TRUE = 31,                      /* TRUE  */
  YYSYMBOL_FALSE = 32,                     /* FALSE  */
  YYSYMBOL_NOTHING = 33,                   /* NOTHING  */
  YYSYMBOL_UNKNOWN_VALUE = 34,             /* UNKNOWN_VALUE  */
  YYSYMBOL_AND = 35,                       /* AND  */
  YYSYMBOL_OR = 36,                        /* OR  */
  YYSYMBOL_NOT = 37,                       /* NOT  */
  YYSYMBOL_TRY = 38,                       /* TRY  */
  YYSYMBOL_WITH = 39,                      /* WITH  */
  YYSYMBOL_NEW = 40,                       /* NEW  */
  YYSYMBOL_SPAWN = 41,                     /* SPAWN  */
  YYSYMBOL_FOR = 42,                       /* FOR  */
  YYSYMBOL_TO = 43,                        /* TO  */
  YYSYMBOL_STEP = 44,                      /* STEP  */
  YYSYMBOL_DO = 45,                        /* DO  */
  YYSYMBOL_UNTIL = 46,                     /* UNTIL  */
  YYSYMBOL_IN = 47,                        /* IN  */
  YYSYMBOL_EACH = 48,                      /* EACH  */
  YYSYMBOL_WHILE = 49,                     /* WHILE  */
  YYSYMBOL_CONSIDER = 50,                  /* CONSIDER  */
  YYSYMBOL_BREAK = 51,                     /* BREAK  */
  YYSYMBOL_CONTINUE = 52,                  /* CONTINUE  */
  YYSYMBOL_FUNCTION = 53,                  /* FUNCTION  */
  YYSYMBOL_RETURN = 54,                    /* RETURN  */
  YYSYMBOL_GOTO = 55,                      /* GOTO  */
  YYSYMBOL_GOSUB = 56,                     /* GOSUB  */
  YYSYMBOL_WATCH = 57,                     /* WATCH  */
  YYSYMBOL_UNWATCH = 58,                   /* UNWATCH  */
  YYSYMBOL_WAIT = 59,                      /* WAIT  */
  YYSYMBOL_WITHOUT = 60,                   /* WITHOUT  */
  YYSYMBOL_WATCHERS = 61,                  /* WATCHERS  */
  YYSYMBOL_ON = 62,                        /* ON  */
  YYSYMBOL_NEXT = 63,                      /* NEXT  */
  YYSYMBOL_STOP = 64,                      /* STOP  */
  YYSYMBOL_ERROR_VALUE = 65,               /* ERROR_VALUE  */
  YYSYMBOL_MODIFIER = 66,                  /* MODIFIER  */
  YYSYMBOL_PROGRAM = 67,                   /* PROGRAM  */
  YYSYMBOL_LIBRARY = 68,                   /* LIBRARY  */
  YYSYMBOL_LOAD = 69,                      /* LOAD  */
  YYSYMBOL_USE = 70,                       /* USE  */
  YYSYMBOL_EXPORT = 71,                    /* EXPORT  */
  YYSYMBOL_OP_EQ = 72,                     /* OP_EQ  */
  YYSYMBOL_OP_NE = 73,                     /* OP_NE  */
  YYSYMBOL_OP_GT = 74,                     /* OP_GT  */
  YYSYMBOL_OP_LT = 75,                     /* OP_LT  */
  YYSYMBOL_OP_GE = 76,                     /* OP_GE  */
  YYSYMBOL_OP_LE = 77,                     /* OP_LE  */
  YYSYMBOL_OP_NGT = 78,                    /* OP_NGT  */
  YYSYMBOL_OP_NLT = 79,                    /* OP_NLT  */
  YYSYMBOL_OP_NGE = 80,                    /* OP_NGE  */
  YYSYMBOL_OP_NLE = 81,                    /* OP_NLE  */
  YYSYMBOL_PLUS = 82,                      /* PLUS  */
  YYSYMBOL_MINUS = 83,                     /* MINUS  */
  YYSYMBOL_STAR = 84,                      /* STAR  */
  YYSYMBOL_SLASH = 85,                     /* SLASH  */
  YYSYMBOL_LPAREN = 86,                    /* LPAREN  */
  YYSYMBOL_RPAREN = 87,                    /* RPAREN  */
  YYSYMBOL_LBRACKET = 88,                  /* LBRACKET  */
  YYSYMBOL_RBRACKET = 89,                  /* RBRACKET  */
  YYSYMBOL_LBRACE = 90,                    /* LBRACE  */
  YYSYMBOL_RBRACE = 91,                    /* RBRACE  */
  YYSYMBOL_COMMA = 92,                     /* COMMA  */
  YYSYMBOL_COLON = 93,                     /* COLON  */
  YYSYMBOL_NEWLINE = 94,                   /* NEWLINE  */
  YYSYMBOL_PATH_LBRACE = 95,               /* PATH_LBRACE  */
  YYSYMBOL_IF_WITHOUT_ELSE = 96,           /* IF_WITHOUT_ELSE  */
  YYSYMBOL_NO_DOT = 97,                    /* NO_DOT  */
  YYSYMBOL_DOT = 98,                       /* DOT  */
  YYSYMBOL_YYACCEPT = 99,                  /* $accept  */
  YYSYMBOL_program = 100,                  /* program  */
  YYSYMBOL_statement_list = 101,           /* statement_list  */
  YYSYMBOL_statement = 102,                /* statement  */
  YYSYMBOL_assignment = 103,               /* assignment  */
  YYSYMBOL_type_lock = 104,                /* type_lock  */
  YYSYMBOL_compound_op = 105,              /* compound_op  */
  YYSYMBOL_lvalue = 106,                   /* lvalue  */
  YYSYMBOL_variable_name = 107,            /* variable_name  */
  YYSYMBOL_comparison_lens = 108,          /* comparison_lens  */
  YYSYMBOL_109_1 = 109,                    /* $@1  */
  YYSYMBOL_modifier_name = 110,            /* modifier_name  */
  YYSYMBOL_modifier_word = 111,            /* modifier_word  */
  YYSYMBOL_print_statement = 112,          /* print_statement  */
  YYSYMBOL_call_statement = 113,           /* call_statement  */
  YYSYMBOL_with_lock_statement = 114,      /* with_lock_statement  */
  YYSYMBOL_for_end = 115,                  /* for_end  */
  YYSYMBOL_for_each_statement = 116,       /* for_each_statement  */
  YYSYMBOL_do_loop_statement = 117,        /* do_loop_statement  */
  YYSYMBOL_while_statement = 118,          /* while_statement  */
  YYSYMBOL_consider_statement = 119,       /* consider_statement  */
  YYSYMBOL_consider_branch_list = 120,     /* consider_branch_list  */
  YYSYMBOL_consider_else_opt = 121,        /* consider_else_opt  */
  YYSYMBOL_consider_statement_list = 122,  /* consider_statement_list  */
  YYSYMBOL_consider_body_statement = 123,  /* consider_body_statement  */
  YYSYMBOL_function_statement = 124,       /* function_statement  */
  YYSYMBOL_modifier_statement = 125,       /* modifier_statement  */
  YYSYMBOL_program_statement = 126,        /* program_statement  */
  YYSYMBOL_library_statement = 127,        /* library_statement  */
  YYSYMBOL_use_statement = 128,            /* use_statement  */
  YYSYMBOL_modifier_signature = 129,       /* modifier_signature  */
  YYSYMBOL_modifier_context = 130,         /* modifier_context  */
  YYSYMBOL_watch_statement = 131,          /* watch_statement  */
  YYSYMBOL_unwatch_statement = 132,        /* unwatch_statement  */
  YYSYMBOL_wait_statement = 133,           /* wait_statement  */
  YYSYMBOL_watch_target_list = 134,        /* watch_target_list  */
  YYSYMBOL_server_statement = 135,         /* server_statement  */
  YYSYMBOL_136_2 = 136,                    /* @2  */
  YYSYMBOL_137_3 = 137,                    /* @3  */
  YYSYMBOL_shape_block = 138,              /* shape_block  */
  YYSYMBOL_shape_body = 139,               /* shape_body  */
  YYSYMBOL_shape_field = 140,              /* shape_field  */
  YYSYMBOL_gsql_block = 141,               /* gsql_block  */
  YYSYMBOL_window_block = 142,             /* window_block  */
  YYSYMBOL_window_item_list = 143,         /* window_item_list  */
  YYSYMBOL_window_item = 144,              /* window_item  */
  YYSYMBOL_server_item_list = 145,         /* server_item_list  */
  YYSYMBOL_server_item = 146,              /* server_item  */
  YYSYMBOL_server_string_list = 147,       /* server_string_list  */
  YYSYMBOL_watch_target_path = 148,        /* watch_target_path  */
  YYSYMBOL_without_watchers_statement = 149, /* without_watchers_statement  */
  YYSYMBOL_on_error_statement = 150,       /* on_error_statement  */
  YYSYMBOL_error_statement = 151,          /* error_statement  */
  YYSYMBOL_return_statement = 152,         /* return_statement  */
  YYSYMBOL_label_statement = 153,          /* label_statement  */
  YYSYMBOL_goto_statement = 154,           /* goto_statement  */
  YYSYMBOL_gosub_statement = 155,          /* gosub_statement  */
  YYSYMBOL_break_statement = 156,          /* break_statement  */
  YYSYMBOL_continue_statement = 157,       /* continue_statement  */
  YYSYMBOL_if_statement = 158,             /* if_statement  */
  YYSYMBOL_if_block_tail = 159,            /* if_block_tail  */
  YYSYMBOL_if_inline_tail = 160,           /* if_inline_tail  */
  YYSYMBOL_inline_statement = 161,         /* inline_statement  */
  YYSYMBOL_expression = 162,               /* expression  */
  YYSYMBOL_conditional_expression = 163,   /* conditional_expression  */
  YYSYMBOL_or_expression = 164,            /* or_expression  */
  YYSYMBOL_and_expression = 165,           /* and_expression  */
  YYSYMBOL_not_expression = 166,           /* not_expression  */
  YYSYMBOL_comparison_expression = 167,    /* comparison_expression  */
  YYSYMBOL_set_expression = 168,           /* set_expression  */
  YYSYMBOL_additive_expression = 169,      /* additive_expression  */
  YYSYMBOL_multiplicative_expression = 170, /* multiplicative_expression  */
  YYSYMBOL_unary_expression = 171,         /* unary_expression  */
  YYSYMBOL_postfix_expression = 172,       /* postfix_expression  */
  YYSYMBOL_comparison_operator = 173,      /* comparison_operator  */
  YYSYMBOL_primary = 174,                  /* primary  */
  YYSYMBOL_record_literal = 175,           /* record_literal  */
  YYSYMBOL_ident_suffix = 176,             /* ident_suffix  */
  YYSYMBOL_ident_dot_suffix = 177,         /* ident_dot_suffix  */
  YYSYMBOL_duration_terms = 178,           /* duration_terms  */
  YYSYMBOL_argument_list_opt = 179,        /* argument_list_opt  */
  YYSYMBOL_argument_list = 180,            /* argument_list  */
  YYSYMBOL_array_argument_list = 181,      /* array_argument_list  */
  YYSYMBOL_parameter_list_opt = 182,       /* parameter_list_opt  */
  YYSYMBOL_parameter_default = 183,        /* parameter_default  */
  YYSYMBOL_parameter_list = 184,           /* parameter_list  */
  YYSYMBOL_field_name = 185,               /* field_name  */
  YYSYMBOL_projection_names = 186,         /* projection_names  */
  YYSYMBOL_dot_field_name = 187,           /* dot_field_name  */
  YYSYMBOL_record_field_list = 188,        /* record_field_list  */
  YYSYMBOL_field_policy = 189,             /* field_policy  */
  YYSYMBOL_optional_newlines = 190         /* optional_newlines  */
};
typedef enum yysymbol_kind_t yysymbol_kind_t;



/* Unqualified %code blocks.  */
#line 751 "src/parser.y"

static int yylex(YYSTYPE *lvalp, YYLTYPE *llocp, gb_parse_ctx *ctx);
static void yyerror(YYLTYPE *llocp, gb_parse_ctx *ctx, const char *message);
static int handler_word_is_public(gb_parse_ctx *ctx, const char *word, int line, int column,
                                  int end_line, int end_column);
static void report_syntax_error(gb_parse_ctx *ctx, int line, int column,
                                int end_line, int end_column, const char *message);

/* A RULE'S OWN REFUSAL, WITHOUT A LEAK (2026-11-26). Bison's YYERROR pops
 * the refusing rule's symbols WITHOUT their %destructor ("Do not reclaim the
 * symbols of the rule whose action triggered this YYERROR", yyerrorlab), so
 * every refusal leaked what it had read: `x:int = 5` lost the name, the type
 * and the expression, and gbasic-lsp parses on every keystroke. Setting
 * yylen to 0 leaves them on the stack, where error recovery pops each through
 * its destructor. So an action that has freed or moved a symbol sets it to
 * NULL before refusing, and every destructor takes NULL. */
#define GB_REFUSE do { yylen = 0; YYERROR; } while (0)

/* A SHAPE'S DEFAULT IS A LITERAL (docs/shapes_design.md §2.1): a number,
 * text, true/false, nothing, unknown, a duration, a signed number, and
 * `[ ]` and `{ }` of those. Because a shape is HOISTED, and the hoist runs
 * no user code (tests/run_pre_registration.sh's contract, which gBASIC
 * Studio's hoisting mirrors), a default that called a function would run it
 * before the program began. A value computed at each `new` is `reset`'s. */
static int shape_default_literal(const AstExpr *e) {
    if (!e) {
        return 1;
    }
    switch (e->kind) {
    case AST_EXPR_NUMBER: case AST_EXPR_STRING: case AST_EXPR_BOOL:
    case AST_EXPR_NULL: case AST_EXPR_UNKNOWN: case AST_EXPR_DURATION:
        return 1;
    case AST_EXPR_UNARY:
        return (strcmp(e->as.unary.op, "-") == 0 || strcmp(e->as.unary.op, "+") == 0) &&
               e->as.unary.expr->kind == AST_EXPR_NUMBER;
    case AST_EXPR_ARRAY:
        for (size_t i = 0; i < e->as.array.count; i++) {
            if (!shape_default_literal(e->as.array.items[i])) {
                return 0;
            }
        }
        return 1;
    case AST_EXPR_RECORD:
        for (size_t i = 0; i < e->as.record.count; i++) {
            if (e->as.record.items[i].policy != AST_FIELD_POLICY_COPY ||
                !shape_default_literal(e->as.record.items[i].value)) {
                return 0;
            }
        }
        return 1;
    default:
        return 0;
    }
}

static int shape_default_check(gb_parse_ctx *ctx, const char *field, const AstExpr *e,
                               int line, int column, int end_line, int end_column) {
    if (shape_default_literal(e)) {
        return 1;
    }
    char message[400];
    snprintf(message, sizeof message,
             "%s's default is not a literal: a shape's default is a number, text, true or "
             "false, nothing, a duration, or [ ] and { } of those, since a shape is declared "
             "before the program runs. For a value computed at each `new`, write "
             "%s (reset <expression>):<type>", field, field);
    report_syntax_error(ctx, line, column, end_line, end_column, message);
    return 0;
}

/* A FIX, MACHINE-APPLICABLE (2026-11-26, the second AI aid): an advice
 * function that knows the rewrite FOR CERTAIN offers it here, and
 * report_syntax_error puts it on the diagnostic, where --json-diagnostics
 * prints it as "fix". Only certain rewrites -- `a mod b` is offered only where
 * precedence cannot move under it -- since an agent applies a fix unread.
 *
 * Positions are counted from the lookahead token, whose first byte is known
 * to be at (la_line, la_column): the lines between are counted, the column is
 * the byte offset in its own line, as gb_span's units are. */
static int fix_position(gb_parse_ctx *ctx, const char *p, int *line, int *column) {
    if (!ctx->active_lexer || !ctx->active_lexer->source || !ctx->tok_start || ctx->la_line <= 0) {
        return 0;
    }
    const char *base = ctx->active_lexer->source;
    const char *anchor = ctx->tok_start;
    if (p < base) {
        return 0;
    }
    int l = ctx->la_line;
    if (p < anchor) {
        for (const char *q = p; q < anchor; q++) {
            if (*q == '\n') l--;
        }
    } else {
        for (const char *q = anchor; q < p; q++) {
            if (*q == '\0') return 0;
            if (*q == '\n') l++;
        }
    }
    const char *start = p;
    while (start > base && start[-1] != '\n') {
        start--;
    }
    *line = l;
    *column = (int)(p - start) + 1;
    return 1;
}

static void fix_offer_span(gb_parse_ctx *ctx, gb_span span, const char *text) {
    int n = snprintf(ctx->fix.text, sizeof ctx->fix.text, "%s", text);
    ctx->fix.set = n >= 0 && (size_t)n < sizeof ctx->fix.text;
    ctx->fix.span = span;
}

/* replace the source bytes [from, to) with text */
static void fix_offer(gb_parse_ctx *ctx, const char *from, const char *to, const char *text) {
    gb_span span;
    if (to < from || !fix_position(ctx, from, &span.start_line, &span.start_column) ||
        !fix_position(ctx, to, &span.end_line, &span.end_column)) {
        return;
    }
    fix_offer_span(ctx, span, text);
}

/* THE DATA TYPES A LOCK MAY NAME (docs/typed_variables_design.md): one word,
 * and `money` takes its currency. Checked HERE, at parse time, so `x:int` is
 * refused before anything runs -- and with the gBASIC spelling, because a model
 * writing gBASIC brings Python's and TypeScript's names with it. Returns 1 when
 * the lock is good; otherwise reports and returns 0. `who` is the variable or
 * parameter, for the suggested spelling. */
/* `shape_ok`: a shape's field, where a name that is not a data type names
 * another shape (docs/shapes_design.md §2.2) -- answered 2, checked when the
 * shape is declared. A foreign type's name (`int`) is still refused there. */
static int type_lock_check_as(gb_parse_ctx *ctx, const char *who, const char *name,
                              const char *arg, int line, int column, int end_line,
                              int end_column, int shape_ok) {
    static const char *const types[] = {
        "number", "string", "text", "boolean", "date", "time", "datetime",
        "duration", "money", "file", "dir", "vector", NULL
    };
    static const struct { const char *foreign; const char *ours; } near[] = {
        { "int", "number" }, { "integer", "number" }, { "float", "number" },
        { "double", "number" }, { "decimal", "number" }, { "real", "number" },
        { "numeric", "number" }, { "long", "number" }, { "bigint", "number" },
        { "str", "string" }, { "char", "string" }, { "varchar", "string" },
        { "bool", "boolean" }, { "timestamp", "datetime" },
        { "directory", "dir" }, { "folder", "dir" },
        { NULL, NULL }
    };
    char message[320];
    int known = 0;
    for (int i = 0; types[i]; i++) {
        if (strcmp(types[i], name) == 0) {
            known = 1;
            break;
        }
    }
    if (!known) {
        for (int i = 0; near[i].foreign; i++) {
            if (strcmp(near[i].foreign, name) == 0) {
                snprintf(message, sizeof message,
                         "'%s' is not a gBASIC type; write %s:%s", name, who, near[i].ours);
                if (!arg) {
                    fix_offer_span(ctx, (gb_span){ line, column, end_line, end_column }, near[i].ours);
                }
                report_syntax_error(ctx, line, column, end_line, end_column, message);
                return 0;
            }
        }
        size_t n = strlen(name);
        int collection = strcmp(name, "array") == 0 || strcmp(name, "record") == 0 ||
                         strcmp(name, "list") == 0 || strcmp(name, "dict") == 0 ||
                         strcmp(name, "map") == 0 || strcmp(name, "object") == 0;
        int currency = n == 3 && isupper((unsigned char)name[0]) && isupper((unsigned char)name[1]) &&
                       isupper((unsigned char)name[2]);
        if (shape_ok && !arg && !collection && !currency) {
            return 2;
        }
        if (currency && !arg) {
            snprintf(message, sizeof message,
                     "a lock names a type, and money is one: write %s:money(%s)", who, name);
        } else if (strcmp(name, "array") == 0 || strcmp(name, "record") == 0 ||
                   strcmp(name, "list") == 0 || strcmp(name, "dict") == 0 ||
                   strcmp(name, "map") == 0 || strcmp(name, "object") == 0) {
            snprintf(message, sizeof message,
                     "'%s' cannot be a lock: a lock is for a data type (number, string, "
                     "boolean, date, time, datetime, duration, money(USD), file, dir, "
                     "vector)", name);
        } else {
            snprintf(message, sizeof message,
                     "'%s' is not a data type a lock can name; the types are number, string "
                     "(or text), boolean, date, time, datetime, duration, money(USD), file, "
                     "dir and vector. A lens such as {trimmed} is written in braces", name);
        }
        report_syntax_error(ctx, line, column, end_line, end_column, message);
        return 0;
    }
    if (strcmp(name, "money") == 0) {
        if (!arg) {
            snprintf(message, sizeof message,
                     "money needs its currency: write %s:money(USD)", who);
            report_syntax_error(ctx, line, column, end_line, end_column, message);
            return 0;
        }
        if (strlen(arg) != 3 || !isupper((unsigned char)arg[0]) ||
            !isupper((unsigned char)arg[1]) || !isupper((unsigned char)arg[2])) {
            snprintf(message, sizeof message,
                     "money takes a three-letter currency code, like money(USD), not '%s'", arg);
            report_syntax_error(ctx, line, column, end_line, end_column, message);
            return 0;
        }
    } else if (strcmp(name, "vector") == 0) {
        /* any dimension, or exactly the one named (docs/vectors_design.md §5) */
        int whole = arg && arg[0] && strlen(arg) <= 9;
        for (const char *p = arg; whole && *p; p++) {
            whole = isdigit((unsigned char)*p);
        }
        if (arg && (!whole || atol(arg) == 0)) {
            snprintf(message, sizeof message,
                     "vector takes its dimension, a whole number from 1, as in vector(1536), "
                     "not '%s'", arg);
            report_syntax_error(ctx, line, column, end_line, end_column, message);
            return 0;
        }
    } else if (arg) {
        snprintf(message, sizeof message,
                 "%s takes no argument; only money and vector do, as in money(USD) and "
                 "vector(1536)", name);
        report_syntax_error(ctx, line, column, end_line, end_column, message);
        return 0;
    }
    return 1;
}

/* A lock outside a shape's body: a name that is not a data type may name a
 * shape (§5), which is checked once the whole file is parsed (shape_refs_check),
 * since a shape may be declared below its first use. */
static int type_lock_check(gb_parse_ctx *ctx, const char *who, const char *name,
                           const char *arg, int line, int column, int end_line,
                           int end_column) {
    int ok = type_lock_check_as(ctx, who, name, arg, line, column, end_line, end_column, 1);
    if (ok == 2) {
        struct gb_shape_ref *grown = realloc(ctx->shape_refs,
                                             sizeof *grown * (ctx->shape_ref_count + 1));
        if (!grown) {
            abort();
        }
        ctx->shape_refs = grown;
        grown[ctx->shape_ref_count++] = (struct gb_shape_ref){ kw_name(name), line, column,
                                                               end_line, end_column, 0, NULL };
    }
    return ok != 0;
}

/* A variable's lock in a body (an assignment, a `for each`): the same check,
 * and a name it leaves to shape_refs_check is marked as one that may name a
 * variable of the body holding a shape (§6.4). *before is the ref count
 * first, for shape_ref_slot once the AST node exists. */
static int type_lock_check_body(gb_parse_ctx *ctx, const char *who, const char *name,
                                const char *arg, int line, int column, int end_line,
                                int end_column, size_t *before) {
    *before = ctx->shape_ref_count;
    int ok = type_lock_check(ctx, who, name, arg, line, column, end_line, end_column);
    if (ok && ctx->shape_ref_count > *before) {
        ctx->shape_refs[*before].in_body = 1;
    }
    return ok;
}

static void shape_ref_slot(gb_parse_ctx *ctx, size_t before, AstTypeLock *slot) {
    if (ctx->shape_ref_count > before) {
        ctx->shape_refs[before].slot = slot;
    }
}

/* A name a body binds, and a function's or program's lines (shape_refs_check) */
static void bound_note(gb_parse_ctx *ctx, const char *name, int line) {
    if (!name) {
        return;
    }
    struct gb_bound_name *grown = realloc(ctx->bound_names,
                                          sizeof *grown * (ctx->bound_name_count + 1));
    if (!grown) {
        abort();
    }
    ctx->bound_names = grown;
    grown[ctx->bound_name_count++] = (struct gb_bound_name){ kw_name(name), line };
}

static void body_note(gb_parse_ctx *ctx, AstNameList params, int first, int last) {
    struct gb_body_span *grown = realloc(ctx->body_spans,
                                         sizeof *grown * (ctx->body_span_count + 1));
    if (!grown) {
        abort();
    }
    ctx->body_spans = grown;
    grown[ctx->body_span_count++] = (struct gb_body_span){ first, last };
    for (size_t i = 0; i < params.count; i++) {
        bound_note(ctx, params.items[i], first);
    }
}

static void shape_decl_note(gb_parse_ctx *ctx, const char *name) {
    char **grown = realloc(ctx->shape_decls, sizeof *grown * (ctx->shape_decl_count + 1));
    if (!grown) {
        abort();
    }
    ctx->shape_decls = grown;
    grown[ctx->shape_decl_count++] = kw_name(name);
}

#line 1266 "src/parser.tab.c"

#ifdef short
# undef short
#endif

/* On compilers that do not define __PTRDIFF_MAX__ etc., make sure
   <limits.h> and (if available) <stdint.h> are included
   so that the code can choose integer types of a good width.  */

#ifndef __PTRDIFF_MAX__
# include <limits.h> /* INFRINGES ON USER NAME SPACE */
# if defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stdint.h> /* INFRINGES ON USER NAME SPACE */
#  define YY_STDINT_H
# endif
#endif

/* Narrow types that promote to a signed type and that can represent a
   signed or unsigned integer of at least N bits.  In tables they can
   save space and decrease cache pressure.  Promoting to a signed type
   helps avoid bugs in integer arithmetic.  */

#ifdef __INT_LEAST8_MAX__
typedef __INT_LEAST8_TYPE__ yytype_int8;
#elif defined YY_STDINT_H
typedef int_least8_t yytype_int8;
#else
typedef signed char yytype_int8;
#endif

#ifdef __INT_LEAST16_MAX__
typedef __INT_LEAST16_TYPE__ yytype_int16;
#elif defined YY_STDINT_H
typedef int_least16_t yytype_int16;
#else
typedef short yytype_int16;
#endif

/* Work around bug in HP-UX 11.23, which defines these macros
   incorrectly for preprocessor constants.  This workaround can likely
   be removed in 2023, as HPE has promised support for HP-UX 11.23
   (aka HP-UX 11i v2) only through the end of 2022; see Table 2 of
   <https://h20195.www2.hpe.com/V2/getpdf.aspx/4AA4-7673ENW.pdf>.  */
#ifdef __hpux
# undef UINT_LEAST8_MAX
# undef UINT_LEAST16_MAX
# define UINT_LEAST8_MAX 255
# define UINT_LEAST16_MAX 65535
#endif

#if defined __UINT_LEAST8_MAX__ && __UINT_LEAST8_MAX__ <= __INT_MAX__
typedef __UINT_LEAST8_TYPE__ yytype_uint8;
#elif (!defined __UINT_LEAST8_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST8_MAX <= INT_MAX)
typedef uint_least8_t yytype_uint8;
#elif !defined __UINT_LEAST8_MAX__ && UCHAR_MAX <= INT_MAX
typedef unsigned char yytype_uint8;
#else
typedef short yytype_uint8;
#endif

#if defined __UINT_LEAST16_MAX__ && __UINT_LEAST16_MAX__ <= __INT_MAX__
typedef __UINT_LEAST16_TYPE__ yytype_uint16;
#elif (!defined __UINT_LEAST16_MAX__ && defined YY_STDINT_H \
       && UINT_LEAST16_MAX <= INT_MAX)
typedef uint_least16_t yytype_uint16;
#elif !defined __UINT_LEAST16_MAX__ && USHRT_MAX <= INT_MAX
typedef unsigned short yytype_uint16;
#else
typedef int yytype_uint16;
#endif

#ifndef YYPTRDIFF_T
# if defined __PTRDIFF_TYPE__ && defined __PTRDIFF_MAX__
#  define YYPTRDIFF_T __PTRDIFF_TYPE__
#  define YYPTRDIFF_MAXIMUM __PTRDIFF_MAX__
# elif defined PTRDIFF_MAX
#  ifndef ptrdiff_t
#   include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  endif
#  define YYPTRDIFF_T ptrdiff_t
#  define YYPTRDIFF_MAXIMUM PTRDIFF_MAX
# else
#  define YYPTRDIFF_T long
#  define YYPTRDIFF_MAXIMUM LONG_MAX
# endif
#endif

#ifndef YYSIZE_T
# ifdef __SIZE_TYPE__
#  define YYSIZE_T __SIZE_TYPE__
# elif defined size_t
#  define YYSIZE_T size_t
# elif defined __STDC_VERSION__ && 199901 <= __STDC_VERSION__
#  include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  define YYSIZE_T size_t
# else
#  define YYSIZE_T unsigned
# endif
#endif

#define YYSIZE_MAXIMUM                                  \
  YY_CAST (YYPTRDIFF_T,                                 \
           (YYPTRDIFF_MAXIMUM < YY_CAST (YYSIZE_T, -1)  \
            ? YYPTRDIFF_MAXIMUM                         \
            : YY_CAST (YYSIZE_T, -1)))

#define YYSIZEOF(X) YY_CAST (YYPTRDIFF_T, sizeof (X))


/* Stored state numbers (used for stacks). */
typedef yytype_int16 yy_state_t;

/* State numbers in computations.  */
typedef int yy_state_fast_t;

#ifndef YY_
# if defined YYENABLE_NLS && YYENABLE_NLS
#  if ENABLE_NLS
#   include <libintl.h> /* INFRINGES ON USER NAME SPACE */
#   define YY_(Msgid) dgettext ("bison-runtime", Msgid)
#  endif
# endif
# ifndef YY_
#  define YY_(Msgid) Msgid
# endif
#endif


#ifndef YY_ATTRIBUTE_PURE
# if defined __GNUC__ && 2 < __GNUC__ + (96 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_PURE __attribute__ ((__pure__))
# else
#  define YY_ATTRIBUTE_PURE
# endif
#endif

#ifndef YY_ATTRIBUTE_UNUSED
# if defined __GNUC__ && 2 < __GNUC__ + (7 <= __GNUC_MINOR__)
#  define YY_ATTRIBUTE_UNUSED __attribute__ ((__unused__))
# else
#  define YY_ATTRIBUTE_UNUSED
# endif
#endif

/* Suppress unused-variable warnings by "using" E.  */
#if ! defined lint || defined __GNUC__
# define YY_USE(E) ((void) (E))
#else
# define YY_USE(E) /* empty */
#endif

/* Suppress an incorrect diagnostic about yylval being uninitialized.  */
#if defined __GNUC__ && ! defined __ICC && 406 <= __GNUC__ * 100 + __GNUC_MINOR__
# if __GNUC__ * 100 + __GNUC_MINOR__ < 407
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")
# else
#  define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN                           \
    _Pragma ("GCC diagnostic push")                                     \
    _Pragma ("GCC diagnostic ignored \"-Wuninitialized\"")              \
    _Pragma ("GCC diagnostic ignored \"-Wmaybe-uninitialized\"")
# endif
# define YY_IGNORE_MAYBE_UNINITIALIZED_END      \
    _Pragma ("GCC diagnostic pop")
#else
# define YY_INITIAL_VALUE(Value) Value
#endif
#ifndef YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
# define YY_IGNORE_MAYBE_UNINITIALIZED_END
#endif
#ifndef YY_INITIAL_VALUE
# define YY_INITIAL_VALUE(Value) /* Nothing. */
#endif

#if defined __cplusplus && defined __GNUC__ && ! defined __ICC && 6 <= __GNUC__
# define YY_IGNORE_USELESS_CAST_BEGIN                          \
    _Pragma ("GCC diagnostic push")                            \
    _Pragma ("GCC diagnostic ignored \"-Wuseless-cast\"")
# define YY_IGNORE_USELESS_CAST_END            \
    _Pragma ("GCC diagnostic pop")
#endif
#ifndef YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_BEGIN
# define YY_IGNORE_USELESS_CAST_END
#endif


#define YY_ASSERT(E) ((void) (0 && (E)))

#if 1

/* The parser invokes alloca or malloc; define the necessary symbols.  */

# ifdef YYSTACK_USE_ALLOCA
#  if YYSTACK_USE_ALLOCA
#   ifdef __GNUC__
#    define YYSTACK_ALLOC __builtin_alloca
#   elif defined __BUILTIN_VA_ARG_INCR
#    include <alloca.h> /* INFRINGES ON USER NAME SPACE */
#   elif defined _AIX
#    define YYSTACK_ALLOC __alloca
#   elif defined _MSC_VER
#    include <malloc.h> /* INFRINGES ON USER NAME SPACE */
#    define alloca _alloca
#   else
#    define YYSTACK_ALLOC alloca
#    if ! defined _ALLOCA_H && ! defined EXIT_SUCCESS
#     include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
      /* Use EXIT_SUCCESS as a witness for stdlib.h.  */
#     ifndef EXIT_SUCCESS
#      define EXIT_SUCCESS 0
#     endif
#    endif
#   endif
#  endif
# endif

# ifdef YYSTACK_ALLOC
   /* Pacify GCC's 'empty if-body' warning.  */
#  define YYSTACK_FREE(Ptr) do { /* empty */; } while (0)
#  ifndef YYSTACK_ALLOC_MAXIMUM
    /* The OS might guarantee only one guard page at the bottom of the stack,
       and a page size can be as small as 4096 bytes.  So we cannot safely
       invoke alloca (N) if N exceeds 4096.  Use a slightly smaller number
       to allow for a few compiler-allocated temporary stack slots.  */
#   define YYSTACK_ALLOC_MAXIMUM 4032 /* reasonable circa 2006 */
#  endif
# else
#  define YYSTACK_ALLOC YYMALLOC
#  define YYSTACK_FREE YYFREE
#  ifndef YYSTACK_ALLOC_MAXIMUM
#   define YYSTACK_ALLOC_MAXIMUM YYSIZE_MAXIMUM
#  endif
#  if (defined __cplusplus && ! defined EXIT_SUCCESS \
       && ! ((defined YYMALLOC || defined malloc) \
             && (defined YYFREE || defined free)))
#   include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
#   ifndef EXIT_SUCCESS
#    define EXIT_SUCCESS 0
#   endif
#  endif
#  ifndef YYMALLOC
#   define YYMALLOC malloc
#   if ! defined malloc && ! defined EXIT_SUCCESS
void *malloc (YYSIZE_T); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
#  ifndef YYFREE
#   define YYFREE free
#   if ! defined free && ! defined EXIT_SUCCESS
void free (void *); /* INFRINGES ON USER NAME SPACE */
#   endif
#  endif
# endif
#endif /* 1 */

#if (! defined yyoverflow \
     && (! defined __cplusplus \
         || (defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL \
             && defined YYSTYPE_IS_TRIVIAL && YYSTYPE_IS_TRIVIAL)))

/* A type that is properly aligned for any stack member.  */
union yyalloc
{
  yy_state_t yyss_alloc;
  YYSTYPE yyvs_alloc;
  YYLTYPE yyls_alloc;
};

/* The size of the maximum gap between one aligned stack and the next.  */
# define YYSTACK_GAP_MAXIMUM (YYSIZEOF (union yyalloc) - 1)

/* The size of an array large to enough to hold all stacks, each with
   N elements.  */
# define YYSTACK_BYTES(N) \
     ((N) * (YYSIZEOF (yy_state_t) + YYSIZEOF (YYSTYPE) \
             + YYSIZEOF (YYLTYPE)) \
      + 2 * YYSTACK_GAP_MAXIMUM)

# define YYCOPY_NEEDED 1

/* Relocate STACK from its old location to the new one.  The
   local variables YYSIZE and YYSTACKSIZE give the old and new number of
   elements in the stack, and YYPTR gives the new location of the
   stack.  Advance YYPTR to a properly aligned location for the next
   stack.  */
# define YYSTACK_RELOCATE(Stack_alloc, Stack)                           \
    do                                                                  \
      {                                                                 \
        YYPTRDIFF_T yynewbytes;                                         \
        YYCOPY (&yyptr->Stack_alloc, Stack, yysize);                    \
        Stack = &yyptr->Stack_alloc;                                    \
        yynewbytes = yystacksize * YYSIZEOF (*Stack) + YYSTACK_GAP_MAXIMUM; \
        yyptr += yynewbytes / YYSIZEOF (*yyptr);                        \
      }                                                                 \
    while (0)

#endif

#if defined YYCOPY_NEEDED && YYCOPY_NEEDED
/* Copy COUNT objects from SRC to DST.  The source and destination do
   not overlap.  */
# ifndef YYCOPY
#  if defined __GNUC__ && 1 < __GNUC__
#   define YYCOPY(Dst, Src, Count) \
      __builtin_memcpy (Dst, Src, YY_CAST (YYSIZE_T, (Count)) * sizeof (*(Src)))
#  else
#   define YYCOPY(Dst, Src, Count)              \
      do                                        \
        {                                       \
          YYPTRDIFF_T yyi;                      \
          for (yyi = 0; yyi < (Count); yyi++)   \
            (Dst)[yyi] = (Src)[yyi];            \
        }                                       \
      while (0)
#  endif
# endif
#endif /* !YYCOPY_NEEDED */

/* YYFINAL -- State number of the termination state.  */
#define YYFINAL  3
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   4211

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  99
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  92
/* YYNRULES -- Number of rules.  */
#define YYNRULES  403
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  988

/* YYMAXUTOK -- Last valid token kind.  */
#define YYMAXUTOK   353


/* YYTRANSLATE(TOKEN-NUM) -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex, with out-of-bounds checking.  */
#define YYTRANSLATE(YYX)                                \
  (0 <= (YYX) && (YYX) <= YYMAXUTOK                     \
   ? YY_CAST (yysymbol_kind_t, yytranslate[YYX])        \
   : YYSYMBOL_YYUNDEF)

/* YYTRANSLATE[TOKEN-NUM] -- Symbol number corresponding to TOKEN-NUM
   as returned by yylex.  */
static const yytype_int8 yytranslate[] =
{
       0,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     1,     2,     3,     4,
       5,     6,     7,     8,     9,    10,    11,    12,    13,    14,
      15,    16,    17,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,    30,    31,    32,    33,    34,
      35,    36,    37,    38,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    61,    62,    63,    64,
      65,    66,    67,    68,    69,    70,    71,    72,    73,    74,
      75,    76,    77,    78,    79,    80,    81,    82,    83,    84,
      85,    86,    87,    88,    89,    90,    91,    92,    93,    94,
      95,    96,    97,    98
};

#if YYDEBUG
/* YYRLINE[YYN] -- Source line where rule number YYN was defined.  */
static const yytype_int16 yyrline[] =
{
       0,  1150,  1150,  1154,  1155,  1156,  1160,  1161,  1162,  1163,
    1164,  1165,  1166,  1167,  1168,  1169,  1170,  1171,  1172,  1173,
    1174,  1175,  1176,  1177,  1178,  1179,  1180,  1181,  1182,  1183,
    1184,  1185,  1186,  1187,  1188,  1189,  1195,  1206,  1216,  1217,
    1233,  1243,  1257,  1258,  1261,  1273,  1274,  1275,  1276,  1280,
    1281,  1285,  1293,  1297,  1298,  1299,  1310,  1310,  1318,  1322,
    1323,  1327,  1328,  1329,  1330,  1334,  1340,  1344,  1347,  1348,
    1354,  1359,  1368,  1381,  1410,  1411,  1412,  1416,  1421,  1438,
    1445,  1456,  1465,  1474,  1485,  1499,  1504,  1526,  1532,  1538,
    1544,  1547,  1553,  1554,  1558,  1559,  1560,  1564,  1565,  1566,
    1567,  1568,  1569,  1570,  1571,  1572,  1573,  1574,  1575,  1576,
    1577,  1578,  1579,  1580,  1581,  1582,  1583,  1584,  1585,  1586,
    1587,  1588,  1589,  1590,  1596,  1607,  1611,  1619,  1629,  1642,
    1645,  1651,  1658,  1664,  1665,  1666,  1667,  1668,  1669,  1685,
    1701,  1722,  1723,  1727,  1731,  1734,  1742,  1748,  1755,  1756,
    1760,  1761,  1781,  1780,  1788,  1787,  1811,  1825,  1826,  1827,
    1828,  1841,  1846,  1853,  1859,  1864,  1871,  1884,  1887,  1890,
    1896,  1911,  1915,  1925,  1933,  1934,  1935,  1940,  1951,  1955,
    1960,  1965,  1979,  1994,  2005,  2011,  2022,  2037,  2050,  2056,
    2062,  2063,  2064,  2068,  2071,  2078,  2092,  2101,  2115,  2118,
    2121,  2127,  2128,  2132,  2133,  2137,  2143,  2144,  2145,  2146,
    2151,  2166,  2171,  2176,  2186,  2190,  2191,  2195,  2202,  2206,
    2215,  2216,  2220,  2221,  2225,  2229,  2236,  2239,  2242,  2251,
    2261,  2264,  2267,  2273,  2280,  2290,  2291,  2292,  2293,  2294,
    2295,  2296,  2297,  2298,  2299,  2300,  2308,  2309,  2313,  2314,
    2320,  2321,  2325,  2326,  2348,  2349,  2353,  2354,  2355,  2361,
    2362,  2363,  2367,  2368,  2369,  2373,  2374,  2375,  2379,  2380,
    2387,  2391,  2392,  2393,  2397,  2398,  2402,  2410,  2415,  2418,
    2423,  2437,  2438,  2439,  2440,  2441,  2442,  2443,  2444,  2445,
    2446,  2450,  2471,  2472,  2473,  2474,  2498,  2499,  2516,  2522,
    2523,  2524,  2525,  2526,  2527,  2528,  2529,  2530,  2534,  2535,
    2539,  2544,  2549,  2555,  2567,  2572,  2580,  2591,  2604,  2605,
    2609,  2610,  2614,  2615,  2619,  2620,  2634,  2638,  2643,  2644,
    2645,  2646,  2647,  2648,  2652,  2653,  2656,  2660,  2667,  2674,
    2681,  2688,  2703,  2710,  2719,  2720,  2724,  2725,  2726,  2727,
    2728,  2729,  2730,  2731,  2732,  2733,  2734,  2735,  2736,  2737,
    2738,  2739,  2740,  2741,  2742,  2743,  2744,  2745,  2746,  2747,
    2748,  2749,  2750,  2751,  2752,  2753,  2754,  2755,  2756,  2757,
    2758,  2759,  2760,  2761,  2762,  2763,  2764,  2765,  2766,  2767,
    2768,  2769,  2770,  2771,  2775,  2776,  2777,  2778,  2779,  2780,
    2788,  2815,  2834,  2835
};
#endif

/** Accessing symbol of state STATE.  */
#define YY_ACCESSING_SYMBOL(State) YY_CAST (yysymbol_kind_t, yystos[State])

#if 1
/* The user-facing name of the symbol whose (internal) number is
   YYSYMBOL.  No bounds checking.  */
static const char *yysymbol_name (yysymbol_kind_t yysymbol) YY_ATTRIBUTE_UNUSED;

/* YYTNAME[SYMBOL-NUM] -- String name of the symbol SYMBOL-NUM.
   First, the terminals, then, starting at YYNTOKENS, nonterminals.  */
static const char *const yytname[] =
{
  "\"end of file\"", "error", "\"invalid token\"", "NUMBER", "IDENT",
  "STRING", "LENS_CONTENT", "QUALIFIED_IDENT", "MODIFIER_PREFIX",
  "MODIFIER_VALUE", "WINDOW_OPEN", "DATABASE_OPEN", "SQL_OPEN",
  "SHAPE_OPEN", "SQL_TEXT", "AS", "DIM", "PLUS_EQ", "MINUS_EQ", "STAR_EQ",
  "SLASH_EQ", "EXCLUDING", "INTERSECTING", "IF", "CONSIDER_IF", "THEN",
  "ELSE", "CONSIDER_ELSE", "END", "END_CONSIDER", "PRINT", "TRUE", "FALSE",
  "NOTHING", "UNKNOWN_VALUE", "AND", "OR", "NOT", "TRY", "WITH", "NEW",
  "SPAWN", "FOR", "TO", "STEP", "DO", "UNTIL", "IN", "EACH", "WHILE",
  "CONSIDER", "BREAK", "CONTINUE", "FUNCTION", "RETURN", "GOTO", "GOSUB",
  "WATCH", "UNWATCH", "WAIT", "WITHOUT", "WATCHERS", "ON", "NEXT", "STOP",
  "ERROR_VALUE", "MODIFIER", "PROGRAM", "LIBRARY", "LOAD", "USE", "EXPORT",
  "OP_EQ", "OP_NE", "OP_GT", "OP_LT", "OP_GE", "OP_LE", "OP_NGT", "OP_NLT",
  "OP_NGE", "OP_NLE", "PLUS", "MINUS", "STAR", "SLASH", "LPAREN", "RPAREN",
  "LBRACKET", "RBRACKET", "LBRACE", "RBRACE", "COMMA", "COLON", "NEWLINE",
  "PATH_LBRACE", "IF_WITHOUT_ELSE", "NO_DOT", "DOT", "$accept", "program",
  "statement_list", "statement", "assignment", "type_lock", "compound_op",
  "lvalue", "variable_name", "comparison_lens", "$@1", "modifier_name",
  "modifier_word", "print_statement", "call_statement",
  "with_lock_statement", "for_end", "for_each_statement",
  "do_loop_statement", "while_statement", "consider_statement",
  "consider_branch_list", "consider_else_opt", "consider_statement_list",
  "consider_body_statement", "function_statement", "modifier_statement",
  "program_statement", "library_statement", "use_statement",
  "modifier_signature", "modifier_context", "watch_statement",
  "unwatch_statement", "wait_statement", "watch_target_list",
  "server_statement", "@2", "@3", "shape_block", "shape_body",
  "shape_field", "gsql_block", "window_block", "window_item_list",
  "window_item", "server_item_list", "server_item", "server_string_list",
  "watch_target_path", "without_watchers_statement", "on_error_statement",
  "error_statement", "return_statement", "label_statement",
  "goto_statement", "gosub_statement", "break_statement",
  "continue_statement", "if_statement", "if_block_tail", "if_inline_tail",
  "inline_statement", "expression", "conditional_expression",
  "or_expression", "and_expression", "not_expression",
  "comparison_expression", "set_expression", "additive_expression",
  "multiplicative_expression", "unary_expression", "postfix_expression",
  "comparison_operator", "primary", "record_literal", "ident_suffix",
  "ident_dot_suffix", "duration_terms", "argument_list_opt",
  "argument_list", "array_argument_list", "parameter_list_opt",
  "parameter_default", "parameter_list", "field_name", "projection_names",
  "dot_field_name", "record_field_list", "field_policy",
  "optional_newlines", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-640)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-1)

#define yytable_value_is_error(Yyn) \
  0

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
    -640,    76,  1543,  -640,    51,   -45,   166,   219,   231,   282,
    -640,   946,  -640,   838,   946,   325,   110,   198,   946,   946,
     338,   348,   342,   946,    88,    88,    83,   946,   315,   306,
      69,  -640,  1018,   259,   428,   432,   275,   421,   431,  -640,
    -640,   297,    64,   389,   400,   406,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,   410,  -640,   418,   423,  -640,
    -640,  -640,  -640,  -640,   424,   430,   433,   438,   439,   440,
     441,   442,  -640,   436,   946,   946,   451,   453,   466,   446,
     540,  -640,  -640,   459,  1106,  -640,  -640,  -640,  -640,  -640,
    1034,   946,  1122,   543,   462,  -640,  1106,   946,  -640,  -640,
    4072,    10,   526,  -640,   105,   519,  -640,  -640,   598,   360,
     387,  -640,   133,  -640,  -640,   554,   494,  -640,  -640,   474,
     192,   557,  -640,   469,   473,  -640,  -640,   484,   485,  -640,
    -640,  -640,   491,    88,  -640,   364,   471,  -640,   946,   487,
     212,   163,  4140,  -640,  -640,  -640,  -640,  -640,   292,  -640,
     536,   496,   492,   274,  -640,   581,  -640,   259,  -640,  -640,
    -640,  -640,  -640,  -640,   946,   946,  -640,  3800,   946,   434,
     583,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  3392,  -640,   502,   501,   507,  3460,
    3528,   593,  -640,  -640,   946,  -640,  -640,  -640,   295,   512,
     513,  -640,   514,   741,  1198,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,   946,  3868,  -640,  3305,  1034,  1034,
    1034,  1106,  1106,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,   635,  1106,  1106,  1106,  1106,  1106,   946,
    4072,  3936,   599,   946,   946,   946,   946,   603,   583,    -7,
    1406,  -640,   578,   605,   605,    88,   256,    88,  -640,   606,
     569,  -640,  -640,  -640,    87,  -640,   116,  -640,   527,   605,
    -640,   610,   605,  -640,   611,   617,   618,   573,  -640,   236,
     616,   538,   539,  -640,  -640,   946,   946,   541,   558,   545,
    -640,   535,   131,  -640,   281,  -640,   946,  -640,   542,   289,
     544,   300,   179,  1338,   546,   547,   946,  -640,  -640,  -640,
    -640,  -640,   549,  -640,   555,   552,   548,   560,   563,  -640,
    -640,   561,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,   556,   106,   519,  -640,   360,   360,  1106,   454,
     387,   387,  -640,  -640,   288,   393,  -640,   570,   571,  -640,
    -640,  -640,   572,   567,   619,   620,    41,   946,   659,   583,
     946,  1611,   946,   383,   154,   577,   574,   594,   302,   588,
     471,  1679,  -640,   946,  1747,  -640,  -640,  -640,  -640,   946,
     596,  -640,   591,   602,  1815,   653,  -640,  -640,   610,  -640,
     946,   595,   946,   946,  -640,  -640,   483,   946,   686,  -640,
     946,   946,   600,  -640,  -640,  -640,    46,  -640,   601,   678,
     689,   693,   342,  -640,  -640,  -640,   160,  -640,  -640,   614,
    -640,   308,   340,  -640,   946,   946,  -640,  1475,   583,   676,
    1034,   454,  -640,   946,  -640,  4072,   946,   946,   609,  -640,
     946,   946,   946,   713,   624,   673,   167,   627,   674,   697,
     946,   630,   696,   416,   583,   397,   723,   399,   634,  -640,
     672,  -640,   671,   645,  -640,  -640,   639,   666,   731,   642,
     371,  -640,   650,   651,   652,   654,  -640,   946,   655,  -640,
    -640,  -640,  -640,  1268,    73,   739,  -640,  -640,   719,   657,
     658,   946,   686,   583,  -640,   930,  -640,  -640,   667,   668,
    3232,   730,  -640,  3252,  -640,  -640,   388,  -640,   669,   670,
    -640,  1883,    49,   664,   665,   714,  -640,   946,   946,   756,
    -640,   677,   682,   737,  -640,   683,  -640,  -640,  -640,  -640,
    -640,  -640,   760,   762,  -640,   694,   583,  -640,   157,   583,
    -640,  -640,  1951,   690,   692,  -640,  2019,  -640,   695,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,   675,    94,  -640,
     681,   173,    59,   766,   779,  -640,  -640,   784,   101,   788,
     780,  -640,   702,   710,   117,  -640,  -640,  -640,   946,  -640,
     704,   705,   946,  -640,   706,  -640,  -640,  -640,  2087,   759,
     111,  -640,   946,  -640,  -640,  -640,   946,  1883,   709,   711,
     765,  -640,  -640,   715,  3175,  -640,  -640,  -640,   416,   720,
    2155,   416,   583,   721,  2223,  2291,   750,  -640,  -640,   747,
    2359,  -640,  2427,   946,   498,   812,   813,  -640,  -640,   121,
     686,   946,   946,    61,   724,   815,  3596,  -640,   726,   725,
     728,   821,   732,   800,  -640,   197,   946,  -640,   807,  2495,
    -640,  -640,   808,  2563,  -640,   795,   742,  -640,   743,   744,
    1883,  1883,  1883,   746,  -640,  -640,  -640,   946,  3175,  -640,
    -640,  -640,   754,   755,   758,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,   761,  -640,   763,   764,  -640,
    -640,   767,   768,   769,   770,   774,   783,   789,   790,  -640,
    -640,  -640,   791,  -640,   781,  -640,   801,   799,   793,   796,
     792,   794,  -640,   787,   803,   370,   797,   798,   870,   809,
    -640,  -640,   188,   878,  3664,  -640,  -640,   881,   804,   311,
     140,  -640,   890,  -640,   806,  -640,   893,   946,   583,   811,
     814,   879,  3325,   884,   816,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  1883,  1883,   818,  3175,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    2631,   819,   416,  2699,   820,   822,  -640,  -640,   823,   824,
    3732,   605,   904,  -640,  -640,  -640,   826,   829,  4004,  -640,
     911,   831,   314,   176,   181,   833,  -640,   835,   919,   836,
     221,  -640,   837,   846,   150,  -640,  -640,   848,  -640,   849,
     850,  -640,  1883,  1883,  -640,  -640,  -640,   892,  -640,  -640,
     894,  -640,  -640,  -640,  -640,   852,   321,   845,  -640,  2767,
    -640,   946,   337,   229,   854,  -640,    84,   952,   953,  -640,
    -640,   865,  -640,   956,  -640,  -640,   946,  -640,  1475,  -640,
    1475,   676,  -640,  -640,  -640,  1883,   871,   875,  -640,   882,
      71,   910,  -640,   887,   971,  -640,   978,  -640,   891,   895,
     237,   244,  -640,  2835,   896,   898,  -640,  -640,  -640,  -640,
    -640,  -640,   277,  -640,   900,   583,  -640,   902,  -640,   903,
     317,   984,  -640,  -640,   994,   995,   938,  -640,  -640,   997,
     322,  -640,    16,  2903,  -640,   323,  -640,   998,   909,   912,
     914,   916,   918,  1000,  2971,   920,  -640,  1001,  1011,   923,
    -640,  -640,  -640,  -640,  -640,   925,  1026,  -640,  3039,   937,
     939,  -640,   326,  -640,   941,  3107,  1036,  -640,  -640,  1041,
    -640,  1043,   954,   959,   960,  -640,  -640,  -640
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_int16 yydefact[] =
{
       3,     0,     2,     1,    53,     0,     0,     0,     0,     0,
      36,     0,    54,     0,     0,     0,     0,     0,     0,     0,
     220,   222,     0,   215,     0,     0,     0,     0,     0,     0,
       0,    55,     0,     0,     0,     0,     0,     0,     0,     4,
       5,     0,     0,    49,     0,     0,     9,    13,    15,    14,
      16,    17,    18,    19,    20,     0,    22,     0,     0,    23,
      12,    11,    10,    26,     0,     0,     0,     0,     0,     0,
       0,     0,    35,     0,   318,   318,     0,     0,     0,     0,
     293,    53,   296,     0,     0,   291,   300,   301,   302,   303,
       0,     0,     0,     0,     0,   299,     0,     0,   402,   402,
       0,   310,     0,   246,   248,   250,   252,   254,   256,   259,
     262,   265,   268,   274,   307,   295,     0,    65,    68,     0,
       0,     0,     3,     0,     0,   221,   223,     0,     0,   216,
     218,   219,    53,     0,   203,     0,   150,   147,     0,     0,
       0,     0,     0,   214,    61,    63,    62,    64,   141,    59,
       0,     0,     0,   134,   136,   133,   135,     0,     6,    58,
      45,    46,    47,    48,     0,     0,    56,     0,     0,     0,
     217,     7,     8,    21,    24,    25,    27,    28,    29,    30,
      31,    32,    33,    34,     0,   320,     0,   319,     0,     0,
       0,     0,   157,   316,   318,   270,   255,   247,   271,     0,
       0,   269,     0,     0,     0,   346,   347,   393,   362,   359,
     360,   351,   366,   374,   375,   376,   392,   372,   373,   370,
     371,   357,   355,   381,   361,   352,   390,   364,   365,   353,
     356,   363,   389,   377,   378,   384,   367,   379,   380,   387,
     391,   358,   388,   354,   348,   349,   350,   385,   386,   383,
     368,   369,   382,   292,   318,     0,   297,     0,     0,     0,
       0,     0,     0,   281,   282,   283,   284,   285,   286,   287,
     288,   289,   290,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     3,     0,   324,   324,     0,     0,     0,     3,     0,
     148,     3,   213,   212,     0,   211,     0,   208,   346,   324,
      60,     0,   324,     3,     0,     0,     0,     0,    37,     0,
       0,   346,     0,    52,    38,     0,     0,    42,     0,   346,
     343,     0,     0,   342,     0,    67,     0,    69,     0,     0,
       0,     0,     0,     0,     0,     0,   318,   294,   304,   305,
     403,   322,   402,   308,   402,     0,     0,   314,    53,     3,
     235,    49,   236,   237,   238,   239,   240,   241,   242,   243,
     244,   245,     0,     0,   251,   253,   260,   261,     0,   257,
     263,   264,   266,   267,     0,     0,   344,   346,     0,   277,
     317,    66,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    92,   334,     0,   325,     0,     0,     0,
     151,     0,   204,     0,     0,   210,   209,   206,   207,   318,
       0,   143,     0,     0,     0,   139,   137,   138,     0,    50,
       0,     0,   318,   318,    41,    39,     0,     0,     0,   154,
       0,     0,     0,   402,   321,   174,     0,   168,     0,     0,
       0,   351,   384,   158,   160,   159,     0,   298,   272,     0,
     402,     0,     0,   311,   318,   318,   312,     0,     0,   230,
       0,   258,   275,     0,   278,     0,   318,   318,     0,     3,
       0,     0,     0,     0,     0,     0,     0,     0,    54,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     3,
      54,   149,    54,     0,   142,     3,     0,    54,     0,     0,
       0,    57,     0,     0,     0,     0,    40,   400,     0,   190,
     394,   395,   152,     0,     0,     0,   174,   167,     0,     0,
       0,     0,     0,     0,   273,     0,   306,   309,     0,     0,
       0,    54,   224,     0,   225,   249,     0,   345,     0,     0,
       3,     0,     0,     0,     0,     0,     3,     0,     0,     0,
      87,     0,     0,     0,    94,     0,   326,   329,   330,   331,
     332,   333,     0,     0,   335,   337,     0,     3,   336,     0,
       3,     3,     0,     0,     0,    72,     0,     3,     0,   140,
       3,    51,    70,    71,    44,    43,   401,     0,     0,   190,
     346,     0,     0,     0,     0,   175,   176,     0,     0,     0,
       0,   156,     0,     0,     0,   323,   313,   315,     0,     3,
       0,     0,     0,     3,     0,   276,   279,   280,     0,    54,
      55,    77,     0,     3,     3,     3,     0,     0,     0,     0,
       0,    88,    94,     0,    93,    89,   328,   327,     0,     0,
       0,     0,     0,     0,     0,     0,    54,   145,   205,    54,
       0,   132,     0,     0,     0,     0,     0,   191,   192,     0,
       0,     0,     0,     0,     0,     0,     0,   174,     0,     0,
       0,     0,     0,     0,   163,     0,     0,   161,     0,     0,
     227,   226,     0,     0,   231,    54,     0,    75,     0,     0,
       0,     0,     0,     0,    78,     3,     3,     0,    90,    94,
     124,    95,     0,     0,     0,   100,   102,   104,   103,   105,
      96,   106,   107,   108,   109,     0,   111,     0,     0,   101,
     114,     0,     0,     0,     0,     0,     0,     0,     0,   123,
     338,     3,    54,   341,   339,     3,    54,    54,     0,     0,
      54,    54,   396,     0,   201,     0,     0,     0,     0,     0,
     397,   398,     0,     0,     0,   174,   174,     0,     0,     0,
       0,   172,     0,   174,     0,   169,     0,     0,     0,     0,
       0,    54,     0,    54,     0,    74,    76,     3,    85,    79,
      81,     3,     0,     0,     0,    91,    97,    98,    99,   110,
     112,   113,   115,   116,   117,   118,   119,   120,   121,   122,
       0,     0,     0,     0,     0,     0,   144,   129,     0,     0,
       0,   324,     0,   193,   155,     3,     0,     0,     0,   174,
       0,     0,     0,     0,     0,     0,   177,     0,     0,     0,
       0,   171,     0,     0,     0,   162,     3,     0,     3,     0,
       0,    73,     0,     0,    80,    82,     3,    54,   125,   340,
      54,   126,   146,   131,   130,     0,     0,     0,   202,     0,
     153,     0,     0,     0,     0,   179,     0,     0,     0,   174,
     174,     0,     3,     0,   170,   166,     0,   164,     0,   228,
       0,   230,   232,    86,    83,     0,     0,     0,   190,     0,
       0,    54,   399,     0,     0,   174,     0,   178,     0,     0,
       0,     0,   180,     0,     0,     0,   229,   234,   233,    84,
     127,   128,     0,   190,     0,     0,     3,     0,   174,     0,
       0,     0,   182,   185,     0,     0,    54,   173,   165,     0,
       0,     3,     0,     0,   200,     0,   183,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     3,    54,     0,     0,
     174,   186,   181,   189,   199,     0,    54,     3,     0,     0,
       0,   187,     0,   198,     0,     0,    54,   194,   184,     0,
     196,    54,     0,     0,     0,   195,   188,   197
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -640,  -640,   -61,  -640,  -240,  -282,   888,  -640,    -2,   955,
    -640,  -640,   913,  -239,  -230,  -618,  -633,  -614,  -613,  -611,
    -609,  -640,  -640,  -571,  -640,  -336,  -608,  -605,  -602,  -229,
     907,   632,  -601,  -599,  -596,  -119,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -595,  -505,  -640,  -591,  -640,  -640,   772,
    -587,  -207,  -203,  -199,  -585,  -187,  -183,  -178,  -177,  -582,
    -407,   182,  -511,    33,   607,   827,   817,   -85,  -640,  -259,
     246,   235,   -71,   980,   805,  -640,   735,  -640,  -640,  -640,
     -37,  -312,  -640,  -275,  -639,  -640,   559,  -640,   -89,  -188,
    -522,   -96
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
       0,     1,     2,    40,    41,   328,   168,    42,   101,   169,
     320,   148,   149,    44,    45,    46,   631,    47,    48,    49,
      50,   403,   492,   644,   720,    51,    52,    53,    54,    55,
     150,   422,    56,    57,    58,   135,    59,   599,   519,    60,
     343,   455,    61,    62,   524,   606,   598,   668,   755,   136,
      63,    64,    65,    66,    67,    68,    69,    70,    71,    72,
     542,   544,   372,   185,   103,   104,   105,   106,   107,   108,
     109,   110,   111,   112,   274,   113,   114,   256,   466,   115,
     186,   187,   352,   405,   574,   406,   332,   385,   333,   334,
     518,   203
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      43,   339,   341,   204,   704,   196,   396,   454,   669,   740,
     613,   253,   743,   195,   296,   379,   354,   360,   362,   407,
     955,   608,   130,   131,   134,   201,   715,   363,   364,   620,
     716,   717,   624,   718,   420,   719,   722,   423,   188,   723,
     397,    75,   724,   726,   102,   727,   117,   118,   728,   729,
     365,   123,   124,   253,   366,    73,   129,   730,   367,   734,
     137,   290,   739,   673,   674,   143,   762,   788,   789,   790,
     368,   708,   159,   140,   369,   924,     3,   602,   323,   370,
     371,   160,   161,   162,   163,   398,   399,   132,   482,   525,
     715,   415,    81,   632,   716,   717,   254,   718,   664,   719,
     722,   603,   675,   723,   763,   602,   724,   726,   255,   727,
     956,    12,   728,   729,   120,    81,    12,   486,   510,   471,
     417,   730,   665,   734,   197,   664,   739,   906,   258,   681,
     202,   134,   470,   483,   141,   604,   164,    74,   795,    12,
     526,   259,   259,   633,   602,   676,    31,   764,   759,   758,
     416,    31,   165,   677,   166,   765,   666,   344,   121,   854,
     855,   546,   167,   604,   925,   926,   357,   605,   838,   133,
      76,   300,   770,   859,    31,   375,   408,   715,   907,   418,
     602,   716,   717,   666,   718,   602,   719,   722,   667,   686,
     723,   386,   389,   724,   726,   605,   727,   318,   319,   728,
     729,   324,   604,   440,   877,   697,   382,   383,   730,   878,
     734,   687,   575,   739,   558,   667,   302,   355,   306,   893,
     894,   279,   886,    77,   441,   602,   493,   307,   280,   651,
     401,   281,   531,   602,   605,    78,   351,   411,   604,   285,
     414,   602,   303,   604,   887,   671,   532,   494,   602,   883,
     652,   614,   424,   533,   456,   361,   461,   904,   462,   559,
     833,   834,   919,   144,   286,   934,   672,   304,   840,   777,
     605,   849,   935,   449,   828,   605,   305,   450,   314,   153,
     154,   664,   829,   604,   287,   288,    79,   145,    43,   315,
     778,   604,   122,   134,   649,   134,   144,   653,   467,   604,
     360,   362,   146,   360,   362,   939,   604,   922,   721,   459,
     363,   364,   384,   363,   364,   605,   391,   392,   393,   394,
     145,   602,   147,   605,   873,   429,   664,   602,   430,   119,
     602,   605,   940,   365,   345,   146,   365,   366,   605,   666,
     366,   367,   125,   409,   367,   947,   127,   523,   297,   128,
     953,   958,   126,   368,   979,   147,   368,   369,   434,   435,
     369,   138,   370,   371,   535,   370,   371,   139,   442,   444,
     744,   667,   721,   443,   910,   911,   446,   472,   309,   604,
     473,   443,   503,   279,   666,   604,   547,   448,   604,   498,
     280,   158,   443,   281,   297,   512,   513,   536,   837,    43,
     930,   876,   350,   443,   712,   713,   443,   490,   899,    43,
     491,   605,    43,   443,   714,   725,   667,   605,   551,   566,
     605,   567,    43,   945,   903,   155,   156,   538,   539,   443,
     484,   537,   151,   487,   350,   489,   152,   731,   582,   548,
     549,   732,   275,   276,   586,   733,   501,   568,   569,   570,
     571,   160,   161,   162,   163,   972,   297,   735,   298,   721,
     591,   736,   822,   336,   823,    43,   737,   738,   712,   713,
     516,   277,   278,   520,   521,   261,   262,   625,   714,   725,
     336,   916,   170,   917,   474,   475,   514,   515,   769,   628,
     576,   577,   579,   580,   171,   637,   844,   157,   572,   573,
     172,   731,   753,   754,   173,   732,   325,   376,   377,   733,
     380,   381,   174,   552,   553,   554,   650,   175,   176,   654,
     655,   735,   184,   563,   177,   736,   660,   178,   191,   662,
     737,   738,   179,   180,   181,   182,   183,   189,   361,   190,
     192,   361,   360,   362,   193,   194,   867,   199,   200,    43,
     596,   257,   363,   364,   260,   712,   713,   282,   689,   283,
     284,   289,   693,   291,   612,   714,   725,   292,   615,   299,
     293,   294,   700,   701,   702,   365,   832,   295,   311,   366,
      43,   301,   312,   367,    43,   316,   313,   327,   731,   335,
     638,   639,   732,   336,   337,   368,   733,   342,   346,   369,
     347,   348,   402,   390,   370,   371,   159,   395,   735,   404,
     412,   413,   736,   419,   421,   428,   425,   737,   738,   261,
     262,   426,   431,   427,   432,   433,    43,   436,   698,   439,
     437,   438,   866,   457,   464,    43,   445,    99,   447,   463,
     872,   460,    43,   942,   792,   793,   465,   443,    43,    74,
     469,   688,    43,    43,   468,   692,   476,   477,    43,   478,
      43,   479,   480,   485,   495,   699,   496,   481,   508,   703,
     263,   264,   265,   266,   267,   268,   269,   270,   271,   272,
     810,   497,   499,   504,   813,   505,   511,    43,   166,   506,
     517,    43,   528,   529,   522,   527,   752,   530,    43,    43,
      43,   534,   543,   550,   760,   761,    43,   263,   264,   265,
     266,   267,   268,   269,   270,   271,   272,   555,   556,   779,
     557,   560,   562,   561,   564,   565,   852,   578,   581,   583,
     853,   584,   585,   587,   588,   589,   590,   592,   593,   594,
     794,   595,   597,   607,    80,    81,    82,   609,    83,    84,
      85,   610,   611,   621,   616,   617,   626,   627,   634,   635,
     640,   636,   643,   646,   869,   647,   648,   670,   663,    12,
     678,   641,    86,    87,    88,    89,   642,   645,    90,    91,
     361,    92,    93,   679,   657,   888,   658,   890,   680,   661,
      43,    43,   682,    43,   683,   895,   684,   685,   690,   691,
     694,   696,    94,   705,    31,   706,    95,   748,    43,   709,
     843,    43,   707,   749,   741,   745,   756,   757,   766,   767,
     771,   913,   773,   772,    96,   774,   775,    97,   776,    98,
     349,    99,   780,   782,   784,   350,   785,   786,   787,   100,
     791,    80,    81,    82,   811,    83,    84,    85,   796,   797,
      43,    43,   798,   812,   814,   799,   815,   800,   801,   818,
     819,   802,   803,   804,   805,   943,    12,    43,   806,    86,
      87,    88,    89,   820,   826,    90,    91,   807,    92,    93,
     954,   116,   830,   808,   809,   835,    43,   816,    43,   821,
     817,   824,   825,    43,   839,   968,   827,   842,   836,    94,
     841,    31,   847,    95,   902,   845,   975,   850,   846,   868,
     851,    43,   856,   858,   861,   874,   862,   863,   864,   915,
     870,    96,   871,   881,    97,   875,    98,   879,    99,   880,
     882,   884,   900,    80,    81,    82,   100,    83,    84,    85,
     885,    43,   889,   891,   892,   896,   898,   897,   905,    80,
      81,    82,    43,    83,    84,    85,   908,   909,    12,   912,
     914,    86,    87,    88,    89,   920,    43,    90,    91,   921,
      92,    93,   927,    43,    12,   929,   923,    86,    87,    88,
      89,   928,   931,    90,    91,   932,    92,    93,   948,   933,
     937,    94,   938,    31,   941,    95,   944,   946,   949,   950,
     951,   952,   959,   960,   965,   969,   961,    94,   962,    31,
     963,    95,   964,    96,   967,   970,    97,   971,    98,   973,
      99,    80,    81,    82,   350,    83,    84,    85,   100,    96,
     974,   977,    97,   978,    98,   980,    99,    80,    81,    82,
     982,    83,    84,    85,   100,   983,    12,   984,   985,    86,
      87,    88,    89,   986,   987,    90,    91,   326,    92,    93,
     509,   310,    12,   273,   317,    86,    87,    88,    89,   410,
       0,    90,   198,   918,    92,    93,   374,   545,   378,    94,
     458,    31,   601,    95,     0,   373,     0,     0,     0,     0,
       0,     0,     0,     0,     0,    94,     0,    31,     0,    95,
       0,    96,     0,     0,    97,     0,    98,     0,    99,    80,
      81,    82,     0,    83,    84,    85,   142,    96,     0,     0,
      97,     0,    98,     0,    99,    80,    81,    82,     0,    83,
       0,    85,   100,     0,    12,     0,     0,    86,    87,    88,
      89,     0,     0,     0,     0,     0,    92,    93,     0,     0,
      12,     0,     0,    86,    87,    88,    89,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,    94,     0,    31,
       0,    95,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    94,     0,    31,     0,    95,     0,    96,
       0,     0,    97,     0,    98,     0,    99,     0,     0,     0,
       0,     0,   329,   330,   100,     0,     0,     0,    97,     0,
      98,     0,    99,   206,   207,     0,     0,     0,     0,     0,
     100,   208,     0,   209,   210,     0,   211,     0,   212,   213,
     214,   215,   216,   217,   218,   219,   220,   221,   222,   223,
     224,   225,   226,   227,   228,   229,   230,   231,   232,   233,
     234,   235,   236,   237,   238,   239,   240,     0,   241,   242,
     243,   244,   245,   246,   247,   248,   249,   250,   251,   252,
       0,     0,   600,   330,     0,     0,     0,     0,     0,     0,
       0,     0,     0,   206,   207,     0,     0,     0,     0,   353,
       0,   208,   350,   209,   210,     0,   211,     0,   212,   213,
     214,   215,   216,   217,   218,   219,   220,   221,   222,   223,
     224,   225,   226,   227,   228,   229,   230,   231,   232,   233,
     234,   235,   236,   237,   238,   239,   240,     0,   241,   242,
     243,   244,   245,   246,   247,   248,   249,   250,   251,   252,
       0,     0,   205,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,   206,   207,     0,     0,     0,     0,     0,
       0,   208,   350,   209,   210,     0,   451,     0,   212,   213,
     214,   215,   216,   217,   218,   219,   220,   221,   222,   223,
     224,   225,   226,   227,   228,   229,   230,   231,   232,   233,
     234,   452,   236,   237,   238,   239,   240,     0,   241,   242,
     243,   244,   245,   246,   247,   248,   249,   250,   251,   252,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,   453,     0,    12,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,   400,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     0,     4,
       0,     0,     5,     0,     0,     6,     7,     8,     9,     0,
       0,    10,     0,     0,     0,     0,     0,     0,    11,     0,
      39,   540,     0,   541,     0,    13,     0,     0,     0,     0,
       0,     0,     0,    14,    15,     0,     0,    16,     0,     0,
      17,     0,     0,     0,    18,    19,    20,    21,    22,    23,
      24,    25,    26,    27,    28,    29,     0,    30,    31,     0,
      32,    33,    34,    35,    36,    37,    38,     4,     0,     0,
       5,     0,     0,     6,     7,     8,     9,     0,     0,    10,
       0,     0,     0,     0,     0,     0,    11,     0,     0,    39,
       0,    12,     0,    13,     0,     0,     0,     0,     0,     0,
       0,    14,    15,     0,     0,    16,     0,     0,    17,     0,
       0,     0,    18,    19,    20,    21,    22,    23,    24,    25,
      26,    27,    28,    29,     0,    30,    31,     0,    32,    33,
      34,    35,    36,    37,    38,     4,     0,     0,     5,     0,
       0,     6,     7,     8,     9,     0,     0,    10,     0,     0,
       0,     0,     0,     0,    11,     0,     0,    39,     0,   488,
       0,    13,     0,     0,     0,     0,     0,     0,     0,    14,
      15,     0,     0,    16,     0,     0,    17,     0,     0,     0,
      18,    19,    20,    21,    22,    23,    24,    25,    26,    27,
      28,    29,     0,    30,    31,     0,    32,    33,    34,    35,
      36,    37,    38,     4,     0,     0,     5,     0,     0,     6,
       7,     8,     9,     0,     0,    10,     0,     0,     0,     0,
       0,     0,    11,     0,     0,    39,     0,   500,     0,    13,
       0,     0,     0,     0,     0,     0,     0,    14,    15,     0,
       0,    16,     0,     0,    17,     0,     0,     0,    18,    19,
      20,    21,    22,    23,    24,    25,    26,    27,    28,    29,
       0,    30,    31,     0,    32,    33,    34,    35,    36,    37,
      38,     4,     0,     0,     5,     0,     0,     6,     7,     8,
       9,     0,     0,    10,     0,     0,     0,     0,     0,     0,
      11,     0,     0,    39,     0,   502,     0,    13,     0,     0,
       0,     0,     0,     0,     0,    14,    15,     0,     0,    16,
       0,     0,    17,     0,     0,     0,    18,    19,    20,    21,
      22,    23,    24,    25,    26,    27,    28,    29,     0,    30,
      31,     0,    32,    33,    34,    35,    36,    37,    38,     4,
       0,     0,     5,     0,     0,     6,     7,     8,     9,     0,
       0,    10,     0,     0,     0,     0,     0,     0,    11,     0,
       0,    39,     0,   507,     0,    13,     0,     0,     0,     0,
       0,     0,     0,    14,    15,     0,     0,    16,     0,     0,
      17,     0,     0,     0,    18,    19,    20,    21,    22,    23,
      24,    25,    26,    27,    28,    29,     0,    30,    31,     0,
      32,    33,    34,    35,    36,    37,    38,     4,     0,     0,
       5,     0,     0,     6,     7,     8,     9,     0,     0,    10,
       0,     0,     0,     0,     0,     0,    11,     0,     0,    39,
       0,   629,     0,    13,     0,     0,     0,     0,     0,     0,
       0,    14,    15,     0,     0,    16,     0,     0,    17,     0,
       0,     0,    18,    19,    20,    21,    22,    23,    24,    25,
      26,    27,    28,    29,     0,    30,   630,     0,    32,    33,
      34,    35,    36,    37,    38,     4,     0,     0,     5,     0,
       0,     6,     7,     8,     9,     0,     0,    10,     0,     0,
       0,     0,     0,     0,    11,     0,     0,    39,     0,   656,
       0,    13,     0,     0,     0,     0,     0,     0,     0,    14,
      15,     0,     0,    16,     0,     0,    17,     0,     0,     0,
      18,    19,    20,    21,    22,    23,    24,    25,    26,    27,
      28,    29,     0,    30,    31,     0,    32,    33,    34,    35,
      36,    37,    38,     4,     0,     0,     5,     0,     0,     6,
       7,     8,     9,     0,     0,    10,     0,     0,     0,     0,
       0,     0,    11,     0,     0,    39,     0,   659,     0,    13,
       0,     0,     0,     0,     0,     0,     0,    14,    15,     0,
       0,    16,     0,     0,    17,     0,     0,     0,    18,    19,
      20,    21,    22,    23,    24,    25,    26,    27,    28,    29,
       0,    30,    31,     0,    32,    33,    34,    35,    36,    37,
      38,     4,     0,     0,     5,     0,     0,     6,     7,     8,
       9,     0,     0,    10,     0,     0,     0,     0,     0,     0,
      11,     0,     0,    39,     0,   695,     0,    13,     0,     0,
       0,     0,     0,     0,     0,    14,    15,     0,     0,    16,
       0,     0,    17,     0,     0,     0,    18,    19,    20,    21,
      22,    23,    24,    25,    26,    27,    28,    29,     0,    30,
      31,     0,    32,    33,    34,    35,    36,    37,    38,     4,
       0,     0,     5,     0,     0,     6,     7,     8,     9,     0,
       0,    10,     0,     0,     0,     0,     0,     0,    11,     0,
       0,    39,     0,   742,     0,    13,     0,     0,     0,     0,
       0,     0,     0,    14,    15,     0,     0,    16,     0,     0,
      17,     0,     0,     0,    18,    19,    20,    21,    22,    23,
      24,    25,    26,    27,    28,    29,     0,    30,    31,     0,
      32,    33,    34,    35,    36,    37,    38,     4,     0,     0,
       5,     0,     0,     6,     7,     8,     9,     0,     0,    10,
       0,     0,     0,     0,     0,     0,    11,     0,     0,    39,
       0,   746,     0,    13,     0,     0,     0,     0,     0,     0,
       0,    14,    15,     0,     0,    16,     0,     0,    17,     0,
       0,     0,    18,    19,    20,    21,    22,    23,    24,    25,
      26,    27,    28,    29,     0,    30,    31,     0,    32,    33,
      34,    35,    36,    37,    38,     4,     0,     0,     5,     0,
       0,     6,     7,     8,     9,     0,     0,    10,     0,     0,
       0,     0,     0,     0,    11,     0,     0,    39,     0,   747,
       0,    13,     0,     0,     0,     0,     0,     0,     0,    14,
      15,     0,     0,    16,     0,     0,    17,     0,     0,     0,
      18,    19,    20,    21,    22,    23,    24,    25,    26,    27,
      28,    29,     0,    30,    31,     0,    32,    33,    34,    35,
      36,    37,    38,     4,     0,     0,     5,     0,     0,     6,
       7,     8,     9,     0,     0,    10,     0,     0,     0,     0,
       0,     0,    11,     0,     0,    39,     0,   750,     0,    13,
       0,     0,     0,     0,     0,     0,     0,    14,    15,     0,
       0,    16,     0,     0,    17,     0,     0,     0,    18,    19,
      20,    21,    22,    23,    24,    25,    26,    27,    28,    29,
       0,    30,    31,     0,    32,    33,    34,    35,    36,    37,
      38,     4,     0,     0,     5,     0,     0,     6,     7,     8,
       9,     0,     0,    10,     0,     0,     0,     0,     0,     0,
      11,     0,     0,    39,     0,   751,     0,    13,     0,     0,
       0,     0,     0,     0,     0,    14,    15,     0,     0,    16,
       0,     0,    17,     0,     0,     0,    18,    19,    20,    21,
      22,    23,    24,    25,    26,    27,    28,    29,     0,    30,
      31,     0,    32,    33,    34,    35,    36,    37,    38,     4,
       0,     0,     5,     0,     0,     6,     7,     8,     9,     0,
       0,    10,     0,     0,     0,     0,     0,     0,    11,     0,
       0,    39,     0,   781,     0,    13,     0,     0,     0,     0,
       0,     0,     0,    14,    15,     0,     0,    16,     0,     0,
      17,     0,     0,     0,    18,    19,    20,    21,    22,    23,
      24,    25,    26,    27,    28,    29,     0,    30,    31,     0,
      32,    33,    34,    35,    36,    37,    38,     4,     0,     0,
       5,     0,     0,     6,     7,     8,     9,     0,     0,    10,
       0,     0,     0,     0,     0,     0,    11,     0,     0,    39,
       0,   783,     0,    13,     0,     0,     0,     0,     0,     0,
       0,    14,    15,     0,     0,    16,     0,     0,    17,     0,
       0,     0,    18,    19,    20,    21,    22,    23,    24,    25,
      26,    27,    28,    29,     0,    30,    31,     0,    32,    33,
      34,    35,    36,    37,    38,     4,     0,     0,     5,     0,
       0,     6,     7,     8,     9,     0,     0,    10,     0,     0,
       0,     0,     0,     0,    11,     0,     0,    39,     0,   857,
       0,    13,     0,     0,     0,     0,     0,     0,     0,    14,
      15,     0,     0,    16,     0,     0,    17,     0,     0,     0,
      18,    19,    20,    21,    22,    23,    24,    25,    26,    27,
      28,    29,     0,    30,    31,     0,    32,    33,    34,    35,
      36,    37,    38,     4,     0,     0,     5,     0,     0,     6,
       7,     8,     9,     0,     0,    10,     0,     0,     0,     0,
       0,     0,    11,     0,     0,    39,     0,   860,     0,    13,
       0,     0,     0,     0,     0,     0,     0,    14,    15,     0,
       0,    16,     0,     0,    17,     0,     0,     0,    18,    19,
      20,    21,    22,    23,    24,    25,    26,    27,    28,    29,
       0,    30,    31,     0,    32,    33,    34,    35,    36,    37,
      38,     4,     0,     0,     5,     0,     0,     6,     7,     8,
       9,     0,     0,    10,     0,     0,     0,     0,     0,     0,
      11,     0,     0,    39,     0,   901,     0,    13,     0,     0,
       0,     0,     0,     0,     0,    14,    15,     0,     0,    16,
       0,     0,    17,     0,     0,     0,    18,    19,    20,    21,
      22,    23,    24,    25,    26,    27,    28,    29,     0,    30,
      31,     0,    32,    33,    34,    35,    36,    37,    38,     4,
       0,     0,     5,     0,     0,     6,     7,     8,     9,     0,
       0,    10,     0,     0,     0,     0,     0,     0,    11,     0,
       0,    39,     0,   936,     0,    13,     0,     0,     0,     0,
       0,     0,     0,    14,    15,     0,     0,    16,     0,     0,
      17,     0,     0,     0,    18,    19,    20,    21,    22,    23,
      24,    25,    26,    27,    28,    29,     0,    30,    31,     0,
      32,    33,    34,    35,    36,    37,    38,     4,     0,     0,
       5,     0,     0,     6,     7,     8,     9,     0,     0,    10,
       0,     0,     0,     0,     0,     0,    11,     0,     0,    39,
       0,   957,     0,    13,     0,     0,     0,     0,     0,     0,
       0,    14,    15,     0,     0,    16,     0,     0,    17,     0,
       0,     0,    18,    19,    20,    21,    22,    23,    24,    25,
      26,    27,    28,    29,     0,    30,    31,     0,    32,    33,
      34,    35,    36,    37,    38,     4,     0,     0,     5,     0,
       0,     6,     7,     8,     9,     0,     0,    10,     0,     0,
       0,     0,     0,     0,    11,     0,     0,    39,     0,   966,
       0,    13,     0,     0,     0,     0,     0,     0,     0,    14,
      15,     0,     0,    16,     0,     0,    17,     0,     0,     0,
      18,    19,    20,    21,    22,    23,    24,    25,    26,    27,
      28,    29,     0,    30,    31,     0,    32,    33,    34,    35,
      36,    37,    38,     4,     0,     0,     5,     0,     0,     6,
       7,     8,     9,     0,     0,    10,     0,     0,     0,     0,
       0,     0,    11,     0,     0,    39,     0,   976,     0,    13,
       0,     0,     0,     0,     0,     0,     0,    14,    15,     0,
       0,    16,     0,     0,    17,     0,     0,     0,    18,    19,
      20,    21,    22,    23,    24,    25,    26,    27,    28,    29,
       0,    30,    31,     0,    32,    33,    34,    35,    36,    37,
      38,     4,     0,     0,     5,     0,     0,     6,     7,     8,
       9,     0,     0,    10,     0,     0,     0,     0,     0,     0,
      11,     0,     0,    39,     0,   981,     0,    13,     0,     0,
       0,     0,     0,     0,     0,    14,    15,     0,     0,    16,
       0,     0,    17,     0,     0,     0,    18,    19,    20,    21,
      22,    23,    24,    25,    26,    27,    28,    29,     0,    30,
      31,     0,    32,    33,    34,    35,    36,    37,    38,   358,
       0,     0,     5,     0,     0,     6,     0,     0,     0,     0,
       0,   710,     0,     0,     0,     0,     0,     0,    11,     0,
       0,    39,     0,    12,     0,    13,     0,     0,     0,     0,
       0,     0,     0,    14,    15,     0,     0,    16,     0,     0,
      17,     0,     0,     0,    18,    19,    20,    21,    22,    23,
      24,    25,    26,    27,    28,    29,   358,    30,    31,     5,
      32,    33,    34,    35,    36,    37,    38,     0,     0,     0,
       0,     0,     0,     0,     0,   618,   358,     0,     0,     5,
      12,     0,    13,     0,     0,     0,     0,     0,     0,   711,
      14,     0,     0,     0,     0,   622,     0,     0,     0,     0,
      12,     0,    13,    20,    21,     0,    23,    24,    25,     0,
      14,     0,     0,     0,    30,    31,     0,    32,     0,     0,
       0,    36,    37,    20,    21,     0,    23,    24,    25,   358,
       0,     0,     5,     0,    30,    31,     0,    32,     0,     0,
       0,    36,    37,     0,     0,     0,   619,     0,     0,   358,
       0,     0,     5,    12,     0,    13,     0,     0,     0,     0,
       0,     0,     0,    14,     0,     0,   623,     0,     0,     0,
       0,     0,     0,    12,     0,    13,    20,    21,     0,    23,
      24,    25,     0,    14,     0,     0,     0,    30,    31,     0,
      32,     0,     0,     0,    36,    37,    20,    21,     0,    23,
      24,    25,     0,     0,     0,     0,     0,    30,    31,     0,
      32,     0,     0,     0,    36,    37,   329,   330,     0,   359,
       0,     0,     0,     0,     0,     0,     0,   206,   207,     0,
       0,     0,     0,     0,     0,   208,     0,   209,   210,   848,
     211,     0,   212,   213,   214,   215,   216,   217,   218,   219,
     220,   221,   222,   223,   224,   225,   226,   227,   228,   229,
     230,   231,   232,   233,   234,   235,   236,   237,   238,   239,
     240,     0,   241,   242,   243,   244,   245,   246,   247,   248,
     249,   250,   251,   252,   329,   330,     0,     0,     0,     0,
       0,     0,     0,     0,     0,   206,   207,     0,     0,   331,
       0,     0,     0,   208,     0,   209,   210,     0,   211,     0,
     212,   213,   214,   215,   216,   217,   218,   219,   220,   221,
     222,   223,   224,   225,   226,   227,   228,   229,   230,   231,
     232,   233,   234,   235,   236,   237,   238,   239,   240,     0,
     241,   242,   243,   244,   245,   246,   247,   248,   249,   250,
     251,   252,   329,   330,     0,     0,     0,     0,     0,     0,
       0,     0,     0,   206,   207,     0,     0,   338,     0,     0,
       0,   208,     0,   209,   210,     0,   211,     0,   212,   213,
     214,   215,   216,   217,   218,   219,   220,   221,   222,   223,
     224,   225,   226,   227,   228,   229,   230,   231,   232,   233,
     234,   235,   236,   237,   238,   239,   240,     0,   241,   242,
     243,   244,   245,   246,   247,   248,   249,   250,   251,   252,
     329,   330,     0,     0,     0,     0,     0,     0,     0,     0,
       0,   206,   207,     0,     0,   340,     0,     0,     0,   208,
       0,   209,   210,     0,   211,     0,   212,   213,   214,   215,
     216,   217,   218,   219,   220,   221,   222,   223,   224,   225,
     226,   227,   228,   229,   230,   231,   232,   233,   234,   235,
     236,   237,   238,   239,   240,     0,   241,   242,   243,   244,
     245,   246,   247,   248,   249,   250,   251,   252,   329,   330,
       0,     0,     0,     0,     0,     0,     0,     0,     0,   206,
     207,     0,     0,   768,     0,     0,     0,   208,     0,   209,
     210,     0,   211,     0,   212,   213,   214,   215,   216,   217,
     218,   219,   220,   221,   222,   223,   224,   225,   226,   227,
     228,   229,   230,   231,   232,   233,   234,   235,   236,   237,
     238,   239,   240,     0,   241,   242,   243,   244,   245,   246,
     247,   248,   249,   250,   251,   252,   329,   330,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   206,   207,     0,
       0,   831,     0,     0,     0,   208,     0,   209,   210,     0,
     211,     0,   212,   213,   214,   215,   216,   217,   218,   219,
     220,   221,   222,   223,   224,   225,   226,   227,   228,   229,
     230,   231,   232,   233,   234,   235,   236,   237,   238,   239,
     240,     0,   241,   242,   243,   244,   245,   246,   247,   248,
     249,   250,   251,   252,   321,     0,     0,   322,     0,     0,
       0,     0,     0,     0,     0,   206,   207,     0,     0,   865,
       0,     0,     0,   208,     0,   209,   210,     0,   211,     0,
     212,   213,   214,   215,   216,   217,   218,   219,   220,   221,
     222,   223,   224,   225,   226,   227,   228,   229,   230,   231,
     232,   233,   234,   235,   236,   237,   238,   239,   240,     0,
     241,   242,   243,   244,   245,   246,   247,   248,   249,   250,
     251,   252,   205,     0,     0,   356,     0,     0,     0,     0,
       0,     0,     0,   206,   207,     0,     0,     0,     0,     0,
       0,   208,     0,   209,   210,     0,   211,     0,   212,   213,
     214,   215,   216,   217,   218,   219,   220,   221,   222,   223,
     224,   225,   226,   227,   228,   229,   230,   231,   232,   233,
     234,   235,   236,   237,   238,   239,   240,     0,   241,   242,
     243,   244,   245,   246,   247,   248,   249,   250,   251,   252,
     387,     0,     0,   388,     0,     0,     0,     0,     0,     0,
       0,   206,   207,     0,     0,     0,     0,     0,     0,   208,
       0,   209,   210,     0,   211,     0,   212,   213,   214,   215,
     216,   217,   218,   219,   220,   221,   222,   223,   224,   225,
     226,   227,   228,   229,   230,   231,   232,   233,   234,   235,
     236,   237,   238,   239,   240,     0,   241,   242,   243,   244,
     245,   246,   247,   248,   249,   250,   251,   252,   329,   330,
       0,     0,     0,     0,     0,     0,     0,     0,     0,   206,
     207,     0,     0,     0,     0,     0,     0,   208,     0,   209,
     210,     0,   211,     0,   212,   213,   214,   215,   216,   217,
     218,   219,   220,   221,   222,   223,   224,   225,   226,   227,
     228,   229,   230,   231,   232,   233,   234,   235,   236,   237,
     238,   239,   240,     0,   241,   242,   243,   244,   245,   246,
     247,   248,   249,   250,   251,   252,   205,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   206,   207,     0,
       0,     0,     0,     0,     0,   208,     0,   209,   210,     0,
     211,     0,   212,   213,   214,   215,   216,   217,   218,   219,
     220,   221,   222,   223,   224,   225,   226,   227,   228,   229,
     230,   231,   232,   233,   234,   235,   236,   237,   238,   239,
     240,     0,   241,   242,   243,   244,   245,   246,   247,   248,
     249,   250,   251,   252,   308,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,   206,   207,     0,     0,     0,
       0,     0,     0,   208,     0,   209,   210,     0,   211,     0,
     212,   213,   214,   215,   216,   217,   218,   219,   220,   221,
     222,   223,   224,   225,   226,   227,   228,   229,   230,   231,
     232,   233,   234,   235,   236,   237,   238,   239,   240,     0,
     241,   242,   243,   244,   245,   246,   247,   248,   249,   250,
     251,   252
};

static const yytype_int16 yycheck[] =
{
       2,   189,   190,    99,   637,    90,   288,   343,   599,   648,
     532,   100,   651,    84,   133,   274,   204,   257,   257,   294,
       4,   526,    24,    25,    26,    96,   644,   257,   257,   540,
     644,   644,   543,   644,   309,   644,   644,   312,    75,   644,
      47,    86,   644,   644,    11,   644,    13,    14,   644,   644,
     257,    18,    19,   142,   257,     4,    23,   644,   257,   644,
      27,   122,   644,     4,     5,    32,     5,   700,   701,   702,
     257,   642,     8,     4,   257,     4,     0,     4,   167,   257,
     257,    17,    18,    19,    20,    92,    93,     4,    47,    43,
     708,     4,     4,    44,   708,   708,    86,   708,     4,   708,
     708,    28,    43,   708,    43,     4,   708,   708,    98,   708,
      94,    28,   708,   708,     4,     4,    28,   399,   430,   378,
       4,   708,    28,   708,    91,     4,   708,    43,    23,    28,
      97,   133,    26,    92,    65,    62,    72,    86,   709,    28,
      94,    36,    36,    94,     4,    86,    63,    86,   670,    28,
      63,    63,    88,    94,    90,    94,    62,   194,    48,   792,
     793,   473,    98,    62,    93,    94,   255,    94,    28,    86,
       4,   138,   677,   812,    63,   260,   295,   795,    94,    63,
       4,   795,   795,    62,   795,     4,   795,   795,    94,    72,
     795,   280,   281,   795,   795,    94,   795,   164,   165,   795,
     795,   168,    62,    72,    28,    94,   277,   278,   795,    28,
     795,    94,   494,   795,    47,    94,     4,   254,    55,   852,
     853,    88,    72,     4,    93,     4,    72,    64,    95,    72,
     291,    98,    72,     4,    94,     4,   203,   298,    62,    47,
     301,     4,    30,    62,    94,    72,    86,    93,     4,    28,
      93,   533,   313,    93,   343,   257,   352,    28,   354,    92,
     765,   766,   895,     4,    72,    28,    93,    55,   773,    72,
      94,   782,    28,    94,    86,    94,    64,    98,     4,     4,
       5,     4,    94,    62,    92,    93,     4,    28,   290,    15,
      93,    62,    94,   295,   576,   297,     4,   579,   359,    62,
     540,   540,    43,   543,   543,    28,    62,   898,   644,   346,
     540,   540,   279,   543,   543,    94,   283,   284,   285,   286,
      28,     4,    63,    94,   829,    89,     4,     4,    92,     4,
       4,    94,   923,   540,    39,    43,   543,   540,    94,    62,
     543,   540,     4,    87,   543,    28,     4,   443,    92,     7,
      28,    28,     4,   540,    28,    63,   543,   540,   325,   326,
     543,    46,   540,   540,   460,   543,   543,    61,    87,   336,
     652,    94,   708,    92,   879,   880,    87,    89,    86,    62,
      92,    92,   419,    88,    62,    62,   475,    87,    62,    87,
      95,    94,    92,    98,    92,   432,   433,    89,    87,   401,
     905,    87,    94,    92,   644,   644,    92,    24,    87,   411,
      27,    94,   414,    92,   644,   644,    94,    94,   479,     3,
      94,     5,   424,   928,    87,     4,     5,   464,   465,    92,
     397,    91,     4,   400,    94,   402,     4,   644,   499,   476,
     477,   644,    82,    83,   505,   644,   413,    31,    32,    33,
      34,    17,    18,    19,    20,   960,    92,   644,    94,   795,
      89,   644,    92,    92,    94,   467,   644,   644,   708,   708,
     437,    84,    85,   440,   441,    21,    22,    89,   708,   708,
      92,   888,    93,   890,    91,    92,     3,     4,   676,   550,
      93,    94,    93,    94,    94,   556,   778,    66,    82,    83,
      94,   708,     4,     5,    94,   708,    72,   261,   262,   708,
     275,   276,    94,   480,   481,   482,   577,    94,    94,   580,
     581,   708,    86,   490,    94,   708,   587,    94,    62,   590,
     708,   708,    94,    94,    94,    94,    94,    86,   540,    86,
      94,   543,   782,   782,     4,    86,   821,     4,    86,   551,
     517,    25,   782,   782,    35,   795,   795,     3,   619,    65,
      86,     4,   623,    94,   531,   795,   795,    94,   535,    98,
      86,    86,   633,   634,   635,   782,   764,    86,    42,   782,
     582,    94,    86,   782,   586,     4,    94,     4,   795,    87,
     557,   558,   795,    92,    87,   782,   795,     4,    86,   782,
      87,    87,    24,     4,   782,   782,     8,     4,   795,     4,
       4,    42,   795,    86,     4,    42,     5,   795,   795,    21,
      22,     4,     6,     5,    86,    86,   628,    86,   630,    94,
      72,    86,   820,    87,    86,   637,    94,    90,    94,    87,
     828,    92,   644,   925,   705,   706,    86,    92,   650,    86,
      94,   618,   654,   655,    93,   622,    86,    86,   660,    87,
     662,    94,    43,     4,    87,   632,    92,    47,    15,   636,
      72,    73,    74,    75,    76,    77,    78,    79,    80,    81,
     741,    87,    94,    87,   745,    94,    91,   689,    90,    87,
       4,   693,    14,     4,    94,    94,   663,     4,   700,   701,
     702,    87,    26,    94,   671,   672,   708,    72,    73,    74,
      75,    76,    77,    78,    79,    80,    81,     4,    94,   686,
      47,    94,    25,    49,    94,    29,   787,     4,    94,    57,
     791,    60,    87,    94,    68,     4,    94,    87,    87,    87,
     707,    87,    87,     4,     3,     4,     5,    28,     7,     8,
       9,    94,    94,    23,    87,    87,    87,    87,    94,    94,
       4,    47,    25,     3,   825,     3,    72,    86,    93,    28,
       4,    94,    31,    32,    33,    34,    94,    94,    37,    38,
     782,    40,    41,     4,    94,   846,    94,   848,     4,    94,
     792,   793,     4,   795,    14,   856,    94,    87,    94,    94,
      94,    42,    61,    94,    63,    94,    65,    57,   810,    94,
     777,   813,    47,    66,    94,    94,     4,     4,    94,     4,
      94,   882,    94,    98,    83,     4,    94,    86,    28,    88,
      89,    90,    25,    25,    39,    94,    94,    94,    94,    98,
      94,     3,     4,     5,    53,     7,     8,     9,    94,    94,
     852,   853,    94,    72,    53,    94,    57,    94,    94,    67,
      66,    94,    94,    94,    94,   926,    28,   869,    94,    31,
      32,    33,    34,    86,     4,    37,    38,    94,    40,    41,
     941,    43,     4,    94,    94,     4,   888,    94,   890,    86,
      94,    94,    94,   895,     4,   956,    87,     4,    94,    61,
      94,    63,    23,    65,   871,    94,   967,    23,    94,     5,
      94,   913,    94,    94,    94,     4,    94,    94,    94,   886,
      94,    83,    93,     4,    86,    94,    88,    94,    90,    94,
      94,    94,    87,     3,     4,     5,    98,     7,     8,     9,
      94,   943,    94,    94,    94,    53,    94,    53,    94,     3,
       4,     5,   954,     7,     8,     9,     4,     4,    28,    94,
       4,    31,    32,    33,    34,    94,   968,    37,    38,    94,
      40,    41,    62,   975,    28,     4,    94,    31,    32,    33,
      34,    94,     4,    37,    38,    94,    40,    41,     4,    94,
      94,    61,    94,    63,    94,    65,    94,    94,     4,     4,
      62,     4,     4,    94,     4,     4,    94,    61,    94,    63,
      94,    65,    94,    83,    94,     4,    86,    94,    88,    94,
      90,     3,     4,     5,    94,     7,     8,     9,    98,    83,
       4,    94,    86,    94,    88,    94,    90,     3,     4,     5,
       4,     7,     8,     9,    98,     4,    28,     4,    94,    31,
      32,    33,    34,    94,    94,    37,    38,   169,    40,    41,
     428,   148,    28,   108,   157,    31,    32,    33,    34,   297,
      -1,    37,    92,   891,    40,    41,   259,   470,   273,    61,
     345,    63,   523,    65,    -1,   258,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    61,    -1,    63,    -1,    65,
      -1,    83,    -1,    -1,    86,    -1,    88,    -1,    90,     3,
       4,     5,    -1,     7,     8,     9,    98,    83,    -1,    -1,
      86,    -1,    88,    -1,    90,     3,     4,     5,    -1,     7,
      -1,     9,    98,    -1,    28,    -1,    -1,    31,    32,    33,
      34,    -1,    -1,    -1,    -1,    -1,    40,    41,    -1,    -1,
      28,    -1,    -1,    31,    32,    33,    34,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    61,    -1,    63,
      -1,    65,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    61,    -1,    63,    -1,    65,    -1,    83,
      -1,    -1,    86,    -1,    88,    -1,    90,    -1,    -1,    -1,
      -1,    -1,     4,     5,    98,    -1,    -1,    -1,    86,    -1,
      88,    -1,    90,    15,    16,    -1,    -1,    -1,    -1,    -1,
      98,    23,    -1,    25,    26,    -1,    28,    -1,    30,    31,
      32,    33,    34,    35,    36,    37,    38,    39,    40,    41,
      42,    43,    44,    45,    46,    47,    48,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    -1,    60,    61,
      62,    63,    64,    65,    66,    67,    68,    69,    70,    71,
      -1,    -1,     4,     5,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    15,    16,    -1,    -1,    -1,    -1,    91,
      -1,    23,    94,    25,    26,    -1,    28,    -1,    30,    31,
      32,    33,    34,    35,    36,    37,    38,    39,    40,    41,
      42,    43,    44,    45,    46,    47,    48,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    -1,    60,    61,
      62,    63,    64,    65,    66,    67,    68,    69,    70,    71,
      -1,    -1,     4,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    15,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    94,    25,    26,    -1,    28,    -1,    30,    31,
      32,    33,    34,    35,    36,    37,    38,    39,    40,    41,
      42,    43,    44,    45,    46,    47,    48,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    -1,    60,    61,
      62,    63,    64,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,
      -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,
      -1,    45,    46,    -1,    -1,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    59,    60,    -1,    62,    63,
      -1,    65,    66,    67,    68,    69,    70,    71,    -1,     4,
      -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,
      -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,
      94,    26,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,
      45,    -1,    -1,    -1,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    -1,    62,    63,    -1,
      65,    66,    67,    68,    69,    70,    71,     4,    -1,    -1,
       7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,
      -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,
      -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,
      -1,    -1,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    59,    60,    -1,    62,    63,    -1,    65,    66,
      67,    68,    69,    70,    71,     4,    -1,    -1,     7,    -1,
      -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,
      -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,
      39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      59,    60,    -1,    62,    63,    -1,    65,    66,    67,    68,
      69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,
      11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,
      -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,
      -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    59,    60,
      -1,    62,    63,    -1,    65,    66,    67,    68,    69,    70,
      71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,
      13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,
      23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,
      -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    59,    60,    -1,    62,
      63,    -1,    65,    66,    67,    68,    69,    70,    71,     4,
      -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,
      -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,
      -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,
      45,    -1,    -1,    -1,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    -1,    62,    63,    -1,
      65,    66,    67,    68,    69,    70,    71,     4,    -1,    -1,
       7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,
      -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,
      -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,
      -1,    -1,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    59,    60,    -1,    62,    63,    -1,    65,    66,
      67,    68,    69,    70,    71,     4,    -1,    -1,     7,    -1,
      -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,
      -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,
      39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      59,    60,    -1,    62,    63,    -1,    65,    66,    67,    68,
      69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,
      11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,
      -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,
      -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    59,    60,
      -1,    62,    63,    -1,    65,    66,    67,    68,    69,    70,
      71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,
      13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,
      23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,
      -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    59,    60,    -1,    62,
      63,    -1,    65,    66,    67,    68,    69,    70,    71,     4,
      -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,
      -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,
      -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,
      45,    -1,    -1,    -1,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    -1,    62,    63,    -1,
      65,    66,    67,    68,    69,    70,    71,     4,    -1,    -1,
       7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,
      -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,
      -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,
      -1,    -1,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    59,    60,    -1,    62,    63,    -1,    65,    66,
      67,    68,    69,    70,    71,     4,    -1,    -1,     7,    -1,
      -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,
      -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,
      39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      59,    60,    -1,    62,    63,    -1,    65,    66,    67,    68,
      69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,
      11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,
      -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,
      -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    59,    60,
      -1,    62,    63,    -1,    65,    66,    67,    68,    69,    70,
      71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,
      13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,
      23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,
      -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    59,    60,    -1,    62,
      63,    -1,    65,    66,    67,    68,    69,    70,    71,     4,
      -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,
      -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,
      -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,
      45,    -1,    -1,    -1,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    -1,    62,    63,    -1,
      65,    66,    67,    68,    69,    70,    71,     4,    -1,    -1,
       7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,
      -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,
      -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,
      -1,    -1,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    59,    60,    -1,    62,    63,    -1,    65,    66,
      67,    68,    69,    70,    71,     4,    -1,    -1,     7,    -1,
      -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,
      -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,
      39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      59,    60,    -1,    62,    63,    -1,    65,    66,    67,    68,
      69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,
      11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,
      -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,
      -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    59,    60,
      -1,    62,    63,    -1,    65,    66,    67,    68,    69,    70,
      71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,
      13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,
      23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,
      -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    59,    60,    -1,    62,
      63,    -1,    65,    66,    67,    68,    69,    70,    71,     4,
      -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,
      -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,
      -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,
      45,    -1,    -1,    -1,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,    -1,    62,    63,    -1,
      65,    66,    67,    68,    69,    70,    71,     4,    -1,    -1,
       7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,
      -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,
      -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,
      -1,    -1,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    59,    60,    -1,    62,    63,    -1,    65,    66,
      67,    68,    69,    70,    71,     4,    -1,    -1,     7,    -1,
      -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,
      -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,
      39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      59,    60,    -1,    62,    63,    -1,    65,    66,    67,    68,
      69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,
      11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,
      -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,
      -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    59,    60,
      -1,    62,    63,    -1,    65,    66,    67,    68,    69,    70,
      71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,
      13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,
      23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,
      -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    59,    60,    -1,    62,
      63,    -1,    65,    66,    67,    68,    69,    70,    71,     4,
      -1,    -1,     7,    -1,    -1,    10,    -1,    -1,    -1,    -1,
      -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,
      -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,
      45,    -1,    -1,    -1,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    59,    60,     4,    62,    63,     7,
      65,    66,    67,    68,    69,    70,    71,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    23,     4,    -1,    -1,     7,
      28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    94,
      38,    -1,    -1,    -1,    -1,    23,    -1,    -1,    -1,    -1,
      28,    -1,    30,    51,    52,    -1,    54,    55,    56,    -1,
      38,    -1,    -1,    -1,    62,    63,    -1,    65,    -1,    -1,
      -1,    69,    70,    51,    52,    -1,    54,    55,    56,     4,
      -1,    -1,     7,    -1,    62,    63,    -1,    65,    -1,    -1,
      -1,    69,    70,    -1,    -1,    -1,    94,    -1,    -1,     4,
      -1,    -1,     7,    28,    -1,    30,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    38,    -1,    -1,    94,    -1,    -1,    -1,
      -1,    -1,    -1,    28,    -1,    30,    51,    52,    -1,    54,
      55,    56,    -1,    38,    -1,    -1,    -1,    62,    63,    -1,
      65,    -1,    -1,    -1,    69,    70,    51,    52,    -1,    54,
      55,    56,    -1,    -1,    -1,    -1,    -1,    62,    63,    -1,
      65,    -1,    -1,    -1,    69,    70,     4,     5,    -1,    94,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    25,    26,    94,
      28,    -1,    30,    31,    32,    33,    34,    35,    36,    37,
      38,    39,    40,    41,    42,    43,    44,    45,    46,    47,
      48,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    -1,    60,    61,    62,    63,    64,    65,    66,    67,
      68,    69,    70,    71,     4,     5,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,    87,
      -1,    -1,    -1,    23,    -1,    25,    26,    -1,    28,    -1,
      30,    31,    32,    33,    34,    35,    36,    37,    38,    39,
      40,    41,    42,    43,    44,    45,    46,    47,    48,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    -1,
      60,    61,    62,    63,    64,    65,    66,    67,    68,    69,
      70,    71,     4,     5,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    15,    16,    -1,    -1,    87,    -1,    -1,
      -1,    23,    -1,    25,    26,    -1,    28,    -1,    30,    31,
      32,    33,    34,    35,    36,    37,    38,    39,    40,    41,
      42,    43,    44,    45,    46,    47,    48,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    -1,    60,    61,
      62,    63,    64,    65,    66,    67,    68,    69,    70,    71,
       4,     5,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    15,    16,    -1,    -1,    87,    -1,    -1,    -1,    23,
      -1,    25,    26,    -1,    28,    -1,    30,    31,    32,    33,
      34,    35,    36,    37,    38,    39,    40,    41,    42,    43,
      44,    45,    46,    47,    48,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    -1,    60,    61,    62,    63,
      64,    65,    66,    67,    68,    69,    70,    71,     4,     5,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,
      16,    -1,    -1,    87,    -1,    -1,    -1,    23,    -1,    25,
      26,    -1,    28,    -1,    30,    31,    32,    33,    34,    35,
      36,    37,    38,    39,    40,    41,    42,    43,    44,    45,
      46,    47,    48,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    -1,    60,    61,    62,    63,    64,    65,
      66,    67,    68,    69,    70,    71,     4,     5,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,
      -1,    87,    -1,    -1,    -1,    23,    -1,    25,    26,    -1,
      28,    -1,    30,    31,    32,    33,    34,    35,    36,    37,
      38,    39,    40,    41,    42,    43,    44,    45,    46,    47,
      48,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    -1,    60,    61,    62,    63,    64,    65,    66,    67,
      68,    69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,    87,
      -1,    -1,    -1,    23,    -1,    25,    26,    -1,    28,    -1,
      30,    31,    32,    33,    34,    35,    36,    37,    38,    39,
      40,    41,    42,    43,    44,    45,    46,    47,    48,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    -1,
      60,    61,    62,    63,    64,    65,    66,    67,    68,    69,
      70,    71,     4,    -1,    -1,     7,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    15,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    -1,    25,    26,    -1,    28,    -1,    30,    31,
      32,    33,    34,    35,    36,    37,    38,    39,    40,    41,
      42,    43,    44,    45,    46,    47,    48,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    -1,    60,    61,
      62,    63,    64,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,     7,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    15,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    25,    26,    -1,    28,    -1,    30,    31,    32,    33,
      34,    35,    36,    37,    38,    39,    40,    41,    42,    43,
      44,    45,    46,    47,    48,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    -1,    60,    61,    62,    63,
      64,    65,    66,    67,    68,    69,    70,    71,     4,     5,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,
      16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    25,
      26,    -1,    28,    -1,    30,    31,    32,    33,    34,    35,
      36,    37,    38,    39,    40,    41,    42,    43,    44,    45,
      46,    47,    48,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    -1,    60,    61,    62,    63,    64,    65,
      66,    67,    68,    69,    70,    71,     4,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    25,    26,    -1,
      28,    -1,    30,    31,    32,    33,    34,    35,    36,    37,
      38,    39,    40,    41,    42,    43,    44,    45,    46,    47,
      48,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    -1,    60,    61,    62,    63,    64,    65,    66,    67,
      68,    69,    70,    71,     4,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    25,    26,    -1,    28,    -1,
      30,    31,    32,    33,    34,    35,    36,    37,    38,    39,
      40,    41,    42,    43,    44,    45,    46,    47,    48,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    -1,
      60,    61,    62,    63,    64,    65,    66,    67,    68,    69,
      70,    71
};

/* YYSTOS[STATE-NUM] -- The symbol kind of the accessing symbol of
   state STATE-NUM.  */
static const yytype_uint8 yystos[] =
{
       0,   100,   101,     0,     4,     7,    10,    11,    12,    13,
      16,    23,    28,    30,    38,    39,    42,    45,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    59,    60,
      62,    63,    65,    66,    67,    68,    69,    70,    71,    94,
     102,   103,   106,   107,   112,   113,   114,   116,   117,   118,
     119,   124,   125,   126,   127,   128,   131,   132,   133,   135,
     138,   141,   142,   149,   150,   151,   152,   153,   154,   155,
     156,   157,   158,     4,    86,    86,     4,     4,     4,     4,
       3,     4,     5,     7,     8,     9,    31,    32,    33,    34,
      37,    38,    40,    41,    61,    65,    83,    86,    88,    90,
      98,   107,   162,   163,   164,   165,   166,   167,   168,   169,
     170,   171,   172,   174,   175,   178,    43,   162,   162,     4,
       4,    48,    94,   162,   162,     4,     4,     4,     7,   162,
     107,   107,     4,    86,   107,   134,   148,   162,    46,    61,
       4,    65,    98,   162,     4,    28,    43,    63,   110,   111,
     129,     4,     4,     4,     5,     4,     5,    66,    94,     8,
      17,    18,    19,    20,    72,    88,    90,    98,   105,   108,
      93,    94,    94,    94,    94,    94,    94,    94,    94,    94,
      94,    94,    94,    94,    86,   162,   179,   180,   179,    86,
      86,    62,    94,     4,    86,   171,   166,   162,   172,     4,
      86,   171,   162,   190,   190,     4,    15,    16,    23,    25,
      26,    28,    30,    31,    32,    33,    34,    35,    36,    37,
      38,    39,    40,    41,    42,    43,    44,    45,    46,    47,
      48,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,   187,    86,    98,   176,    25,    23,    36,
      35,    21,    22,    72,    73,    74,    75,    76,    77,    78,
      79,    80,    81,   108,   173,    82,    83,    84,    85,    88,
      95,    98,     3,    65,    86,    47,    72,    92,    93,     4,
     101,    94,    94,    86,    86,    86,   134,    92,    94,    98,
     162,    94,     4,    30,    55,    64,    55,    64,     4,    86,
     111,    42,    86,    94,     4,    15,     4,   129,   162,   162,
     109,     4,     7,   187,   162,    72,   105,     4,   104,     4,
       5,    87,   185,   187,   188,    87,    92,    87,    87,   188,
      87,   188,     4,   139,   179,    39,    86,    87,    87,    89,
      94,   162,   181,    91,   188,   179,     7,   187,     4,    94,
     103,   107,   112,   113,   128,   150,   151,   152,   154,   155,
     156,   157,   161,   164,   165,   166,   169,   169,   173,   168,
     170,   170,   171,   171,   162,   186,   187,     4,     7,   187,
       4,   162,   162,   162,   162,     4,   104,    47,    92,    93,
      46,   101,    24,   120,     4,   182,   184,   182,   134,    87,
     148,   101,     4,    42,   101,     4,    63,     4,    63,    86,
     182,     4,   130,   182,   101,     5,     4,     5,    42,    89,
      92,     6,    86,    86,   162,   162,    86,    72,    86,    94,
      72,    93,    87,    92,   162,    94,    87,    94,    87,    94,
      98,    28,    53,    94,   124,   140,   187,    87,   175,   179,
      92,   190,   190,    87,    86,    86,   177,   101,    93,    94,
      26,   168,    89,    92,    91,    92,    86,    86,    87,    94,
      43,    47,    47,    92,   162,     4,   104,   162,    28,   162,
      24,    27,   121,    72,    93,    87,    92,    87,    87,    94,
      28,   162,    28,   179,    87,    94,    87,    28,    15,   130,
     180,    91,   179,   179,     3,     4,   162,     4,   189,   137,
     162,   162,    94,   190,   143,    43,    94,    94,    14,     4,
       4,    72,    86,    93,    87,   190,    89,    91,   179,   179,
      26,    28,   159,    26,   160,   163,   180,   187,   179,   179,
      94,   101,   162,   162,   162,     4,    94,    47,    47,    92,
      94,    49,    25,   162,    94,    29,     3,     5,    31,    32,
      33,    34,    82,    83,   183,   104,    93,    94,     4,    93,
      94,    94,   101,    57,    60,    87,   101,    94,    68,     4,
      94,    89,    87,    87,    87,    87,   162,    87,   145,   136,
       4,   185,     4,    28,    62,    94,   144,     4,   143,    28,
      94,    94,   162,   189,   104,   162,    87,    87,    23,    94,
     161,    23,    23,    94,   161,    89,    87,    87,   101,    28,
      63,   115,    44,    94,    94,    94,    47,   101,   162,   162,
       4,    94,    94,    25,   122,    94,     3,     3,    72,   104,
     101,    72,    93,   104,   101,   101,    28,    94,    94,    28,
     101,    94,   101,    93,     4,    28,    62,    94,   146,   145,
      86,    72,    93,     4,     5,    43,    86,    94,     4,     4,
       4,    28,     4,    14,    94,    87,    72,    94,   162,   101,
      94,    94,   162,   101,    94,    28,    42,    94,   107,   162,
     101,   101,   101,   162,   115,    94,    94,    47,   122,    94,
      16,    94,   103,   112,   113,   114,   116,   117,   118,   119,
     123,   124,   125,   126,   127,   128,   131,   132,   133,   142,
     149,   150,   151,   152,   153,   154,   155,   156,   157,   158,
     183,    94,    28,   183,   104,    94,    28,    28,    57,    66,
      28,    28,   162,     4,     5,   147,     4,     4,    28,   189,
     162,   162,     5,    43,    86,    94,    94,     4,    87,   188,
     143,    94,    98,    94,     4,    94,    28,    72,    93,   162,
      25,    28,    25,    28,    39,    94,    94,    94,   115,   115,
     115,    94,   101,   101,   162,   122,    94,    94,    94,    94,
      94,    94,    94,    94,    94,    94,    94,    94,    94,    94,
     101,    53,    72,   101,    53,    57,    94,    94,    67,    66,
      86,    86,    92,    94,    94,    94,     4,    87,    86,    94,
       4,    87,   188,   143,   143,     4,    94,    87,    28,     4,
     143,    94,     4,   162,   104,    94,    94,    23,    94,   161,
      23,    94,   101,   101,   115,   115,    94,    28,    94,   183,
      28,    94,    94,    94,    94,    87,   188,   182,     5,   101,
      94,    93,   188,   143,     4,    94,    87,    28,    28,    94,
      94,     4,    94,    28,    94,    94,    72,    94,   101,    94,
     101,    94,    94,   115,   115,   101,    53,    53,    94,    87,
      87,    28,   162,    87,    28,    94,    43,    94,     4,     4,
     143,   143,    94,   101,     4,   162,   159,   159,   160,   115,
      94,    94,   145,    94,     4,    93,    94,    62,    94,     4,
     143,     4,    94,    94,    28,    28,    28,    94,    94,    28,
     145,    94,   104,   101,    94,   143,    94,    28,     4,     4,
       4,    62,     4,    28,   101,     4,    94,    28,    28,     4,
      94,    94,    94,    94,    94,     4,    28,    94,   101,     4,
       4,    94,   143,    94,     4,   101,    28,    94,    94,    28,
      94,    28,     4,     4,     4,    94,    94,    94
};

/* YYR1[RULE-NUM] -- Symbol kind of the left-hand side of rule RULE-NUM.  */
static const yytype_uint8 yyr1[] =
{
       0,    99,   100,   101,   101,   101,   102,   102,   102,   102,
     102,   102,   102,   102,   102,   102,   102,   102,   102,   102,
     102,   102,   102,   102,   102,   102,   102,   102,   102,   102,
     102,   102,   102,   102,   102,   102,   102,   103,   103,   103,
     103,   103,   104,   104,   104,   105,   105,   105,   105,   106,
     106,   106,   106,   107,   107,   107,   109,   108,   108,   110,
     110,   111,   111,   111,   111,   112,   112,   113,   113,   113,
     113,   113,   113,   114,   115,   115,   115,   116,   116,   116,
     116,   116,   116,   116,   116,   116,   116,   117,   118,   119,
     120,   120,   121,   121,   122,   122,   122,   123,   123,   123,
     123,   123,   123,   123,   123,   123,   123,   123,   123,   123,
     123,   123,   123,   123,   123,   123,   123,   123,   123,   123,
     123,   123,   123,   123,   123,   124,   124,   124,   124,   125,
     125,   126,   127,   128,   128,   128,   128,   128,   128,   128,
     128,   129,   129,   130,   131,   131,   131,   132,   133,   133,
     134,   134,   136,   135,   137,   135,   138,   139,   139,   139,
     139,   140,   140,   140,   140,   140,   140,   141,   141,   141,
     141,   142,   142,   142,   143,   143,   143,   144,   144,   144,
     144,   144,   144,   144,   144,   144,   144,   144,   144,   144,
     145,   145,   145,   146,   146,   146,   146,   146,   146,   146,
     146,   147,   147,   148,   148,   149,   150,   150,   150,   150,
     150,   150,   150,   150,   151,   152,   152,   153,   154,   155,
     156,   156,   157,   157,   158,   158,   159,   159,   159,   159,
     160,   160,   160,   160,   160,   161,   161,   161,   161,   161,
     161,   161,   161,   161,   161,   161,   162,   162,   163,   163,
     164,   164,   165,   165,   166,   166,   167,   167,   167,   168,
     168,   168,   169,   169,   169,   170,   170,   170,   171,   171,
     171,   171,   171,   171,   172,   172,   172,   172,   172,   172,
     172,   173,   173,   173,   173,   173,   173,   173,   173,   173,
     173,   174,   174,   174,   174,   174,   174,   174,   174,   174,
     174,   174,   174,   174,   174,   174,   174,   174,   175,   175,
     176,   176,   176,   176,   177,   177,   178,   178,   179,   179,
     180,   180,   181,   181,   182,   182,   183,   183,   183,   183,
     183,   183,   183,   183,   184,   184,   184,   184,   184,   184,
     184,   184,   185,   185,   186,   186,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   188,   188,   188,   188,   188,   188,
     189,   189,   190,   190
};

/* YYR2[RULE-NUM] -- Number of symbols on the right-hand side of rule RULE-NUM.  */
static const yytype_int8 yyr2[] =
{
       0,     2,     1,     0,     2,     2,     2,     2,     2,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     2,     1,     1,     2,     2,     1,     2,     2,     2,
       2,     2,     2,     2,     2,     1,     1,     3,     3,     4,
       5,     4,     1,     4,     4,     1,     1,     1,     1,     1,
       4,     6,     3,     1,     1,     1,     0,     4,     1,     1,
       2,     1,     1,     1,     1,     2,     4,     4,     2,     4,
       6,     6,     6,    10,     3,     2,     3,     7,     8,     9,
      10,     9,    10,    11,    12,     9,    11,     6,     7,     7,
       5,     6,     0,     3,     0,     2,     2,     2,     2,     2,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       2,     1,     2,     2,     1,     2,     2,     2,     2,     2,
       2,     2,     2,     1,     1,    10,    10,    12,    12,     9,
      10,    10,     7,     2,     2,     2,     2,     4,     4,     4,
       6,     1,     4,     1,     9,     7,    10,     2,     3,     5,
       1,     3,     0,    11,     0,    10,     7,     0,     2,     2,
       2,     4,     6,     4,     7,     9,     7,     6,     5,     9,
      11,    10,     9,    13,     0,     2,     2,     4,     6,     5,
       6,     9,     7,     8,    11,     7,     9,    10,    13,     9,
       0,     2,     2,     3,    10,    12,    11,    13,    10,     9,
       7,     1,     3,     1,     3,     7,     4,     4,     3,     4,
       4,     3,     3,     3,     2,     1,     2,     2,     2,     2,
       1,     2,     1,     2,     6,     6,     3,     3,     6,     7,
       0,     3,     6,     7,     7,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     2,     1,     5,
       1,     3,     1,     3,     1,     2,     1,     3,     4,     1,
       3,     3,     1,     3,     3,     1,     3,     3,     1,     2,
       2,     2,     4,     5,     1,     4,     6,     3,     4,     6,
       6,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     2,     1,     3,     1,     1,     2,     4,     1,
       1,     1,     1,     1,     3,     3,     5,     1,     3,     5,
       0,     3,     3,     5,     0,     3,     2,     3,     0,     1,
       1,     3,     1,     4,     0,     1,     1,     2,     2,     1,
       1,     1,     1,     1,     1,     3,     3,     3,     5,     5,
       7,     5,     1,     1,     1,     3,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     3,     3,     6,     6,     6,     9,
       1,     2,     0,     2
};


enum { YYENOMEM = -2 };

#define yyerrok         (yyerrstatus = 0)
#define yyclearin       (yychar = YYEMPTY)

#define YYACCEPT        goto yyacceptlab
#define YYABORT         goto yyabortlab
#define YYERROR         goto yyerrorlab
#define YYNOMEM         goto yyexhaustedlab


#define YYRECOVERING()  (!!yyerrstatus)

#define YYBACKUP(Token, Value)                                    \
  do                                                              \
    if (yychar == YYEMPTY)                                        \
      {                                                           \
        yychar = (Token);                                         \
        yylval = (Value);                                         \
        YYPOPSTACK (yylen);                                       \
        yystate = *yyssp;                                         \
        goto yybackup;                                            \
      }                                                           \
    else                                                          \
      {                                                           \
        yyerror (&yylloc, ctx, YY_("syntax error: cannot back up")); \
        YYERROR;                                                  \
      }                                                           \
  while (0)

/* Backward compatibility with an undocumented macro.
   Use YYerror or YYUNDEF. */
#define YYERRCODE YYUNDEF

/* YYLLOC_DEFAULT -- Set CURRENT to span from RHS[1] to RHS[N].
   If N is 0, then set CURRENT to the empty location which ends
   the previous symbol: RHS[0] (always defined).  */

#ifndef YYLLOC_DEFAULT
# define YYLLOC_DEFAULT(Current, Rhs, N)                                \
    do                                                                  \
      if (N)                                                            \
        {                                                               \
          (Current).first_line   = YYRHSLOC (Rhs, 1).first_line;        \
          (Current).first_column = YYRHSLOC (Rhs, 1).first_column;      \
          (Current).last_line    = YYRHSLOC (Rhs, N).last_line;         \
          (Current).last_column  = YYRHSLOC (Rhs, N).last_column;       \
        }                                                               \
      else                                                              \
        {                                                               \
          (Current).first_line   = (Current).last_line   =              \
            YYRHSLOC (Rhs, 0).last_line;                                \
          (Current).first_column = (Current).last_column =              \
            YYRHSLOC (Rhs, 0).last_column;                              \
        }                                                               \
    while (0)
#endif

#define YYRHSLOC(Rhs, K) ((Rhs)[K])


/* Enable debugging if requested.  */
#if YYDEBUG

# ifndef YYFPRINTF
#  include <stdio.h> /* INFRINGES ON USER NAME SPACE */
#  define YYFPRINTF fprintf
# endif

# define YYDPRINTF(Args)                        \
do {                                            \
  if (yydebug)                                  \
    YYFPRINTF Args;                             \
} while (0)


/* YYLOCATION_PRINT -- Print the location on the stream.
   This macro was not mandated originally: define only if we know
   we won't break user code: when these are the locations we know.  */

# ifndef YYLOCATION_PRINT

#  if defined YY_LOCATION_PRINT

   /* Temporary convenience wrapper in case some people defined the
      undocumented and private YY_LOCATION_PRINT macros.  */
#   define YYLOCATION_PRINT(File, Loc)  YY_LOCATION_PRINT(File, *(Loc))

#  elif defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL

/* Print *YYLOCP on YYO.  Private, do not rely on its existence. */

YY_ATTRIBUTE_UNUSED
static int
yy_location_print_ (FILE *yyo, YYLTYPE const * const yylocp)
{
  int res = 0;
  int end_col = 0 != yylocp->last_column ? yylocp->last_column - 1 : 0;
  if (0 <= yylocp->first_line)
    {
      res += YYFPRINTF (yyo, "%d", yylocp->first_line);
      if (0 <= yylocp->first_column)
        res += YYFPRINTF (yyo, ".%d", yylocp->first_column);
    }
  if (0 <= yylocp->last_line)
    {
      if (yylocp->first_line < yylocp->last_line)
        {
          res += YYFPRINTF (yyo, "-%d", yylocp->last_line);
          if (0 <= end_col)
            res += YYFPRINTF (yyo, ".%d", end_col);
        }
      else if (0 <= end_col && yylocp->first_column < end_col)
        res += YYFPRINTF (yyo, "-%d", end_col);
    }
  return res;
}

#   define YYLOCATION_PRINT  yy_location_print_

    /* Temporary convenience wrapper in case some people defined the
       undocumented and private YY_LOCATION_PRINT macros.  */
#   define YY_LOCATION_PRINT(File, Loc)  YYLOCATION_PRINT(File, &(Loc))

#  else

#   define YYLOCATION_PRINT(File, Loc) ((void) 0)
    /* Temporary convenience wrapper in case some people defined the
       undocumented and private YY_LOCATION_PRINT macros.  */
#   define YY_LOCATION_PRINT  YYLOCATION_PRINT

#  endif
# endif /* !defined YYLOCATION_PRINT */


# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)                    \
do {                                                                      \
  if (yydebug)                                                            \
    {                                                                     \
      YYFPRINTF (stderr, "%s ", Title);                                   \
      yy_symbol_print (stderr,                                            \
                  Kind, Value, Location, ctx); \
      YYFPRINTF (stderr, "\n");                                           \
    }                                                                     \
} while (0)


/*-----------------------------------.
| Print this symbol's value on YYO.  |
`-----------------------------------*/

static void
yy_symbol_value_print (FILE *yyo,
                       yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp, gb_parse_ctx *ctx)
{
  FILE *yyoutput = yyo;
  YY_USE (yyoutput);
  YY_USE (yylocationp);
  YY_USE (ctx);
  if (!yyvaluep)
    return;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  YY_USE (yykind);
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}


/*---------------------------.
| Print this symbol on YYO.  |
`---------------------------*/

static void
yy_symbol_print (FILE *yyo,
                 yysymbol_kind_t yykind, YYSTYPE const * const yyvaluep, YYLTYPE const * const yylocationp, gb_parse_ctx *ctx)
{
  YYFPRINTF (yyo, "%s %s (",
             yykind < YYNTOKENS ? "token" : "nterm", yysymbol_name (yykind));

  YYLOCATION_PRINT (yyo, yylocationp);
  YYFPRINTF (yyo, ": ");
  yy_symbol_value_print (yyo, yykind, yyvaluep, yylocationp, ctx);
  YYFPRINTF (yyo, ")");
}

/*------------------------------------------------------------------.
| yy_stack_print -- Print the state stack from its BOTTOM up to its |
| TOP (included).                                                   |
`------------------------------------------------------------------*/

static void
yy_stack_print (yy_state_t *yybottom, yy_state_t *yytop)
{
  YYFPRINTF (stderr, "Stack now");
  for (; yybottom <= yytop; yybottom++)
    {
      int yybot = *yybottom;
      YYFPRINTF (stderr, " %d", yybot);
    }
  YYFPRINTF (stderr, "\n");
}

# define YY_STACK_PRINT(Bottom, Top)                            \
do {                                                            \
  if (yydebug)                                                  \
    yy_stack_print ((Bottom), (Top));                           \
} while (0)


/*------------------------------------------------.
| Report that the YYRULE is going to be reduced.  |
`------------------------------------------------*/

static void
yy_reduce_print (yy_state_t *yyssp, YYSTYPE *yyvsp, YYLTYPE *yylsp,
                 int yyrule, gb_parse_ctx *ctx)
{
  int yylno = yyrline[yyrule];
  int yynrhs = yyr2[yyrule];
  int yyi;
  YYFPRINTF (stderr, "Reducing stack by rule %d (line %d):\n",
             yyrule - 1, yylno);
  /* The symbols being reduced.  */
  for (yyi = 0; yyi < yynrhs; yyi++)
    {
      YYFPRINTF (stderr, "   $%d = ", yyi + 1);
      yy_symbol_print (stderr,
                       YY_ACCESSING_SYMBOL (+yyssp[yyi + 1 - yynrhs]),
                       &yyvsp[(yyi + 1) - (yynrhs)],
                       &(yylsp[(yyi + 1) - (yynrhs)]), ctx);
      YYFPRINTF (stderr, "\n");
    }
}

# define YY_REDUCE_PRINT(Rule)          \
do {                                    \
  if (yydebug)                          \
    yy_reduce_print (yyssp, yyvsp, yylsp, Rule, ctx); \
} while (0)

/* Nonzero means print parse trace.  It is left uninitialized so that
   multiple parsers can coexist.  */
int yydebug;
#else /* !YYDEBUG */
# define YYDPRINTF(Args) ((void) 0)
# define YY_SYMBOL_PRINT(Title, Kind, Value, Location)
# define YY_STACK_PRINT(Bottom, Top)
# define YY_REDUCE_PRINT(Rule)
#endif /* !YYDEBUG */


/* YYINITDEPTH -- initial size of the parser's stacks.  */
#ifndef YYINITDEPTH
# define YYINITDEPTH 200
#endif

/* YYMAXDEPTH -- maximum size the stacks can grow to (effective only
   if the built-in stack extension method is used).

   Do not make this value too large; the results are undefined if
   YYSTACK_ALLOC_MAXIMUM < YYSTACK_BYTES (YYMAXDEPTH)
   evaluated with infinite-precision integer arithmetic.  */

#ifndef YYMAXDEPTH
# define YYMAXDEPTH 10000
#endif


/* Context of a parse error.  */
typedef struct
{
  yy_state_t *yyssp;
  yysymbol_kind_t yytoken;
  YYLTYPE *yylloc;
} yypcontext_t;

/* Put in YYARG at most YYARGN of the expected tokens given the
   current YYCTX, and return the number of tokens stored in YYARG.  If
   YYARG is null, return the number of expected tokens (guaranteed to
   be less than YYNTOKENS).  Return YYENOMEM on memory exhaustion.
   Return 0 if there are more than YYARGN expected tokens, yet fill
   YYARG up to YYARGN. */
static int
yypcontext_expected_tokens (const yypcontext_t *yyctx,
                            yysymbol_kind_t yyarg[], int yyargn)
{
  /* Actual size of YYARG. */
  int yycount = 0;
  int yyn = yypact[+*yyctx->yyssp];
  if (!yypact_value_is_default (yyn))
    {
      /* Start YYX at -YYN if negative to avoid negative indexes in
         YYCHECK.  In other words, skip the first -YYN actions for
         this state because they are default actions.  */
      int yyxbegin = yyn < 0 ? -yyn : 0;
      /* Stay within bounds of both yycheck and yytname.  */
      int yychecklim = YYLAST - yyn + 1;
      int yyxend = yychecklim < YYNTOKENS ? yychecklim : YYNTOKENS;
      int yyx;
      for (yyx = yyxbegin; yyx < yyxend; ++yyx)
        if (yycheck[yyx + yyn] == yyx && yyx != YYSYMBOL_YYerror
            && !yytable_value_is_error (yytable[yyx + yyn]))
          {
            if (!yyarg)
              ++yycount;
            else if (yycount == yyargn)
              return 0;
            else
              yyarg[yycount++] = YY_CAST (yysymbol_kind_t, yyx);
          }
    }
  if (yyarg && yycount == 0 && 0 < yyargn)
    yyarg[0] = YYSYMBOL_YYEMPTY;
  return yycount;
}




#ifndef yystrlen
# if defined __GLIBC__ && defined _STRING_H
#  define yystrlen(S) (YY_CAST (YYPTRDIFF_T, strlen (S)))
# else
/* Return the length of YYSTR.  */
static YYPTRDIFF_T
yystrlen (const char *yystr)
{
  YYPTRDIFF_T yylen;
  for (yylen = 0; yystr[yylen]; yylen++)
    continue;
  return yylen;
}
# endif
#endif

#ifndef yystpcpy
# if defined __GLIBC__ && defined _STRING_H && defined _GNU_SOURCE
#  define yystpcpy stpcpy
# else
/* Copy YYSRC to YYDEST, returning the address of the terminating '\0' in
   YYDEST.  */
static char *
yystpcpy (char *yydest, const char *yysrc)
{
  char *yyd = yydest;
  const char *yys = yysrc;

  while ((*yyd++ = *yys++) != '\0')
    continue;

  return yyd - 1;
}
# endif
#endif

#ifndef yytnamerr
/* Copy to YYRES the contents of YYSTR after stripping away unnecessary
   quotes and backslashes, so that it's suitable for yyerror.  The
   heuristic is that double-quoting is unnecessary unless the string
   contains an apostrophe, a comma, or backslash (other than
   backslash-backslash).  YYSTR is taken from yytname.  If YYRES is
   null, do not copy; instead, return the length of what the result
   would have been.  */
static YYPTRDIFF_T
yytnamerr (char *yyres, const char *yystr)
{
  if (*yystr == '"')
    {
      YYPTRDIFF_T yyn = 0;
      char const *yyp = yystr;
      for (;;)
        switch (*++yyp)
          {
          case '\'':
          case ',':
            goto do_not_strip_quotes;

          case '\\':
            if (*++yyp != '\\')
              goto do_not_strip_quotes;
            else
              goto append;

          append:
          default:
            if (yyres)
              yyres[yyn] = *yyp;
            yyn++;
            break;

          case '"':
            if (yyres)
              yyres[yyn] = '\0';
            return yyn;
          }
    do_not_strip_quotes: ;
    }

  if (yyres)
    return yystpcpy (yyres, yystr) - yyres;
  else
    return yystrlen (yystr);
}
#endif


static int
yy_syntax_error_arguments (const yypcontext_t *yyctx,
                           yysymbol_kind_t yyarg[], int yyargn)
{
  /* Actual size of YYARG. */
  int yycount = 0;
  /* There are many possibilities here to consider:
     - If this state is a consistent state with a default action, then
       the only way this function was invoked is if the default action
       is an error action.  In that case, don't check for expected
       tokens because there are none.
     - The only way there can be no lookahead present (in yychar) is if
       this state is a consistent state with a default action.  Thus,
       detecting the absence of a lookahead is sufficient to determine
       that there is no unexpected or expected token to report.  In that
       case, just report a simple "syntax error".
     - Don't assume there isn't a lookahead just because this state is a
       consistent state with a default action.  There might have been a
       previous inconsistent state, consistent state with a non-default
       action, or user semantic action that manipulated yychar.
     - Of course, the expected token list depends on states to have
       correct lookahead information, and it depends on the parser not
       to perform extra reductions after fetching a lookahead from the
       scanner and before detecting a syntax error.  Thus, state merging
       (from LALR or IELR) and default reductions corrupt the expected
       token list.  However, the list is correct for canonical LR with
       one exception: it will still contain any token that will not be
       accepted due to an error action in a later state.
  */
  if (yyctx->yytoken != YYSYMBOL_YYEMPTY)
    {
      int yyn;
      if (yyarg)
        yyarg[yycount] = yyctx->yytoken;
      ++yycount;
      yyn = yypcontext_expected_tokens (yyctx,
                                        yyarg ? yyarg + 1 : yyarg, yyargn - 1);
      if (yyn == YYENOMEM)
        return YYENOMEM;
      else
        yycount += yyn;
    }
  return yycount;
}

/* Copy into *YYMSG, which is of size *YYMSG_ALLOC, an error message
   about the unexpected token YYTOKEN for the state stack whose top is
   YYSSP.

   Return 0 if *YYMSG was successfully written.  Return -1 if *YYMSG is
   not large enough to hold the message.  In that case, also set
   *YYMSG_ALLOC to the required number of bytes.  Return YYENOMEM if the
   required number of bytes is too large to store.  */
static int
yysyntax_error (YYPTRDIFF_T *yymsg_alloc, char **yymsg,
                const yypcontext_t *yyctx)
{
  enum { YYARGS_MAX = 5 };
  /* Internationalized format string. */
  const char *yyformat = YY_NULLPTR;
  /* Arguments of yyformat: reported tokens (one for the "unexpected",
     one per "expected"). */
  yysymbol_kind_t yyarg[YYARGS_MAX];
  /* Cumulated lengths of YYARG.  */
  YYPTRDIFF_T yysize = 0;

  /* Actual size of YYARG. */
  int yycount = yy_syntax_error_arguments (yyctx, yyarg, YYARGS_MAX);
  if (yycount == YYENOMEM)
    return YYENOMEM;

  switch (yycount)
    {
#define YYCASE_(N, S)                       \
      case N:                               \
        yyformat = S;                       \
        break
    default: /* Avoid compiler warnings. */
      YYCASE_(0, YY_("syntax error"));
      YYCASE_(1, YY_("syntax error, unexpected %s"));
      YYCASE_(2, YY_("syntax error, unexpected %s, expecting %s"));
      YYCASE_(3, YY_("syntax error, unexpected %s, expecting %s or %s"));
      YYCASE_(4, YY_("syntax error, unexpected %s, expecting %s or %s or %s"));
      YYCASE_(5, YY_("syntax error, unexpected %s, expecting %s or %s or %s or %s"));
#undef YYCASE_
    }

  /* Compute error message size.  Don't count the "%s"s, but reserve
     room for the terminator.  */
  yysize = yystrlen (yyformat) - 2 * yycount + 1;
  {
    int yyi;
    for (yyi = 0; yyi < yycount; ++yyi)
      {
        YYPTRDIFF_T yysize1
          = yysize + yytnamerr (YY_NULLPTR, yytname[yyarg[yyi]]);
        if (yysize <= yysize1 && yysize1 <= YYSTACK_ALLOC_MAXIMUM)
          yysize = yysize1;
        else
          return YYENOMEM;
      }
  }

  if (*yymsg_alloc < yysize)
    {
      *yymsg_alloc = 2 * yysize;
      if (! (yysize <= *yymsg_alloc
             && *yymsg_alloc <= YYSTACK_ALLOC_MAXIMUM))
        *yymsg_alloc = YYSTACK_ALLOC_MAXIMUM;
      return -1;
    }

  /* Avoid sprintf, as that infringes on the user's name space.
     Don't have undefined behavior even if the translation
     produced a string with the wrong number of "%s"s.  */
  {
    char *yyp = *yymsg;
    int yyi = 0;
    while ((*yyp = *yyformat) != '\0')
      if (*yyp == '%' && yyformat[1] == 's' && yyi < yycount)
        {
          yyp += yytnamerr (yyp, yytname[yyarg[yyi++]]);
          yyformat += 2;
        }
      else
        {
          ++yyp;
          ++yyformat;
        }
  }
  return 0;
}


/*-----------------------------------------------.
| Release the memory associated to this symbol.  |
`-----------------------------------------------*/

static void
yydestruct (const char *yymsg,
            yysymbol_kind_t yykind, YYSTYPE *yyvaluep, YYLTYPE *yylocationp, gb_parse_ctx *ctx)
{
  YY_USE (yyvaluep);
  YY_USE (yylocationp);
  YY_USE (ctx);
  if (!yymsg)
    yymsg = "Deleting";
  YY_SYMBOL_PRINT (yymsg, yykind, yyvaluep, yylocationp);

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  switch (yykind)
    {
    case YYSYMBOL_IDENT: /* IDENT  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3631 "src/parser.tab.c"
        break;

    case YYSYMBOL_STRING: /* STRING  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3637 "src/parser.tab.c"
        break;

    case YYSYMBOL_LENS_CONTENT: /* LENS_CONTENT  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3643 "src/parser.tab.c"
        break;

    case YYSYMBOL_QUALIFIED_IDENT: /* QUALIFIED_IDENT  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3649 "src/parser.tab.c"
        break;

    case YYSYMBOL_MODIFIER_PREFIX: /* MODIFIER_PREFIX  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3655 "src/parser.tab.c"
        break;

    case YYSYMBOL_MODIFIER_VALUE: /* MODIFIER_VALUE  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3661 "src/parser.tab.c"
        break;

    case YYSYMBOL_SQL_TEXT: /* SQL_TEXT  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3667 "src/parser.tab.c"
        break;

    case YYSYMBOL_program: /* program  */
#line 1145 "src/parser.y"
            { (void) ((*yyvaluep).stmt_list); }
#line 3673 "src/parser.tab.c"
        break;

    case YYSYMBOL_statement_list: /* statement_list  */
#line 1078 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3679 "src/parser.tab.c"
        break;

    case YYSYMBOL_statement: /* statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3685 "src/parser.tab.c"
        break;

    case YYSYMBOL_assignment: /* assignment  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3691 "src/parser.tab.c"
        break;

    case YYSYMBOL_type_lock: /* type_lock  */
#line 1133 "src/parser.y"
            { ast_type_lock_free(((*yyvaluep).type_lock)); }
#line 3697 "src/parser.tab.c"
        break;

    case YYSYMBOL_lvalue: /* lvalue  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3703 "src/parser.tab.c"
        break;

    case YYSYMBOL_variable_name: /* variable_name  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3709 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_lens: /* comparison_lens  */
#line 1127 "src/parser.y"
            { ast_free_modifier_use(((*yyvaluep).modifier)); }
#line 3715 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_name: /* modifier_name  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3721 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_word: /* modifier_word  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3727 "src/parser.tab.c"
        break;

    case YYSYMBOL_print_statement: /* print_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3733 "src/parser.tab.c"
        break;

    case YYSYMBOL_call_statement: /* call_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3739 "src/parser.tab.c"
        break;

    case YYSYMBOL_with_lock_statement: /* with_lock_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3745 "src/parser.tab.c"
        break;

    case YYSYMBOL_for_end: /* for_end  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3751 "src/parser.tab.c"
        break;

    case YYSYMBOL_for_each_statement: /* for_each_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3757 "src/parser.tab.c"
        break;

    case YYSYMBOL_do_loop_statement: /* do_loop_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3763 "src/parser.tab.c"
        break;

    case YYSYMBOL_while_statement: /* while_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3769 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_statement: /* consider_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3775 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_branch_list: /* consider_branch_list  */
#line 1125 "src/parser.y"
            { ast_free_consider_branch_list(((*yyvaluep).consider_branch_list)); }
#line 3781 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_else_opt: /* consider_else_opt  */
#line 1078 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3787 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_statement_list: /* consider_statement_list  */
#line 1078 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3793 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_body_statement: /* consider_body_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3799 "src/parser.tab.c"
        break;

    case YYSYMBOL_function_statement: /* function_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3805 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_statement: /* modifier_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3811 "src/parser.tab.c"
        break;

    case YYSYMBOL_program_statement: /* program_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3817 "src/parser.tab.c"
        break;

    case YYSYMBOL_library_statement: /* library_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3823 "src/parser.tab.c"
        break;

    case YYSYMBOL_use_statement: /* use_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3829 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_signature: /* modifier_signature  */
#line 1128 "src/parser.y"
            { ast_free_modifier_signature(((*yyvaluep).modifier_signature)); }
#line 3835 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_context: /* modifier_context  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3841 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_statement: /* watch_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3847 "src/parser.tab.c"
        break;

    case YYSYMBOL_unwatch_statement: /* unwatch_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3853 "src/parser.tab.c"
        break;

    case YYSYMBOL_wait_statement: /* wait_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3859 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_target_list: /* watch_target_list  */
#line 1126 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 3865 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_statement: /* server_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3871 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_block: /* shape_block  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3877 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_body: /* shape_body  */
#line 1135 "src/parser.y"
            { ast_free_shape_body(((*yyvaluep).shape_body)); }
#line 3883 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_field: /* shape_field  */
#line 1134 "src/parser.y"
            { ast_free_shape_field(((*yyvaluep).shape_field)); }
#line 3889 "src/parser.tab.c"
        break;

    case YYSYMBOL_gsql_block: /* gsql_block  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3895 "src/parser.tab.c"
        break;

    case YYSYMBOL_window_block: /* window_block  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3901 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_item_list: /* server_item_list  */
#line 1132 "src/parser.y"
            { ast_free_server_item_list(((*yyvaluep).server_item_list)); }
#line 3907 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_item: /* server_item  */
#line 1131 "src/parser.y"
            { AstServerItemList one = ast_server_item_list_append(ast_server_item_list_empty(), ((*yyvaluep).server_item)); ast_free_server_item_list(one); }
#line 3913 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_string_list: /* server_string_list  */
#line 1126 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 3919 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_target_path: /* watch_target_path  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3925 "src/parser.tab.c"
        break;

    case YYSYMBOL_without_watchers_statement: /* without_watchers_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3931 "src/parser.tab.c"
        break;

    case YYSYMBOL_on_error_statement: /* on_error_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3937 "src/parser.tab.c"
        break;

    case YYSYMBOL_error_statement: /* error_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3943 "src/parser.tab.c"
        break;

    case YYSYMBOL_return_statement: /* return_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3949 "src/parser.tab.c"
        break;

    case YYSYMBOL_label_statement: /* label_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3955 "src/parser.tab.c"
        break;

    case YYSYMBOL_goto_statement: /* goto_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3961 "src/parser.tab.c"
        break;

    case YYSYMBOL_gosub_statement: /* gosub_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3967 "src/parser.tab.c"
        break;

    case YYSYMBOL_break_statement: /* break_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3973 "src/parser.tab.c"
        break;

    case YYSYMBOL_continue_statement: /* continue_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3979 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_statement: /* if_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3985 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_block_tail: /* if_block_tail  */
#line 1078 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3991 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_inline_tail: /* if_inline_tail  */
#line 1078 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3997 "src/parser.tab.c"
        break;

    case YYSYMBOL_inline_statement: /* inline_statement  */
#line 1122 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4003 "src/parser.tab.c"
        break;

    case YYSYMBOL_expression: /* expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4009 "src/parser.tab.c"
        break;

    case YYSYMBOL_conditional_expression: /* conditional_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4015 "src/parser.tab.c"
        break;

    case YYSYMBOL_or_expression: /* or_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4021 "src/parser.tab.c"
        break;

    case YYSYMBOL_and_expression: /* and_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4027 "src/parser.tab.c"
        break;

    case YYSYMBOL_not_expression: /* not_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4033 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_expression: /* comparison_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4039 "src/parser.tab.c"
        break;

    case YYSYMBOL_set_expression: /* set_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4045 "src/parser.tab.c"
        break;

    case YYSYMBOL_additive_expression: /* additive_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4051 "src/parser.tab.c"
        break;

    case YYSYMBOL_multiplicative_expression: /* multiplicative_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4057 "src/parser.tab.c"
        break;

    case YYSYMBOL_unary_expression: /* unary_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4063 "src/parser.tab.c"
        break;

    case YYSYMBOL_postfix_expression: /* postfix_expression  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4069 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_operator: /* comparison_operator  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4075 "src/parser.tab.c"
        break;

    case YYSYMBOL_primary: /* primary  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4081 "src/parser.tab.c"
        break;

    case YYSYMBOL_record_literal: /* record_literal  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4087 "src/parser.tab.c"
        break;

    case YYSYMBOL_ident_suffix: /* ident_suffix  */
#line 1129 "src/parser.y"
            { free(((*yyvaluep).ident_suffix).name); ast_free_expr_list(((*yyvaluep).ident_suffix).args); }
#line 4093 "src/parser.tab.c"
        break;

    case YYSYMBOL_ident_dot_suffix: /* ident_dot_suffix  */
#line 1129 "src/parser.y"
            { free(((*yyvaluep).ident_suffix).name); ast_free_expr_list(((*yyvaluep).ident_suffix).args); }
#line 4099 "src/parser.tab.c"
        break;

    case YYSYMBOL_argument_list_opt: /* argument_list_opt  */
#line 1123 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4105 "src/parser.tab.c"
        break;

    case YYSYMBOL_argument_list: /* argument_list  */
#line 1123 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4111 "src/parser.tab.c"
        break;

    case YYSYMBOL_array_argument_list: /* array_argument_list  */
#line 1123 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4117 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_list_opt: /* parameter_list_opt  */
#line 1126 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4123 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_default: /* parameter_default  */
#line 1121 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4129 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_list: /* parameter_list  */
#line 1126 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4135 "src/parser.tab.c"
        break;

    case YYSYMBOL_field_name: /* field_name  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4141 "src/parser.tab.c"
        break;

    case YYSYMBOL_projection_names: /* projection_names  */
#line 1126 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4147 "src/parser.tab.c"
        break;

    case YYSYMBOL_dot_field_name: /* dot_field_name  */
#line 1120 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4153 "src/parser.tab.c"
        break;

    case YYSYMBOL_record_field_list: /* record_field_list  */
#line 1124 "src/parser.y"
            { ast_free_record_field_list(((*yyvaluep).record_field_list)); }
#line 4159 "src/parser.tab.c"
        break;

    case YYSYMBOL_field_policy: /* field_policy  */
#line 1130 "src/parser.y"
            { ast_free_expr(((*yyvaluep).field_policy).reset_expr); }
#line 4165 "src/parser.tab.c"
        break;

      default:
        break;
    }
  YY_IGNORE_MAYBE_UNINITIALIZED_END
}






/*----------.
| yyparse.  |
`----------*/

int
yyparse (gb_parse_ctx *ctx)
{
/* Lookahead token kind.  */
int yychar;


/* The semantic value of the lookahead symbol.  */
/* Default value used for initialization, for pacifying older GCCs
   or non-GCC compilers.  */
YY_INITIAL_VALUE (static YYSTYPE yyval_default;)
YYSTYPE yylval YY_INITIAL_VALUE (= yyval_default);

/* Location data for the lookahead symbol.  */
static YYLTYPE yyloc_default
# if defined YYLTYPE_IS_TRIVIAL && YYLTYPE_IS_TRIVIAL
  = { 1, 1, 1, 1 }
# endif
;
YYLTYPE yylloc = yyloc_default;

    /* Number of syntax errors so far.  */
    int yynerrs = 0;

    yy_state_fast_t yystate = 0;
    /* Number of tokens to shift before error messages enabled.  */
    int yyerrstatus = 0;

    /* Refer to the stacks through separate pointers, to allow yyoverflow
       to reallocate them elsewhere.  */

    /* Their size.  */
    YYPTRDIFF_T yystacksize = YYINITDEPTH;

    /* The state stack: array, bottom, top.  */
    yy_state_t yyssa[YYINITDEPTH];
    yy_state_t *yyss = yyssa;
    yy_state_t *yyssp = yyss;

    /* The semantic value stack: array, bottom, top.  */
    YYSTYPE yyvsa[YYINITDEPTH];
    YYSTYPE *yyvs = yyvsa;
    YYSTYPE *yyvsp = yyvs;

    /* The location stack: array, bottom, top.  */
    YYLTYPE yylsa[YYINITDEPTH];
    YYLTYPE *yyls = yylsa;
    YYLTYPE *yylsp = yyls;

  int yyn;
  /* The return value of yyparse.  */
  int yyresult;
  /* Lookahead symbol kind.  */
  yysymbol_kind_t yytoken = YYSYMBOL_YYEMPTY;
  /* The variables used to return semantic value and location from the
     action routines.  */
  YYSTYPE yyval;
  YYLTYPE yyloc;

  /* The locations where the error started and ended.  */
  YYLTYPE yyerror_range[3];

  /* Buffer for error messages, and its allocated size.  */
  char yymsgbuf[128];
  char *yymsg = yymsgbuf;
  YYPTRDIFF_T yymsg_alloc = sizeof yymsgbuf;

#define YYPOPSTACK(N)   (yyvsp -= (N), yyssp -= (N), yylsp -= (N))

  /* The number of symbols on the RHS of the reduced rule.
     Keep to zero when no symbol should be popped.  */
  int yylen = 0;

  YYDPRINTF ((stderr, "Starting parse\n"));

  yychar = YYEMPTY; /* Cause a token to be read.  */


/* User initialization code.  */
#line 746 "src/parser.y"
{ (void)yynerrs; }

#line 4265 "src/parser.tab.c"

  yylsp[0] = yylloc;
  goto yysetstate;


/*------------------------------------------------------------.
| yynewstate -- push a new state, which is found in yystate.  |
`------------------------------------------------------------*/
yynewstate:
  /* In all cases, when you get here, the value and location stacks
     have just been pushed.  So pushing a state here evens the stacks.  */
  yyssp++;


/*--------------------------------------------------------------------.
| yysetstate -- set current state (the top of the stack) to yystate.  |
`--------------------------------------------------------------------*/
yysetstate:
  YYDPRINTF ((stderr, "Entering state %d\n", yystate));
  YY_ASSERT (0 <= yystate && yystate < YYNSTATES);
  YY_IGNORE_USELESS_CAST_BEGIN
  *yyssp = YY_CAST (yy_state_t, yystate);
  YY_IGNORE_USELESS_CAST_END
  YY_STACK_PRINT (yyss, yyssp);

  if (yyss + yystacksize - 1 <= yyssp)
#if !defined yyoverflow && !defined YYSTACK_RELOCATE
    YYNOMEM;
#else
    {
      /* Get the current used size of the three stacks, in elements.  */
      YYPTRDIFF_T yysize = yyssp - yyss + 1;

# if defined yyoverflow
      {
        /* Give user a chance to reallocate the stack.  Use copies of
           these so that the &'s don't force the real ones into
           memory.  */
        yy_state_t *yyss1 = yyss;
        YYSTYPE *yyvs1 = yyvs;
        YYLTYPE *yyls1 = yyls;

        /* Each stack pointer address is followed by the size of the
           data in use in that stack, in bytes.  This used to be a
           conditional around just the two extra args, but that might
           be undefined if yyoverflow is a macro.  */
        yyoverflow (YY_("memory exhausted"),
                    &yyss1, yysize * YYSIZEOF (*yyssp),
                    &yyvs1, yysize * YYSIZEOF (*yyvsp),
                    &yyls1, yysize * YYSIZEOF (*yylsp),
                    &yystacksize);
        yyss = yyss1;
        yyvs = yyvs1;
        yyls = yyls1;
      }
# else /* defined YYSTACK_RELOCATE */
      /* Extend the stack our own way.  */
      if (YYMAXDEPTH <= yystacksize)
        YYNOMEM;
      yystacksize *= 2;
      if (YYMAXDEPTH < yystacksize)
        yystacksize = YYMAXDEPTH;

      {
        yy_state_t *yyss1 = yyss;
        union yyalloc *yyptr =
          YY_CAST (union yyalloc *,
                   YYSTACK_ALLOC (YY_CAST (YYSIZE_T, YYSTACK_BYTES (yystacksize))));
        if (! yyptr)
          YYNOMEM;
        YYSTACK_RELOCATE (yyss_alloc, yyss);
        YYSTACK_RELOCATE (yyvs_alloc, yyvs);
        YYSTACK_RELOCATE (yyls_alloc, yyls);
#  undef YYSTACK_RELOCATE
        if (yyss1 != yyssa)
          YYSTACK_FREE (yyss1);
      }
# endif

      yyssp = yyss + yysize - 1;
      yyvsp = yyvs + yysize - 1;
      yylsp = yyls + yysize - 1;

      YY_IGNORE_USELESS_CAST_BEGIN
      YYDPRINTF ((stderr, "Stack size increased to %ld\n",
                  YY_CAST (long, yystacksize)));
      YY_IGNORE_USELESS_CAST_END

      if (yyss + yystacksize - 1 <= yyssp)
        YYABORT;
    }
#endif /* !defined yyoverflow && !defined YYSTACK_RELOCATE */


  if (yystate == YYFINAL)
    YYACCEPT;

  goto yybackup;


/*-----------.
| yybackup.  |
`-----------*/
yybackup:
  /* Do appropriate processing given the current state.  Read a
     lookahead token if we need one and don't already have one.  */

  /* First try to decide what to do without reference to lookahead token.  */
  yyn = yypact[yystate];
  if (yypact_value_is_default (yyn))
    goto yydefault;

  /* Not known => get a lookahead token if don't already have one.  */

  /* YYCHAR is either empty, or end-of-input, or a valid lookahead.  */
  if (yychar == YYEMPTY)
    {
      YYDPRINTF ((stderr, "Reading a token\n"));
      yychar = yylex (&yylval, &yylloc, ctx);
    }

  if (yychar <= YYEOF)
    {
      yychar = YYEOF;
      yytoken = YYSYMBOL_YYEOF;
      YYDPRINTF ((stderr, "Now at end of input.\n"));
    }
  else if (yychar == YYerror)
    {
      /* The scanner already issued an error message, process directly
         to error recovery.  But do not keep the error token as
         lookahead, it is too special and may lead us to an endless
         loop in error recovery. */
      yychar = YYUNDEF;
      yytoken = YYSYMBOL_YYerror;
      yyerror_range[1] = yylloc;
      goto yyerrlab1;
    }
  else
    {
      yytoken = YYTRANSLATE (yychar);
      YY_SYMBOL_PRINT ("Next token is", yytoken, &yylval, &yylloc);
    }

  /* If the proper action on seeing token YYTOKEN is to reduce or to
     detect an error, take that action.  */
  yyn += yytoken;
  if (yyn < 0 || YYLAST < yyn || yycheck[yyn] != yytoken)
    goto yydefault;
  yyn = yytable[yyn];
  if (yyn <= 0)
    {
      if (yytable_value_is_error (yyn))
        goto yyerrlab;
      yyn = -yyn;
      goto yyreduce;
    }

  /* Count tokens shifted since error; after three, turn off error
     status.  */
  if (yyerrstatus)
    yyerrstatus--;

  /* Shift the lookahead token.  */
  YY_SYMBOL_PRINT ("Shifting", yytoken, &yylval, &yylloc);
  yystate = yyn;
  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END
  *++yylsp = yylloc;

  /* Discard the shifted token.  */
  yychar = YYEMPTY;
  goto yynewstate;


/*-----------------------------------------------------------.
| yydefault -- do the default action for the current state.  |
`-----------------------------------------------------------*/
yydefault:
  yyn = yydefact[yystate];
  if (yyn == 0)
    goto yyerrlab;
  goto yyreduce;


/*-----------------------------.
| yyreduce -- do a reduction.  |
`-----------------------------*/
yyreduce:
  /* yyn is the number of a rule to reduce with.  */
  yylen = yyr2[yyn];

  /* If YYLEN is nonzero, implement the default value of the action:
     '$$ = $1'.

     Otherwise, the following line sets YYVAL to garbage.
     This behavior is undocumented and Bison
     users should not rely upon it.  Assigning to YYVAL
     unconditionally makes the parser a bit smaller, and it avoids a
     GCC warning that YYVAL may be used uninitialized.  */
  yyval = yyvsp[1-yylen];

  /* Default location. */
  YYLLOC_DEFAULT (yyloc, (yylsp - yylen), yylen);
  yyerror_range[1] = yyloc;
  YY_REDUCE_PRINT (yyn);
  switch (yyn)
    {
  case 2: /* program: statement_list  */
#line 1150 "src/parser.y"
                     { ctx->parsed_program = (yyvsp[0].stmt_list); (yyval.stmt_list) = (yyvsp[0].stmt_list); }
#line 4478 "src/parser.tab.c"
    break;

  case 3: /* statement_list: %empty  */
#line 1154 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 4484 "src/parser.tab.c"
    break;

  case 4: /* statement_list: statement_list NEWLINE  */
#line 1155 "src/parser.y"
                             { (yyval.stmt_list) = (yyvsp[-1].stmt_list); }
#line 4490 "src/parser.tab.c"
    break;

  case 5: /* statement_list: statement_list statement  */
#line 1156 "src/parser.y"
                               { (yyval.stmt_list) = ast_stmt_list_append((yyvsp[-1].stmt_list), (yyvsp[0].stmt)); }
#line 4496 "src/parser.tab.c"
    break;

  case 6: /* statement: assignment NEWLINE  */
#line 1160 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4502 "src/parser.tab.c"
    break;

  case 7: /* statement: print_statement NEWLINE  */
#line 1161 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4508 "src/parser.tab.c"
    break;

  case 8: /* statement: call_statement NEWLINE  */
#line 1162 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4514 "src/parser.tab.c"
    break;

  case 9: /* statement: with_lock_statement  */
#line 1163 "src/parser.y"
                          { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4520 "src/parser.tab.c"
    break;

  case 10: /* statement: window_block  */
#line 1164 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4526 "src/parser.tab.c"
    break;

  case 11: /* statement: gsql_block  */
#line 1165 "src/parser.y"
                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4532 "src/parser.tab.c"
    break;

  case 12: /* statement: shape_block  */
#line 1166 "src/parser.y"
                  { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4538 "src/parser.tab.c"
    break;

  case 13: /* statement: for_each_statement  */
#line 1167 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4544 "src/parser.tab.c"
    break;

  case 14: /* statement: while_statement  */
#line 1168 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4550 "src/parser.tab.c"
    break;

  case 15: /* statement: do_loop_statement  */
#line 1169 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4556 "src/parser.tab.c"
    break;

  case 16: /* statement: consider_statement  */
#line 1170 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4562 "src/parser.tab.c"
    break;

  case 17: /* statement: function_statement  */
#line 1171 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4568 "src/parser.tab.c"
    break;

  case 18: /* statement: modifier_statement  */
#line 1172 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4574 "src/parser.tab.c"
    break;

  case 19: /* statement: program_statement  */
#line 1173 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4580 "src/parser.tab.c"
    break;

  case 20: /* statement: library_statement  */
#line 1174 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4586 "src/parser.tab.c"
    break;

  case 21: /* statement: use_statement NEWLINE  */
#line 1175 "src/parser.y"
                            { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4592 "src/parser.tab.c"
    break;

  case 22: /* statement: watch_statement  */
#line 1176 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4598 "src/parser.tab.c"
    break;

  case 23: /* statement: server_statement  */
#line 1177 "src/parser.y"
                       { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4604 "src/parser.tab.c"
    break;

  case 24: /* statement: unwatch_statement NEWLINE  */
#line 1178 "src/parser.y"
                                { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4610 "src/parser.tab.c"
    break;

  case 25: /* statement: wait_statement NEWLINE  */
#line 1179 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4616 "src/parser.tab.c"
    break;

  case 26: /* statement: without_watchers_statement  */
#line 1180 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4622 "src/parser.tab.c"
    break;

  case 27: /* statement: on_error_statement NEWLINE  */
#line 1181 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4628 "src/parser.tab.c"
    break;

  case 28: /* statement: error_statement NEWLINE  */
#line 1182 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4634 "src/parser.tab.c"
    break;

  case 29: /* statement: return_statement NEWLINE  */
#line 1183 "src/parser.y"
                               { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4640 "src/parser.tab.c"
    break;

  case 30: /* statement: label_statement NEWLINE  */
#line 1184 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4646 "src/parser.tab.c"
    break;

  case 31: /* statement: goto_statement NEWLINE  */
#line 1185 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4652 "src/parser.tab.c"
    break;

  case 32: /* statement: gosub_statement NEWLINE  */
#line 1186 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4658 "src/parser.tab.c"
    break;

  case 33: /* statement: break_statement NEWLINE  */
#line 1187 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4664 "src/parser.tab.c"
    break;

  case 34: /* statement: continue_statement NEWLINE  */
#line 1188 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4670 "src/parser.tab.c"
    break;

  case 35: /* statement: if_statement  */
#line 1189 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4676 "src/parser.tab.c"
    break;

  case 36: /* statement: DIM  */
#line 1195 "src/parser.y"
          {
        (yyval.stmt) = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column,
                            (yylsp[0]).last_line, (yylsp[0]).last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
#line 4689 "src/parser.tab.c"
    break;

  case 37: /* assignment: lvalue OP_EQ expression  */
#line 1206 "src/parser.y"
                              {
        if ((yyvsp[-2].expr)->kind == AST_EXPR_IDENT) {
            bound_note(ctx, (yyvsp[-2].expr)->as.ident, (yylsp[-2]).first_line);
        }
        (yyval.stmt) = ast_assign((yyvsp[-2].expr), ast_modifier_none(), (yyvsp[0].expr));
      }
#line 4700 "src/parser.tab.c"
    break;

  case 38: /* assignment: lvalue compound_op expression  */
#line 1216 "src/parser.y"
                                    { (yyval.stmt) = ast_assign_op((yyvsp[-2].expr), ast_modifier_none(), (yyvsp[0].expr), (yyvsp[-1].op_char)); }
#line 4706 "src/parser.tab.c"
    break;

  case 39: /* assignment: lvalue comparison_lens compound_op expression  */
#line 1217 "src/parser.y"
                                                    {
        if (!is_modifier_target_expr((yyvsp[-3].expr))) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        (yyval.stmt) = ast_assign_op((yyvsp[-3].expr), (yyvsp[-2].modifier), (yyvsp[0].expr), (yyvsp[-1].op_char));
      }
#line 4720 "src/parser.tab.c"
    break;

  case 40: /* assignment: variable_name COLON type_lock OP_EQ expression  */
#line 1233 "src/parser.y"
                                                     {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-4].text), (yyvsp[-2].type_lock).name, (yyvsp[-2].type_lock).arg, (yylsp[-2]).first_line, (yylsp[-2]).first_column,
                                  (yylsp[-2]).last_line, (yylsp[-2]).last_column, &before)) {
            GB_REFUSE;
        }
        bound_note(ctx, (yyvsp[-4].text), (yylsp[-4]).first_line);
        (yyval.stmt) = ast_assign_locked(expr_at(ast_ident((yyvsp[-4].text)), (yylsp[-4]).first_line, (yylsp[-4]).first_column), (yyvsp[-2].type_lock), (yyvsp[0].expr));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.assign.lock);
      }
#line 4735 "src/parser.tab.c"
    break;

  case 41: /* assignment: lvalue comparison_lens OP_EQ expression  */
#line 1243 "src/parser.y"
                                              {
        if (!is_modifier_target_expr((yyvsp[-3].expr))) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        (yyval.stmt) = ast_assign((yyvsp[-3].expr), (yyvsp[-2].modifier), (yyvsp[0].expr));
      }
#line 4749 "src/parser.tab.c"
    break;

  case 42: /* type_lock: IDENT  */
#line 1257 "src/parser.y"
            { (yyval.type_lock) = ast_type_lock((yyvsp[0].text), NULL, (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 4755 "src/parser.tab.c"
    break;

  case 43: /* type_lock: IDENT LPAREN IDENT RPAREN  */
#line 1258 "src/parser.y"
                                { (yyval.type_lock) = ast_type_lock((yyvsp[-3].text), (yyvsp[-1].text), (yylsp[-3]).first_line, (yylsp[-3]).first_column); }
#line 4761 "src/parser.tab.c"
    break;

  case 44: /* type_lock: IDENT LPAREN NUMBER RPAREN  */
#line 1261 "src/parser.y"
                                 {
        char digits[64];
        if ((yyvsp[-1].numlit).is_exact && (yyvsp[-1].numlit).exact >= 0) {
            snprintf(digits, sizeof digits, "%lld", (yyvsp[-1].numlit).exact);
        } else {
            snprintf(digits, sizeof digits, "%.17g", (yyvsp[-1].numlit).value);
        }
        (yyval.type_lock) = ast_type_lock((yyvsp[-3].text), kw_name(digits), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
    }
#line 4775 "src/parser.tab.c"
    break;

  case 45: /* compound_op: PLUS_EQ  */
#line 1273 "src/parser.y"
               { (yyval.op_char) = '+'; }
#line 4781 "src/parser.tab.c"
    break;

  case 46: /* compound_op: MINUS_EQ  */
#line 1274 "src/parser.y"
               { (yyval.op_char) = '-'; }
#line 4787 "src/parser.tab.c"
    break;

  case 47: /* compound_op: STAR_EQ  */
#line 1275 "src/parser.y"
               { (yyval.op_char) = '*'; }
#line 4793 "src/parser.tab.c"
    break;

  case 48: /* compound_op: SLASH_EQ  */
#line 1276 "src/parser.y"
               { (yyval.op_char) = '/'; }
#line 4799 "src/parser.tab.c"
    break;

  case 49: /* lvalue: variable_name  */
#line 1280 "src/parser.y"
                                 { (yyval.expr) = expr_at(ast_ident((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 4805 "src/parser.tab.c"
    break;

  case 50: /* lvalue: lvalue LBRACKET expression RBRACKET  */
#line 1281 "src/parser.y"
                                                       { (yyval.expr) = expr_at(ast_index((yyvsp[-3].expr), (yyvsp[-1].expr)), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 4811 "src/parser.tab.c"
    break;

  case 51: /* lvalue: lvalue LBRACKET expression COMMA argument_list RBRACKET  */
#line 1285 "src/parser.y"
                                                                           {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[-3].expr));
        for (size_t i = 0; i < (yyvsp[-1].expr_list).count; i++) {
            items = ast_expr_list_append(items, (yyvsp[-1].expr_list).items[i]);
        }
        free((yyvsp[-1].expr_list).items);
        (yyval.expr) = expr_at(ast_index_list((yyvsp[-5].expr), items), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 4824 "src/parser.tab.c"
    break;

  case 52: /* lvalue: lvalue DOT dot_field_name  */
#line 1293 "src/parser.y"
                                             { (yyval.expr) = expr_at(ast_field((yyvsp[-2].expr), (yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 4830 "src/parser.tab.c"
    break;

  case 53: /* variable_name: IDENT  */
#line 1297 "src/parser.y"
                         { (yyval.text) = (yyvsp[0].text); }
#line 4836 "src/parser.tab.c"
    break;

  case 54: /* variable_name: END  */
#line 1298 "src/parser.y"
                       { (yyval.text) = copy_const("end"); }
#line 4842 "src/parser.tab.c"
    break;

  case 55: /* variable_name: NEXT  */
#line 1299 "src/parser.y"
                        { (yyval.text) = copy_const("next"); }
#line 4848 "src/parser.tab.c"
    break;

  case 56: /* $@1: %empty  */
#line 1310 "src/parser.y"
             { lexer_begin_lens_content(ctx->active_lexer); }
#line 4854 "src/parser.tab.c"
    break;

  case 57: /* comparison_lens: LBRACE $@1 LENS_CONTENT RBRACE  */
#line 1310 "src/parser.y"
                                                                                  {
        (yyval.modifier) = parse_modifier_use((yyvsp[-1].text));
      }
#line 4862 "src/parser.tab.c"
    break;

  case 58: /* comparison_lens: MODIFIER_PREFIX  */
#line 1318 "src/parser.y"
                      { (yyval.modifier) = parse_modifier_use((yyvsp[0].text)); }
#line 4868 "src/parser.tab.c"
    break;

  case 59: /* modifier_name: modifier_word  */
#line 1322 "src/parser.y"
                    { (yyval.text) = (yyvsp[0].text); }
#line 4874 "src/parser.tab.c"
    break;

  case 60: /* modifier_name: modifier_name modifier_word  */
#line 1323 "src/parser.y"
                                  { (yyval.text) = join_words((yyvsp[-1].text), (yyvsp[0].text)); }
#line 4880 "src/parser.tab.c"
    break;

  case 61: /* modifier_word: IDENT  */
#line 1327 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 4886 "src/parser.tab.c"
    break;

  case 62: /* modifier_word: TO  */
#line 1328 "src/parser.y"
         { (yyval.text) = copy_const("to"); }
#line 4892 "src/parser.tab.c"
    break;

  case 63: /* modifier_word: END  */
#line 1329 "src/parser.y"
          { (yyval.text) = copy_const("end"); }
#line 4898 "src/parser.tab.c"
    break;

  case 64: /* modifier_word: NEXT  */
#line 1330 "src/parser.y"
           { (yyval.text) = copy_const("next"); }
#line 4904 "src/parser.tab.c"
    break;

  case 65: /* print_statement: PRINT expression  */
#line 1334 "src/parser.y"
                       { (yyval.stmt) = ast_print((yyvsp[0].expr)); }
#line 4910 "src/parser.tab.c"
    break;

  case 66: /* print_statement: PRINT TO ERROR_VALUE expression  */
#line 1340 "src/parser.y"
                                      { (yyval.stmt) = ast_print_error((yyvsp[0].expr)); }
#line 4916 "src/parser.tab.c"
    break;

  case 67: /* call_statement: IDENT LPAREN argument_list_opt RPAREN  */
#line 1344 "src/parser.y"
                                            { (yyval.stmt) = ast_expr_stmt(ast_call((yyvsp[-3].text), (yyvsp[-1].expr_list))); }
#line 4922 "src/parser.tab.c"
    break;

  case 68: /* call_statement: TRY expression  */
#line 1347 "src/parser.y"
                     { (yyval.stmt) = ast_expr_stmt(expr_at(ast_unary(copy_const("try"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column)); }
#line 4928 "src/parser.tab.c"
    break;

  case 69: /* call_statement: QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 1348 "src/parser.y"
                                                      {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident((yyvsp[-3].text), &library, &name);
        (yyval.stmt) = ast_expr_stmt(ast_qualified_call(library, name, (yyvsp[-1].expr_list)));
      }
#line 4939 "src/parser.tab.c"
    break;

  case 70: /* call_statement: lvalue DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 1354 "src/parser.y"
                                                       {
        /* Bare chained-method-call statement with an lvalue receiver ending in a
         * plain IDENT method (e.g. a[0].show()). */
        (yyval.stmt) = ast_expr_stmt(expr_at(ast_method_call((yyvsp[-5].expr), (yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column));
      }
#line 4949 "src/parser.tab.c"
    break;

  case 71: /* call_statement: lvalue DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 1359 "src/parser.y"
                                                                 {
        /* Bare chained-method-call statement where the lexer folded the trailing
         * `field.method(` into one QUALIFIED_IDENT (e.g. holder.widget.present()). */
        char *field = NULL;
        char *method = NULL;
        split_qualified_ident((yyvsp[-3].text), &field, &method);
        AstExpr *recv = expr_at(ast_field((yyvsp[-5].expr), field), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
        (yyval.stmt) = ast_expr_stmt(expr_at(ast_method_call(recv, method, (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column));
      }
#line 4963 "src/parser.tab.c"
    break;

  case 72: /* call_statement: ERROR_VALUE DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 1368 "src/parser.y"
                                                            {
        size_t length = strlen("error.") + strlen((yyvsp[-3].text));
        char *name = malloc(length + 1);
        if (!name) {
            abort();
        }
        snprintf(name, length + 1, "error.%s", (yyvsp[-3].text));
        free((yyvsp[-3].text));
        (yyval.stmt) = ast_expr_stmt(ast_call(name, (yyvsp[-1].expr_list)));
      }
#line 4978 "src/parser.tab.c"
    break;

  case 73: /* with_lock_statement: WITH IDENT LPAREN expression RPAREN NEWLINE statement_list END WITH NEWLINE  */
#line 1381 "src/parser.y"
                                                                                  {
        /* The opener word is recognised by POSITION, not reserved -- the same
         * technique the `server` block's verbs use -- so `lock` and
         * `principal` both stay ordinary identifiers. A second accepted word
         * is a semantic check, not a grammar change: 0 new conflicts. */
        int is_lock = strcmp((yyvsp[-8].text), "lock") == 0;
        int is_principal = strcmp((yyvsp[-8].text), "principal") == 0;
        if (!is_lock && !is_principal) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected lock or principal in a with block");
            free((yyvsp[-8].text));
            (yyvsp[-8].text) = NULL;
            GB_REFUSE;
        }
        free((yyvsp[-8].text));
        (yyval.stmt) = is_lock ? ast_with_lock((yyvsp[-6].expr), (yyvsp[-3].stmt_list)) : ast_with_principal((yyvsp[-6].expr), (yyvsp[-3].stmt_list));
      }
#line 5001 "src/parser.tab.c"
    break;

  case 74: /* for_end: END FOR NEWLINE  */
#line 1410 "src/parser.y"
                                 { (yyval.text) = NULL; }
#line 5007 "src/parser.tab.c"
    break;

  case 75: /* for_end: NEXT NEWLINE  */
#line 1411 "src/parser.y"
                                 { (yyval.text) = NULL; }
#line 5013 "src/parser.tab.c"
    break;

  case 76: /* for_end: NEXT variable_name NEWLINE  */
#line 1412 "src/parser.y"
                                 { (yyval.text) = (yyvsp[-1].text); }
#line 5019 "src/parser.tab.c"
    break;

  case 77: /* for_each_statement: FOR IDENT IN expression NEWLINE statement_list for_end  */
#line 1416 "src/parser.y"
                                                             {
        if (!for_end_matches(ctx, (yyvsp[-5].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-5].text), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5029 "src/parser.tab.c"
    break;

  case 78: /* for_each_statement: FOR EACH IDENT IN expression NEWLINE statement_list for_end  */
#line 1421 "src/parser.y"
                                                                  {
        if (!for_end_matches(ctx, (yyvsp[-5].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-5].text), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5039 "src/parser.tab.c"
    break;

  case 79: /* for_each_statement: FOR IDENT COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1438 "src/parser.y"
                                                                         {
        if (!for_each_index_distinct(ctx, (yyvsp[-7].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5051 "src/parser.tab.c"
    break;

  case 80: /* for_each_statement: FOR EACH IDENT COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1445 "src/parser.y"
                                                                              {
        if (!for_each_index_distinct(ctx, (yyvsp[-7].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5063 "src/parser.tab.c"
    break;

  case 81: /* for_each_statement: FOR IDENT COLON type_lock IN expression NEWLINE statement_list for_end  */
#line 1456 "src/parser.y"
                                                                             {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-7].text), (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                  (yylsp[-5]).last_line, (yylsp[-5]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-7].text), (yyvsp[-5].type_lock), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5077 "src/parser.tab.c"
    break;

  case 82: /* for_each_statement: FOR EACH IDENT COLON type_lock IN expression NEWLINE statement_list for_end  */
#line 1465 "src/parser.y"
                                                                                  {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-7].text), (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                  (yylsp[-5]).last_line, (yylsp[-5]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-7].text), (yyvsp[-5].type_lock), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5091 "src/parser.tab.c"
    break;

  case 83: /* for_each_statement: FOR IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1474 "src/parser.y"
                                                                                         {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-9].text), (yyvsp[-7].type_lock).name, (yyvsp[-7].type_lock).arg, (yylsp[-7]).first_line, (yylsp[-7]).first_column,
                                  (yylsp[-7]).last_line, (yylsp[-7]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-9].text), (yylsp[-9]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        if (!for_each_index_distinct(ctx, (yyvsp[-9].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-9].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-9].text), (yyvsp[-7].type_lock), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5107 "src/parser.tab.c"
    break;

  case 84: /* for_each_statement: FOR EACH IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1485 "src/parser.y"
                                                                                              {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-9].text), (yyvsp[-7].type_lock).name, (yyvsp[-7].type_lock).arg, (yylsp[-7]).first_line, (yylsp[-7]).first_column,
                                  (yylsp[-7]).last_line, (yylsp[-7]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-9].text), (yylsp[-9]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        if (!for_each_index_distinct(ctx, (yyvsp[-9].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-9].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-9].text), (yyvsp[-7].type_lock), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5123 "src/parser.tab.c"
    break;

  case 85: /* for_each_statement: FOR IDENT OP_EQ expression TO expression NEWLINE statement_list for_end  */
#line 1499 "src/parser.y"
                                                                              {
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        (yyval.stmt) = ast_for_range((yyvsp[-7].text), (yyvsp[-5].expr), (yyvsp[-3].expr), NULL, (yyvsp[-1].stmt_list));
      }
#line 5133 "src/parser.tab.c"
    break;

  case 86: /* for_each_statement: FOR IDENT OP_EQ expression TO expression STEP expression NEWLINE statement_list for_end  */
#line 1504 "src/parser.y"
                                                                                              {
        if (!for_end_matches(ctx, (yyvsp[-9].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-9].text), (yylsp[-9]).first_line);
        (yyval.stmt) = ast_for_range((yyvsp[-9].text), (yyvsp[-7].expr), (yyvsp[-5].expr), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5143 "src/parser.tab.c"
    break;

  case 87: /* do_loop_statement: DO NEWLINE statement_list UNTIL expression NEWLINE  */
#line 1526 "src/parser.y"
                                                         {
        (yyval.stmt) = ast_do_loop((yyvsp[-3].stmt_list), (yyvsp[-1].expr));
      }
#line 5151 "src/parser.tab.c"
    break;

  case 88: /* while_statement: WHILE expression NEWLINE statement_list END WHILE NEWLINE  */
#line 1532 "src/parser.y"
                                                                {
        (yyval.stmt) = ast_while((yyvsp[-5].expr), (yyvsp[-3].stmt_list));
      }
#line 5159 "src/parser.tab.c"
    break;

  case 89: /* consider_statement: CONSIDER expression NEWLINE consider_branch_list consider_else_opt END_CONSIDER NEWLINE  */
#line 1538 "src/parser.y"
                                                                                              {
        (yyval.stmt) = ast_consider((yyvsp[-5].expr), (yyvsp[-3].consider_branch_list), (yyvsp[-2].stmt_list));
      }
#line 5167 "src/parser.tab.c"
    break;

  case 90: /* consider_branch_list: CONSIDER_IF expression THEN NEWLINE consider_statement_list  */
#line 1544 "src/parser.y"
                                                                  {
        (yyval.consider_branch_list) = ast_consider_branch_list_append(ast_consider_branch_list_empty(), (yyvsp[-3].expr), (yyvsp[0].stmt_list));
      }
#line 5175 "src/parser.tab.c"
    break;

  case 91: /* consider_branch_list: consider_branch_list CONSIDER_IF expression THEN NEWLINE consider_statement_list  */
#line 1547 "src/parser.y"
                                                                                       {
        (yyval.consider_branch_list) = ast_consider_branch_list_append((yyvsp[-5].consider_branch_list), (yyvsp[-3].expr), (yyvsp[0].stmt_list));
      }
#line 5183 "src/parser.tab.c"
    break;

  case 92: /* consider_else_opt: %empty  */
#line 1553 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 5189 "src/parser.tab.c"
    break;

  case 93: /* consider_else_opt: CONSIDER_ELSE NEWLINE consider_statement_list  */
#line 1554 "src/parser.y"
                                                    { (yyval.stmt_list) = (yyvsp[0].stmt_list); }
#line 5195 "src/parser.tab.c"
    break;

  case 94: /* consider_statement_list: %empty  */
#line 1558 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 5201 "src/parser.tab.c"
    break;

  case 95: /* consider_statement_list: consider_statement_list NEWLINE  */
#line 1559 "src/parser.y"
                                      { (yyval.stmt_list) = (yyvsp[-1].stmt_list); }
#line 5207 "src/parser.tab.c"
    break;

  case 96: /* consider_statement_list: consider_statement_list consider_body_statement  */
#line 1560 "src/parser.y"
                                                      { (yyval.stmt_list) = ast_stmt_list_append((yyvsp[-1].stmt_list), (yyvsp[0].stmt)); }
#line 5213 "src/parser.tab.c"
    break;

  case 97: /* consider_body_statement: assignment NEWLINE  */
#line 1564 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5219 "src/parser.tab.c"
    break;

  case 98: /* consider_body_statement: print_statement NEWLINE  */
#line 1565 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5225 "src/parser.tab.c"
    break;

  case 99: /* consider_body_statement: call_statement NEWLINE  */
#line 1566 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5231 "src/parser.tab.c"
    break;

  case 100: /* consider_body_statement: with_lock_statement  */
#line 1567 "src/parser.y"
                          { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5237 "src/parser.tab.c"
    break;

  case 101: /* consider_body_statement: window_block  */
#line 1568 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5243 "src/parser.tab.c"
    break;

  case 102: /* consider_body_statement: for_each_statement  */
#line 1569 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5249 "src/parser.tab.c"
    break;

  case 103: /* consider_body_statement: while_statement  */
#line 1570 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5255 "src/parser.tab.c"
    break;

  case 104: /* consider_body_statement: do_loop_statement  */
#line 1571 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5261 "src/parser.tab.c"
    break;

  case 105: /* consider_body_statement: consider_statement  */
#line 1572 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5267 "src/parser.tab.c"
    break;

  case 106: /* consider_body_statement: function_statement  */
#line 1573 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5273 "src/parser.tab.c"
    break;

  case 107: /* consider_body_statement: modifier_statement  */
#line 1574 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5279 "src/parser.tab.c"
    break;

  case 108: /* consider_body_statement: program_statement  */
#line 1575 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5285 "src/parser.tab.c"
    break;

  case 109: /* consider_body_statement: library_statement  */
#line 1576 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5291 "src/parser.tab.c"
    break;

  case 110: /* consider_body_statement: use_statement NEWLINE  */
#line 1577 "src/parser.y"
                            { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5297 "src/parser.tab.c"
    break;

  case 111: /* consider_body_statement: watch_statement  */
#line 1578 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5303 "src/parser.tab.c"
    break;

  case 112: /* consider_body_statement: unwatch_statement NEWLINE  */
#line 1579 "src/parser.y"
                                { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5309 "src/parser.tab.c"
    break;

  case 113: /* consider_body_statement: wait_statement NEWLINE  */
#line 1580 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5315 "src/parser.tab.c"
    break;

  case 114: /* consider_body_statement: without_watchers_statement  */
#line 1581 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5321 "src/parser.tab.c"
    break;

  case 115: /* consider_body_statement: on_error_statement NEWLINE  */
#line 1582 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5327 "src/parser.tab.c"
    break;

  case 116: /* consider_body_statement: error_statement NEWLINE  */
#line 1583 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5333 "src/parser.tab.c"
    break;

  case 117: /* consider_body_statement: return_statement NEWLINE  */
#line 1584 "src/parser.y"
                               { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5339 "src/parser.tab.c"
    break;

  case 118: /* consider_body_statement: label_statement NEWLINE  */
#line 1585 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5345 "src/parser.tab.c"
    break;

  case 119: /* consider_body_statement: goto_statement NEWLINE  */
#line 1586 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5351 "src/parser.tab.c"
    break;

  case 120: /* consider_body_statement: gosub_statement NEWLINE  */
#line 1587 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5357 "src/parser.tab.c"
    break;

  case 121: /* consider_body_statement: break_statement NEWLINE  */
#line 1588 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5363 "src/parser.tab.c"
    break;

  case 122: /* consider_body_statement: continue_statement NEWLINE  */
#line 1589 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5369 "src/parser.tab.c"
    break;

  case 123: /* consider_body_statement: if_statement  */
#line 1590 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5375 "src/parser.tab.c"
    break;

  case 124: /* consider_body_statement: DIM  */
#line 1596 "src/parser.y"
          {
        (yyval.stmt) = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column,
                            (yylsp[0]).last_line, (yylsp[0]).last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
#line 5388 "src/parser.tab.c"
    break;

  case 125: /* function_statement: FUNCTION IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1607 "src/parser.y"
                                                                                                  {
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5397 "src/parser.tab.c"
    break;

  case 126: /* function_statement: FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1611 "src/parser.y"
                                                                                                            {
        /* Dotted name: define-and-attach sugar. ast_function splits obj.method. */
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5407 "src/parser.tab.c"
    break;

  case 127: /* function_statement: FUNCTION IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1619 "src/parser.y"
                                                                                                                  {
        char who[160];
        snprintf(who, sizeof who, "%s(...)", (yyvsp[-10].text));
        if (!type_lock_check(ctx, who, (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                             (yylsp[-5]).last_line, (yylsp[-5]).last_column)) {
            GB_REFUSE;
        }
        body_note(ctx, (yyvsp[-8].name_list), (yylsp[-11]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function_returning((yyvsp[-10].text), (yyvsp[-8].name_list), (yyvsp[-5].type_lock), (yyvsp[-3].stmt_list));
      }
#line 5422 "src/parser.tab.c"
    break;

  case 128: /* function_statement: FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1629 "src/parser.y"
                                                                                                                            {
        char who[160];
        snprintf(who, sizeof who, "%s(...)", (yyvsp[-10].text));
        if (!type_lock_check(ctx, who, (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                             (yylsp[-5]).last_line, (yylsp[-5]).last_column)) {
            GB_REFUSE;
        }
        body_note(ctx, (yyvsp[-8].name_list), (yylsp[-11]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function_returning((yyvsp[-10].text), (yyvsp[-8].name_list), (yyvsp[-5].type_lock), (yyvsp[-3].stmt_list));
      }
#line 5437 "src/parser.tab.c"
    break;

  case 129: /* modifier_statement: MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE  */
#line 1642 "src/parser.y"
                                                                                                   {
        (yyval.stmt) = ast_modifier((yyvsp[-7].modifier_signature).name, (yyvsp[-7].modifier_signature).params, (yyvsp[-5].text), 0, (yyvsp[-3].stmt_list));
      }
#line 5445 "src/parser.tab.c"
    break;

  case 130: /* modifier_statement: EXPORT MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE  */
#line 1645 "src/parser.y"
                                                                                                          {
        (yyval.stmt) = ast_modifier((yyvsp[-7].modifier_signature).name, (yyvsp[-7].modifier_signature).params, (yyvsp[-5].text), 1, (yyvsp[-3].stmt_list));
      }
#line 5453 "src/parser.tab.c"
    break;

  case 131: /* program_statement: PROGRAM IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END PROGRAM NEWLINE  */
#line 1651 "src/parser.y"
                                                                                                {
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_program((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5462 "src/parser.tab.c"
    break;

  case 132: /* library_statement: LIBRARY IDENT NEWLINE statement_list END LIBRARY NEWLINE  */
#line 1658 "src/parser.y"
                                                               {
        (yyval.stmt) = ast_library((yyvsp[-5].text), (yyvsp[-3].stmt_list));
      }
#line 5470 "src/parser.tab.c"
    break;

  case 133: /* use_statement: USE IDENT  */
#line 1664 "src/parser.y"
                { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5476 "src/parser.tab.c"
    break;

  case 134: /* use_statement: LOAD IDENT  */
#line 1665 "src/parser.y"
                 { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5482 "src/parser.tab.c"
    break;

  case 135: /* use_statement: USE STRING  */
#line 1666 "src/parser.y"
                 { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5488 "src/parser.tab.c"
    break;

  case 136: /* use_statement: LOAD STRING  */
#line 1667 "src/parser.y"
                  { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5494 "src/parser.tab.c"
    break;

  case 137: /* use_statement: LOAD IDENT AS IDENT  */
#line 1668 "src/parser.y"
                          { (yyval.stmt) = ast_use((yyvsp[-2].text), NULL, (yyvsp[0].text)); }
#line 5500 "src/parser.tab.c"
    break;

  case 138: /* use_statement: USE IDENT IDENT STRING  */
#line 1669 "src/parser.y"
                             {
        if (strcmp((yyvsp[-1].text), "from") != 0) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected from in use statement");
            free((yyvsp[-2].text));
            free((yyvsp[-1].text));
            free((yyvsp[0].text));
            (yyvsp[-2].text) = NULL;
            (yyvsp[-1].text) = NULL;
            (yyvsp[0].text) = NULL;
            GB_REFUSE;
        }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_use((yyvsp[-2].text), (yyvsp[0].text), NULL);
      }
#line 5521 "src/parser.tab.c"
    break;

  case 139: /* use_statement: LOAD IDENT IDENT STRING  */
#line 1685 "src/parser.y"
                              {
        if (strcmp((yyvsp[-1].text), "from") != 0) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected from in load statement");
            free((yyvsp[-2].text));
            free((yyvsp[-1].text));
            free((yyvsp[0].text));
            (yyvsp[-2].text) = NULL;
            (yyvsp[-1].text) = NULL;
            (yyvsp[0].text) = NULL;
            GB_REFUSE;
        }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_use((yyvsp[-2].text), (yyvsp[0].text), NULL);
      }
#line 5542 "src/parser.tab.c"
    break;

  case 140: /* use_statement: LOAD IDENT IDENT STRING AS IDENT  */
#line 1701 "src/parser.y"
                                       {
        if (strcmp((yyvsp[-3].text), "from") != 0) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected from in load statement");
            free((yyvsp[-4].text));
            free((yyvsp[-3].text));
            free((yyvsp[-2].text));
            free((yyvsp[0].text));
            (yyvsp[-4].text) = NULL;
            (yyvsp[-3].text) = NULL;
            (yyvsp[-2].text) = NULL;
            (yyvsp[0].text) = NULL;
            GB_REFUSE;
        }
        free((yyvsp[-3].text));
        (yyval.stmt) = ast_use((yyvsp[-4].text), (yyvsp[-2].text), (yyvsp[0].text));
      }
#line 5565 "src/parser.tab.c"
    break;

  case 141: /* modifier_signature: modifier_name  */
#line 1722 "src/parser.y"
                    { (yyval.modifier_signature) = ast_modifier_signature((yyvsp[0].text), ast_name_list_empty()); }
#line 5571 "src/parser.tab.c"
    break;

  case 142: /* modifier_signature: modifier_name LPAREN parameter_list_opt RPAREN  */
#line 1723 "src/parser.y"
                                                     { (yyval.modifier_signature) = ast_modifier_signature((yyvsp[-3].text), (yyvsp[-1].name_list)); }
#line 5577 "src/parser.tab.c"
    break;

  case 143: /* modifier_context: IDENT  */
#line 1727 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 5583 "src/parser.tab.c"
    break;

  case 144: /* watch_statement: WATCH LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE  */
#line 1731 "src/parser.y"
                                                                                     {
        (yyval.stmt) = ast_watch(NULL, (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5591 "src/parser.tab.c"
    break;

  case 145: /* watch_statement: WATCH watch_target_list NEWLINE statement_list END WATCH NEWLINE  */
#line 1734 "src/parser.y"
                                                                       {
        (yyval.stmt) = ast_watch(NULL, (yyvsp[-5].name_list), (yyvsp[-3].stmt_list));
      }
#line 5599 "src/parser.tab.c"
    break;

  case 146: /* watch_statement: WATCH IDENT LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE  */
#line 1742 "src/parser.y"
                                                                                           {
        (yyval.stmt) = ast_watch((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5607 "src/parser.tab.c"
    break;

  case 147: /* unwatch_statement: UNWATCH expression  */
#line 1748 "src/parser.y"
                         { (yyval.stmt) = ast_unwatch((yyvsp[0].expr)); }
#line 5613 "src/parser.tab.c"
    break;

  case 148: /* wait_statement: WAIT UNTIL expression  */
#line 1755 "src/parser.y"
                            { (yyval.stmt) = ast_wait((yyvsp[0].expr), NULL); }
#line 5619 "src/parser.tab.c"
    break;

  case 149: /* wait_statement: WAIT UNTIL expression FOR expression  */
#line 1756 "src/parser.y"
                                           { (yyval.stmt) = ast_wait((yyvsp[-2].expr), (yyvsp[0].expr)); }
#line 5625 "src/parser.tab.c"
    break;

  case 150: /* watch_target_list: watch_target_path  */
#line 1760 "src/parser.y"
                        { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 5631 "src/parser.tab.c"
    break;

  case 151: /* watch_target_list: watch_target_list COMMA watch_target_path  */
#line 1761 "src/parser.y"
                                                { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 5637 "src/parser.tab.c"
    break;

  case 152: /* @2: %empty  */
#line 1781 "src/parser.y"
      { (yyval.stmt) = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column); }
#line 5644 "src/parser.tab.c"
    break;

  case 153: /* server_statement: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE @2 server_item_list END IDENT NEWLINE  */
#line 1783 "src/parser.y"
                                         {
        ctx->bad_block_word[0] = '\0';
        (yyval.stmt) = ast_server((yyvsp[-10].text), (yyvsp[-9].text), (yyvsp[-7].record_field_list), (yyvsp[-3].server_item_list), (yyvsp[-1].text));
      }
#line 5653 "src/parser.tab.c"
    break;

  case 154: /* @3: %empty  */
#line 1788 "src/parser.y"
      { (yyval.stmt) = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, (yyvsp[-4].text), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 5660 "src/parser.tab.c"
    break;

  case 155: /* server_statement: IDENT IDENT LPAREN RPAREN NEWLINE @3 server_item_list END IDENT NEWLINE  */
#line 1790 "src/parser.y"
                                         {
        ctx->bad_block_word[0] = '\0';
        (yyval.stmt) = ast_server((yyvsp[-9].text), (yyvsp[-8].text), ast_record_field_list_empty(), (yyvsp[-3].server_item_list), (yyvsp[-1].text));
      }
#line 5669 "src/parser.tab.c"
    break;

  case 156: /* shape_block: SHAPE_OPEN IDENT NEWLINE shape_body END IDENT NEWLINE  */
#line 1811 "src/parser.y"
                                                            {
        if (strcmp((yyvsp[-1].text), "shape") != 0) {
            char message[160];
            snprintf(message, sizeof message, "a shape ends with `end shape`, not `end %s`", (yyvsp[-1].text));
            report_syntax_error(ctx, (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column, message);
            GB_REFUSE;
        }
        free((yyvsp[-1].text));
        shape_decl_note(ctx, (yyvsp[-5].text));
        (yyval.stmt) = ast_shape((yyvsp[-5].text), (yyvsp[-3].shape_body).fields, (yyvsp[-3].shape_body).methods, (yyvsp[-3].shape_body).method_count, (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 5685 "src/parser.tab.c"
    break;

  case 157: /* shape_body: %empty  */
#line 1825 "src/parser.y"
             { (yyval.shape_body) = ast_shape_body_empty(); }
#line 5691 "src/parser.tab.c"
    break;

  case 158: /* shape_body: shape_body NEWLINE  */
#line 1826 "src/parser.y"
                         { (yyval.shape_body) = (yyvsp[-1].shape_body); }
#line 5697 "src/parser.tab.c"
    break;

  case 159: /* shape_body: shape_body shape_field  */
#line 1827 "src/parser.y"
                             { (yyval.shape_body) = ast_shape_body_add_field((yyvsp[-1].shape_body), (yyvsp[0].shape_field)); }
#line 5703 "src/parser.tab.c"
    break;

  case 160: /* shape_body: shape_body function_statement  */
#line 1828 "src/parser.y"
                                    {
        if ((yyvsp[0].stmt)->as.function.object) {
            report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                "a method in a shape is named alone: write `function deposit(...)`, "
                                "and it is the shape's own");
            GB_REFUSE;
        }
        (yyval.shape_body) = ast_shape_body_add_method((yyvsp[-1].shape_body), ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column,
                                                          (yylsp[0]).last_line, (yylsp[0]).last_column));
      }
#line 5718 "src/parser.tab.c"
    break;

  case 161: /* shape_field: dot_field_name COLON type_lock NEWLINE  */
#line 1841 "src/parser.y"
                                             {
        if (!type_lock_check_as(ctx, (yyvsp[-3].text), (yyvsp[-1].type_lock).name, (yyvsp[-1].type_lock).arg, (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                                (yylsp[-1]).last_line, (yylsp[-1]).last_column, 1)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-3].text), (yyvsp[-1].type_lock), NULL, AST_FIELD_POLICY_COPY, NULL, (yylsp[-3]).first_line, (yylsp[-3]).first_column };
      }
#line 5728 "src/parser.tab.c"
    break;

  case 162: /* shape_field: dot_field_name COLON type_lock OP_EQ expression NEWLINE  */
#line 1846 "src/parser.y"
                                                              {
        if (!type_lock_check_as(ctx, (yyvsp[-5].text), (yyvsp[-3].type_lock).name, (yyvsp[-3].type_lock).arg, (yylsp[-3]).first_line, (yylsp[-3]).first_column,
                                (yylsp[-3]).last_line, (yylsp[-3]).last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, (yyvsp[-5].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-5].text), (yyvsp[-3].type_lock), (yyvsp[-1].expr), AST_FIELD_POLICY_COPY, NULL, (yylsp[-5]).first_line, (yylsp[-5]).first_column };
      }
#line 5740 "src/parser.tab.c"
    break;

  case 163: /* shape_field: dot_field_name OP_EQ expression NEWLINE  */
#line 1853 "src/parser.y"
                                              {
        if (!shape_default_check(ctx, (yyvsp[-3].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-3].text), ast_type_lock(NULL, NULL, 0, 0), (yyvsp[-1].expr), AST_FIELD_POLICY_COPY, NULL,
                              (yylsp[-3]).first_line, (yylsp[-3]).first_column };
      }
#line 5751 "src/parser.tab.c"
    break;

  case 164: /* shape_field: dot_field_name LPAREN field_policy RPAREN COLON type_lock NEWLINE  */
#line 1859 "src/parser.y"
                                                                        {
        if (!type_lock_check_as(ctx, (yyvsp[-6].text), (yyvsp[-1].type_lock).name, (yyvsp[-1].type_lock).arg, (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                                (yylsp[-1]).last_line, (yylsp[-1]).last_column, 1)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-6].text), (yyvsp[-1].type_lock), NULL, (yyvsp[-4].field_policy).policy, (yyvsp[-4].field_policy).reset_expr, (yylsp[-6]).first_line, (yylsp[-6]).first_column };
      }
#line 5761 "src/parser.tab.c"
    break;

  case 165: /* shape_field: dot_field_name LPAREN field_policy RPAREN COLON type_lock OP_EQ expression NEWLINE  */
#line 1864 "src/parser.y"
                                                                                         {
        if (!type_lock_check_as(ctx, (yyvsp[-8].text), (yyvsp[-3].type_lock).name, (yyvsp[-3].type_lock).arg, (yylsp[-3]).first_line, (yylsp[-3]).first_column,
                                (yylsp[-3]).last_line, (yylsp[-3]).last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, (yyvsp[-8].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-8].text), (yyvsp[-3].type_lock), (yyvsp[-1].expr), (yyvsp[-6].field_policy).policy, (yyvsp[-6].field_policy).reset_expr, (yylsp[-8]).first_line, (yylsp[-8]).first_column };
      }
#line 5773 "src/parser.tab.c"
    break;

  case 166: /* shape_field: dot_field_name LPAREN field_policy RPAREN OP_EQ expression NEWLINE  */
#line 1871 "src/parser.y"
                                                                         {
        if (!shape_default_check(ctx, (yyvsp[-6].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-6].text), ast_type_lock(NULL, NULL, 0, 0), (yyvsp[-1].expr), (yyvsp[-4].field_policy).policy, (yyvsp[-4].field_policy).reset_expr,
                              (yylsp[-6]).first_line, (yylsp[-6]).first_column };
      }
#line 5784 "src/parser.tab.c"
    break;

  case 167: /* gsql_block: DATABASE_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE  */
#line 1884 "src/parser.y"
                                                                  {
        (yyval.stmt) = ast_database((yyvsp[-4].text), (yyvsp[-2].record_field_list), (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 5792 "src/parser.tab.c"
    break;

  case 168: /* gsql_block: DATABASE_OPEN IDENT LPAREN RPAREN NEWLINE  */
#line 1887 "src/parser.y"
                                                {
        (yyval.stmt) = ast_database((yyvsp[-3].text), ast_record_field_list_empty(), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 5800 "src/parser.tab.c"
    break;

  case 169: /* gsql_block: SQL_OPEN IDENT ON IDENT NEWLINE SQL_TEXT END IDENT NEWLINE  */
#line 1890 "src/parser.y"
                                                                 {
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_sql((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].text), (yylsp[-3]).first_line, (yylsp[-3]).first_column, (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5809 "src/parser.tab.c"
    break;

  case 170: /* gsql_block: SQL_OPEN IDENT ON IDENT DOT IDENT NEWLINE SQL_TEXT END IDENT NEWLINE  */
#line 1896 "src/parser.y"
                                                                           {
        free((yyvsp[-1].text));
        size_t qn = strlen((yyvsp[-7].text)) + strlen((yyvsp[-5].text)) + 2;
        char *q = malloc(qn);
        if (!q) {
            abort();
        }
        snprintf(q, qn, "%s.%s", (yyvsp[-7].text), (yyvsp[-5].text));
        free((yyvsp[-7].text));
        free((yyvsp[-5].text));
        (yyval.stmt) = ast_sql((yyvsp[-9].text), q, (yyvsp[-3].text), (yylsp[-3]).first_line, (yylsp[-3]).first_column, (yylsp[-10]).first_line, (yylsp[-10]).first_column);
      }
#line 5826 "src/parser.tab.c"
    break;

  case 171: /* window_block: WINDOW_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 1911 "src/parser.y"
                                                                                                   {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-8].text), (yyvsp[-6].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), NULL, NULL, NULL, (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 5835 "src/parser.tab.c"
    break;

  case 172: /* window_block: WINDOW_OPEN IDENT LPAREN RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 1915 "src/parser.y"
                                                                                 {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-7].text), ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text), NULL, NULL, NULL,
                        (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5845 "src/parser.tab.c"
    break;

  case 173: /* window_block: WINDOW_OPEN IDENT LPAREN record_field_list RPAREN TO IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 1925 "src/parser.y"
                                                                                                                  {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-11].text), (yyvsp[-9].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text),
                        (yylsp[-12]).first_line, (yylsp[-12]).first_column);
      }
#line 5855 "src/parser.tab.c"
    break;

  case 174: /* window_item_list: %empty  */
#line 1933 "src/parser.y"
             { (yyval.window_item_list) = ast_window_item_list_empty(); }
#line 5861 "src/parser.tab.c"
    break;

  case 175: /* window_item_list: window_item_list NEWLINE  */
#line 1934 "src/parser.y"
                               { (yyval.window_item_list) = (yyvsp[-1].window_item_list); }
#line 5867 "src/parser.tab.c"
    break;

  case 176: /* window_item_list: window_item_list window_item  */
#line 1935 "src/parser.y"
                                   { (yyval.window_item_list) = ast_window_item_list_append((yyvsp[-1].window_item_list), (yyvsp[0].window_item)); }
#line 5873 "src/parser.tab.c"
    break;

  case 177: /* window_item: IDENT LPAREN RPAREN NEWLINE  */
#line 1940 "src/parser.y"
                                  {
        if (gb_window_word_is_container((yyvsp[-3].text)) && strlen((yyvsp[-3].text)) < sizeof ctx->empty_container) {
            snprintf(ctx->empty_container, sizeof ctx->empty_container, "%s", (yyvsp[-3].text));
            ctx->empty_container_line = (yylsp[-3]).first_line;
            ctx->empty_container_parens = (yylsp[-2]).first_column;
            ctx->empty_container_parens_end = (yylsp[-1]).last_column;
        }
        (yyval.window_item) = ast_window_leaf((yyvsp[-3].text), NULL, ast_record_field_list_empty(),
                             (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 5888 "src/parser.tab.c"
    break;

  case 178: /* window_item: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE  */
#line 1951 "src/parser.y"
                                                          {
        (yyval.window_item) = ast_window_leaf((yyvsp[-5].text), (yyvsp[-4].text), (yyvsp[-2].record_field_list), (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 5896 "src/parser.tab.c"
    break;

  case 179: /* window_item: IDENT IDENT LPAREN RPAREN NEWLINE  */
#line 1955 "src/parser.y"
                                        {
        (yyval.window_item) = ast_window_leaf((yyvsp[-4].text), (yyvsp[-3].text), ast_record_field_list_empty(),
                             (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 5905 "src/parser.tab.c"
    break;

  case 180: /* window_item: IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 1960 "src/parser.y"
                                                       {
        (yyval.window_item) = ast_window_container((yyvsp[-5].text), NULL, ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                  (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 5914 "src/parser.tab.c"
    break;

  case 181: /* window_item: IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 1965 "src/parser.y"
                                                                                       {
        (yyval.window_item) = ast_window_container((yyvsp[-8].text), NULL, (yyvsp[-6].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5922 "src/parser.tab.c"
    break;

  case 182: /* window_item: IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 1979 "src/parser.y"
                                                             {
        (yyval.window_item) = ast_window_named_form((yyvsp[-6].text), (yyvsp[-5].text), NULL, NULL, NULL, (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 5931 "src/parser.tab.c"
    break;

  case 183: /* window_item: IDENT IDENT STRING NEWLINE window_item_list END IDENT NEWLINE  */
#line 1994 "src/parser.y"
                                                                    {
        (yyval.window_item) = ast_window_named_container((yyvsp[-7].text), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                        (yylsp[-7]).first_line, (yylsp[-7]).first_column);
      }
#line 5940 "src/parser.tab.c"
    break;

  case 184: /* window_item: IDENT IDENT STRING LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 2005 "src/parser.y"
                                                                                                    {
        (yyval.window_item) = ast_window_named_container((yyvsp[-10].text), (yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                        (yylsp[-10]).first_line, (yylsp[-10]).first_column);
        (yyval.window_item)->options = (yyvsp[-6].record_field_list);
      }
#line 5950 "src/parser.tab.c"
    break;

  case 185: /* window_item: IDENT STRING NEWLINE window_item_list END IDENT NEWLINE  */
#line 2011 "src/parser.y"
                                                              {
        (yyval.window_item) = ast_window_container((yyvsp[-6].text), (yyvsp[-5].text), ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                  (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 5959 "src/parser.tab.c"
    break;

  case 186: /* window_item: IDENT TO IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 2022 "src/parser.y"
                                                                      {
        (yyval.window_item) = ast_window_form((yyvsp[-8].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                             (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5968 "src/parser.tab.c"
    break;

  case 187: /* window_item: IDENT IDENT TO IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 2037 "src/parser.y"
                                                                            {
        (yyval.window_item) = ast_window_named_form((yyvsp[-9].text), (yyvsp[-8].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 5977 "src/parser.tab.c"
    break;

  case 188: /* window_item: IDENT IDENT LPAREN record_field_list RPAREN TO IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 2050 "src/parser.y"
                                                                                                            {
        (yyval.window_item) = ast_window_named_form((yyvsp[-12].text), (yyvsp[-11].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-12]).first_line, (yylsp[-12]).first_column);
        (yyval.window_item)->options = (yyvsp[-9].record_field_list);
      }
#line 5987 "src/parser.tab.c"
    break;

  case 189: /* window_item: ON IDENT DOT IDENT NEWLINE statement_list END ON NEWLINE  */
#line 2056 "src/parser.y"
                                                               {
        (yyval.window_item) = ast_window_handler((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].stmt_list), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5995 "src/parser.tab.c"
    break;

  case 190: /* server_item_list: %empty  */
#line 2062 "src/parser.y"
             { (yyval.server_item_list) = ast_server_item_list_empty(); }
#line 6001 "src/parser.tab.c"
    break;

  case 191: /* server_item_list: server_item_list NEWLINE  */
#line 2063 "src/parser.y"
                               { (yyval.server_item_list) = (yyvsp[-1].server_item_list); }
#line 6007 "src/parser.tab.c"
    break;

  case 192: /* server_item_list: server_item_list server_item  */
#line 2064 "src/parser.y"
                                   { (yyval.server_item_list) = ast_server_item_list_append((yyvsp[-1].server_item_list), (yyvsp[0].server_item)); }
#line 6013 "src/parser.tab.c"
    break;

  case 193: /* server_item: IDENT server_string_list NEWLINE  */
#line 2068 "src/parser.y"
                                       {
        (yyval.server_item) = ast_server_directive((yyvsp[-2].text), (yyvsp[-1].name_list), (yylsp[-2]).first_line, (yylsp[-2]).first_column);
      }
#line 6021 "src/parser.tab.c"
    break;

  case 194: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN NEWLINE statement_list END IDENT NEWLINE  */
#line 2071 "src/parser.y"
                                                                                             {
        (yyval.server_item) = ast_server_handler((yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list), (yyvsp[-1].text), (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 6029 "src/parser.tab.c"
    break;

  case 195: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END IDENT NEWLINE  */
#line 2078 "src/parser.y"
                                                                                                             {
        char who[400];
        snprintf(who, sizeof who, "%s \"%s\"(...)", (yyvsp[-11].text), (yyvsp[-10].text));
        if (!type_lock_check(ctx, who, (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                             (yylsp[-5]).last_line, (yylsp[-5]).last_column)) {
            GB_REFUSE;
        }
        (yyval.server_item) = ast_server_handler((yyvsp[-11].text), (yyvsp[-10].text), (yyvsp[-8].name_list), (yyvsp[-3].stmt_list), (yyvsp[-1].text), (yylsp[-11]).first_line, (yylsp[-11]).first_column);
        (yyval.server_item)->returns = (yyvsp[-5].type_lock);
      }
#line 6044 "src/parser.tab.c"
    break;

  case 196: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN IDENT NEWLINE statement_list END IDENT NEWLINE  */
#line 2092 "src/parser.y"
                                                                                                   {
        if (!handler_word_is_public(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column, (yylsp[-5]).last_line,
                                    (yylsp[-5]).last_column)) {
            GB_REFUSE;
        }
        free((yyvsp[-5].text));
        (yyval.server_item) = ast_server_handler((yyvsp[-10].text), (yyvsp[-9].text), (yyvsp[-7].name_list), (yyvsp[-3].stmt_list), (yyvsp[-1].text), (yylsp[-10]).first_line, (yylsp[-10]).first_column);
        (yyval.server_item)->is_public = 1;
      }
#line 6058 "src/parser.tab.c"
    break;

  case 197: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN COLON type_lock IDENT NEWLINE statement_list END IDENT NEWLINE  */
#line 2101 "src/parser.y"
                                                                                                                   {
        char who[400];
        snprintf(who, sizeof who, "%s \"%s\"(...)", (yyvsp[-12].text), (yyvsp[-11].text));
        if (!type_lock_check(ctx, who, (yyvsp[-6].type_lock).name, (yyvsp[-6].type_lock).arg, (yylsp[-6]).first_line, (yylsp[-6]).first_column,
                             (yylsp[-6]).last_line, (yylsp[-6]).last_column) ||
            !handler_word_is_public(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column, (yylsp[-5]).last_line,
                                    (yylsp[-5]).last_column)) {
            GB_REFUSE;
        }
        free((yyvsp[-5].text));
        (yyval.server_item) = ast_server_handler((yyvsp[-12].text), (yyvsp[-11].text), (yyvsp[-9].name_list), (yyvsp[-3].stmt_list), (yyvsp[-1].text), (yylsp[-12]).first_line, (yylsp[-12]).first_column);
        (yyval.server_item)->returns = (yyvsp[-6].type_lock);
        (yyval.server_item)->is_public = 1;
      }
#line 6077 "src/parser.tab.c"
    break;

  case 198: /* server_item: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE server_item_list END IDENT NEWLINE  */
#line 2115 "src/parser.y"
                                                                                             {
        (yyval.server_item) = ast_server_site((yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-6].record_field_list), (yyvsp[-3].server_item_list), (yyvsp[-1].text), (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 6085 "src/parser.tab.c"
    break;

  case 199: /* server_item: IDENT IDENT LPAREN RPAREN NEWLINE server_item_list END IDENT NEWLINE  */
#line 2118 "src/parser.y"
                                                                           {
        (yyval.server_item) = ast_server_site((yyvsp[-8].text), (yyvsp[-7].text), ast_record_field_list_empty(), (yyvsp[-3].server_item_list), (yyvsp[-1].text), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 6093 "src/parser.tab.c"
    break;

  case 200: /* server_item: ON IDENT NEWLINE statement_list END ON NEWLINE  */
#line 2121 "src/parser.y"
                                                     {
        (yyval.server_item) = ast_server_hook((yyvsp[-5].text), (yyvsp[-3].stmt_list), (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 6101 "src/parser.tab.c"
    break;

  case 201: /* server_string_list: STRING  */
#line 2127 "src/parser.y"
             { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 6107 "src/parser.tab.c"
    break;

  case 202: /* server_string_list: server_string_list COMMA STRING  */
#line 2128 "src/parser.y"
                                      { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 6113 "src/parser.tab.c"
    break;

  case 203: /* watch_target_path: variable_name  */
#line 2132 "src/parser.y"
                    { (yyval.text) = (yyvsp[0].text); }
#line 6119 "src/parser.tab.c"
    break;

  case 204: /* watch_target_path: watch_target_path DOT IDENT  */
#line 2133 "src/parser.y"
                                  { (yyval.text) = join_watch_path((yyvsp[-2].text), (yyvsp[0].text)); }
#line 6125 "src/parser.tab.c"
    break;

  case 205: /* without_watchers_statement: WITHOUT WATCHERS NEWLINE statement_list END WITHOUT NEWLINE  */
#line 2137 "src/parser.y"
                                                                  {
        (yyval.stmt) = ast_without_watchers((yyvsp[-3].stmt_list));
      }
#line 6133 "src/parser.tab.c"
    break;

  case 206: /* on_error_statement: ON ERROR_VALUE GOTO IDENT  */
#line 2143 "src/parser.y"
                                { (yyval.stmt) = ast_on_error_goto((yyvsp[0].text)); }
#line 6139 "src/parser.tab.c"
    break;

  case 207: /* on_error_statement: ON ERROR_VALUE GOTO NEXT  */
#line 2144 "src/parser.y"
                               { (yyval.stmt) = ast_on_error_goto_next(); }
#line 6145 "src/parser.tab.c"
    break;

  case 208: /* on_error_statement: ON ERROR_VALUE STOP  */
#line 2145 "src/parser.y"
                          { (yyval.stmt) = ast_on_error_stop(); }
#line 6151 "src/parser.tab.c"
    break;

  case 209: /* on_error_statement: ON IDENT GOTO NEXT  */
#line 2146 "src/parser.y"
                         {
        if (!warn_channel_ok(ctx, (yyvsp[-2].text), (yylsp[-2]).first_line, (yylsp[-2]).first_column)) { GB_REFUSE; }
        free((yyvsp[-2].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_NEXT);
      }
#line 6161 "src/parser.tab.c"
    break;

  case 210: /* on_error_statement: ON IDENT GOTO IDENT  */
#line 2151 "src/parser.y"
                          {
        /* A warning fires from a statement that SUCCEEDED, so a label jump
         * would mean leaving successful code on an advisory signal. Refused
         * BY NAME rather than as a bare syntax error. */
        if (!warn_channel_ok(ctx, (yyvsp[-2].text), (yylsp[-2]).first_line, (yylsp[-2]).first_column)) { GB_REFUSE; }
        report_diag(ctx, GB_DIAG_PARSE_ERROR, (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                    (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                    "on warning has no goto-label form: a warning does not abandon "
                    "its statement, so there is nothing to jump away from "
                    "(use goto next, stop, ignore or print)");
        free((yyvsp[-2].text)); free((yyvsp[0].text));
        (yyvsp[-2].text) = NULL; (yyvsp[0].text) = NULL;
        (yyval.stmt) = NULL;   /* never used: YYERROR discards it, but bison asks every rule to set one */
        GB_REFUSE;
      }
#line 6181 "src/parser.tab.c"
    break;

  case 211: /* on_error_statement: ON IDENT STOP  */
#line 2166 "src/parser.y"
                    {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_STOP);
      }
#line 6191 "src/parser.tab.c"
    break;

  case 212: /* on_error_statement: ON IDENT PRINT  */
#line 2171 "src/parser.y"
                     {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_PRINT);
      }
#line 6201 "src/parser.tab.c"
    break;

  case 213: /* on_error_statement: ON IDENT IDENT  */
#line 2176 "src/parser.y"
                     {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        int mode = warn_mode_word(ctx, (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column);
        if (mode < 0) { free((yyvsp[-1].text)); free((yyvsp[0].text)); (yyvsp[-1].text) = NULL; (yyvsp[0].text) = NULL; GB_REFUSE; }
        free((yyvsp[-1].text)); free((yyvsp[0].text));
        (yyval.stmt) = ast_on_warning(mode);
      }
#line 6213 "src/parser.tab.c"
    break;

  case 214: /* error_statement: ERROR_VALUE expression  */
#line 2186 "src/parser.y"
                             { (yyval.stmt) = ast_error((yyvsp[0].expr)); }
#line 6219 "src/parser.tab.c"
    break;

  case 215: /* return_statement: RETURN  */
#line 2190 "src/parser.y"
             { (yyval.stmt) = ast_return(NULL); }
#line 6225 "src/parser.tab.c"
    break;

  case 216: /* return_statement: RETURN expression  */
#line 2191 "src/parser.y"
                        { (yyval.stmt) = ast_return((yyvsp[0].expr)); }
#line 6231 "src/parser.tab.c"
    break;

  case 217: /* label_statement: variable_name COLON  */
#line 2195 "src/parser.y"
                          { (yyval.stmt) = ast_label((yyvsp[-1].text)); }
#line 6237 "src/parser.tab.c"
    break;

  case 218: /* goto_statement: GOTO variable_name  */
#line 2202 "src/parser.y"
                         { (yyval.stmt) = ast_goto((yyvsp[0].text)); }
#line 6243 "src/parser.tab.c"
    break;

  case 219: /* gosub_statement: GOSUB variable_name  */
#line 2206 "src/parser.y"
                          { (yyval.stmt) = ast_gosub((yyvsp[0].text)); }
#line 6249 "src/parser.tab.c"
    break;

  case 220: /* break_statement: BREAK  */
#line 2215 "src/parser.y"
            { (yyval.stmt) = ast_break(NULL); }
#line 6255 "src/parser.tab.c"
    break;

  case 221: /* break_statement: BREAK IDENT  */
#line 2216 "src/parser.y"
                  { (yyval.stmt) = ast_break((yyvsp[0].text)); }
#line 6261 "src/parser.tab.c"
    break;

  case 222: /* continue_statement: CONTINUE  */
#line 2220 "src/parser.y"
               { (yyval.stmt) = ast_continue(NULL); }
#line 6267 "src/parser.tab.c"
    break;

  case 223: /* continue_statement: CONTINUE IDENT  */
#line 2221 "src/parser.y"
                     { (yyval.stmt) = ast_continue((yyvsp[0].text)); }
#line 6273 "src/parser.tab.c"
    break;

  case 224: /* if_statement: IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2225 "src/parser.y"
                                                              {
        (yyval.stmt) = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        (yyval.stmt)->as.if_stmt.else_body = (yyvsp[0].stmt_list);
      }
#line 6282 "src/parser.tab.c"
    break;

  case 225: /* if_statement: IF expression THEN inline_statement NEWLINE if_inline_tail  */
#line 2229 "src/parser.y"
                                                                 {
        (yyval.stmt) = ast_if((yyvsp[-4].expr), ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-2].stmt)));
        (yyval.stmt)->as.if_stmt.else_body = (yyvsp[0].stmt_list);
      }
#line 6291 "src/parser.tab.c"
    break;

  case 226: /* if_block_tail: END IF NEWLINE  */
#line 2236 "src/parser.y"
                     {
        (yyval.stmt_list) = ast_stmt_list_empty();
      }
#line 6299 "src/parser.tab.c"
    break;

  case 227: /* if_block_tail: ELSE inline_statement NEWLINE  */
#line 2239 "src/parser.y"
                                    {
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-1].stmt));
      }
#line 6307 "src/parser.tab.c"
    break;

  case 228: /* if_block_tail: ELSE NEWLINE statement_list END IF NEWLINE  */
#line 2242 "src/parser.y"
                                                 {
        (yyval.stmt_list) = (yyvsp[-3].stmt_list);
      }
#line 6315 "src/parser.tab.c"
    break;

  case 229: /* if_block_tail: ELSE IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2251 "src/parser.y"
                                                                   {
        AstStmt *inner = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6327 "src/parser.tab.c"
    break;

  case 230: /* if_inline_tail: %empty  */
#line 2261 "src/parser.y"
                                   {
        (yyval.stmt_list) = ast_stmt_list_empty();
      }
#line 6335 "src/parser.tab.c"
    break;

  case 231: /* if_inline_tail: ELSE inline_statement NEWLINE  */
#line 2264 "src/parser.y"
                                    {
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-1].stmt));
      }
#line 6343 "src/parser.tab.c"
    break;

  case 232: /* if_inline_tail: ELSE NEWLINE statement_list END IF NEWLINE  */
#line 2267 "src/parser.y"
                                                 {
        (yyval.stmt_list) = (yyvsp[-3].stmt_list);
      }
#line 6351 "src/parser.tab.c"
    break;

  case 233: /* if_inline_tail: ELSE IF expression THEN inline_statement NEWLINE if_inline_tail  */
#line 2273 "src/parser.y"
                                                                      {
        AstStmt *inner = ast_if((yyvsp[-4].expr), ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-2].stmt)));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6363 "src/parser.tab.c"
    break;

  case 234: /* if_inline_tail: ELSE IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2280 "src/parser.y"
                                                                   {
        AstStmt *inner = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6375 "src/parser.tab.c"
    break;

  case 235: /* inline_statement: assignment  */
#line 2290 "src/parser.y"
                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6381 "src/parser.tab.c"
    break;

  case 236: /* inline_statement: print_statement  */
#line 2291 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6387 "src/parser.tab.c"
    break;

  case 237: /* inline_statement: call_statement  */
#line 2292 "src/parser.y"
                     { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6393 "src/parser.tab.c"
    break;

  case 238: /* inline_statement: use_statement  */
#line 2293 "src/parser.y"
                    { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6399 "src/parser.tab.c"
    break;

  case 239: /* inline_statement: on_error_statement  */
#line 2294 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6405 "src/parser.tab.c"
    break;

  case 240: /* inline_statement: error_statement  */
#line 2295 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6411 "src/parser.tab.c"
    break;

  case 241: /* inline_statement: return_statement  */
#line 2296 "src/parser.y"
                       { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6417 "src/parser.tab.c"
    break;

  case 242: /* inline_statement: goto_statement  */
#line 2297 "src/parser.y"
                     { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6423 "src/parser.tab.c"
    break;

  case 243: /* inline_statement: gosub_statement  */
#line 2298 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6429 "src/parser.tab.c"
    break;

  case 244: /* inline_statement: break_statement  */
#line 2299 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6435 "src/parser.tab.c"
    break;

  case 245: /* inline_statement: continue_statement  */
#line 2300 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6441 "src/parser.tab.c"
    break;

  case 246: /* expression: conditional_expression  */
#line 2308 "src/parser.y"
                             { (yyval.expr) = (yyvsp[0].expr); }
#line 6447 "src/parser.tab.c"
    break;

  case 247: /* expression: TRY expression  */
#line 2309 "src/parser.y"
                     { (yyval.expr) = expr_at(ast_unary(copy_const("try"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6453 "src/parser.tab.c"
    break;

  case 248: /* conditional_expression: or_expression  */
#line 2313 "src/parser.y"
                    { (yyval.expr) = (yyvsp[0].expr); }
#line 6459 "src/parser.tab.c"
    break;

  case 249: /* conditional_expression: or_expression IF or_expression ELSE conditional_expression  */
#line 2314 "src/parser.y"
                                                                 {
        (yyval.expr) = expr_at(ast_conditional((yyvsp[-2].expr), (yyvsp[-4].expr), (yyvsp[0].expr)), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 6467 "src/parser.tab.c"
    break;

  case 250: /* or_expression: and_expression  */
#line 2320 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6473 "src/parser.tab.c"
    break;

  case 251: /* or_expression: or_expression OR and_expression  */
#line 2321 "src/parser.y"
                                      { (yyval.expr) = expr_at(ast_binary(copy_const("or"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6479 "src/parser.tab.c"
    break;

  case 252: /* and_expression: not_expression  */
#line 2325 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6485 "src/parser.tab.c"
    break;

  case 253: /* and_expression: and_expression AND not_expression  */
#line 2326 "src/parser.y"
                                        { (yyval.expr) = expr_at(ast_binary(copy_const("and"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6491 "src/parser.tab.c"
    break;

  case 254: /* not_expression: comparison_expression  */
#line 2348 "src/parser.y"
                            { (yyval.expr) = (yyvsp[0].expr); }
#line 6497 "src/parser.tab.c"
    break;

  case 255: /* not_expression: NOT not_expression  */
#line 2349 "src/parser.y"
                         { (yyval.expr) = expr_at(ast_unary(copy_const("not"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6503 "src/parser.tab.c"
    break;

  case 256: /* comparison_expression: set_expression  */
#line 2353 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6509 "src/parser.tab.c"
    break;

  case 257: /* comparison_expression: set_expression comparison_operator set_expression  */
#line 2354 "src/parser.y"
                                                        { (yyval.expr) = expr_at(ast_binary((yyvsp[-1].text), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6515 "src/parser.tab.c"
    break;

  case 258: /* comparison_expression: set_expression comparison_lens comparison_operator set_expression  */
#line 2355 "src/parser.y"
                                                                        {
        (yyval.expr) = expr_at(ast_binary((yyvsp[-1].text), (yyvsp[-2].modifier), (yyvsp[-3].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column);
      }
#line 6523 "src/parser.tab.c"
    break;

  case 259: /* set_expression: additive_expression  */
#line 2361 "src/parser.y"
                          { (yyval.expr) = (yyvsp[0].expr); }
#line 6529 "src/parser.tab.c"
    break;

  case 260: /* set_expression: set_expression EXCLUDING additive_expression  */
#line 2362 "src/parser.y"
                                                   { (yyval.expr) = expr_at(ast_binary(copy_const("excluding"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6535 "src/parser.tab.c"
    break;

  case 261: /* set_expression: set_expression INTERSECTING additive_expression  */
#line 2363 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_binary(copy_const("intersecting"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6541 "src/parser.tab.c"
    break;

  case 262: /* additive_expression: multiplicative_expression  */
#line 2367 "src/parser.y"
                                { (yyval.expr) = (yyvsp[0].expr); }
#line 6547 "src/parser.tab.c"
    break;

  case 263: /* additive_expression: additive_expression PLUS multiplicative_expression  */
#line 2368 "src/parser.y"
                                                         { (yyval.expr) = expr_at(ast_binary(copy_const("+"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6553 "src/parser.tab.c"
    break;

  case 264: /* additive_expression: additive_expression MINUS multiplicative_expression  */
#line 2369 "src/parser.y"
                                                          { (yyval.expr) = expr_at(ast_binary(copy_const("-"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6559 "src/parser.tab.c"
    break;

  case 265: /* multiplicative_expression: unary_expression  */
#line 2373 "src/parser.y"
                       { (yyval.expr) = (yyvsp[0].expr); }
#line 6565 "src/parser.tab.c"
    break;

  case 266: /* multiplicative_expression: multiplicative_expression STAR unary_expression  */
#line 2374 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_binary(copy_const("*"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6571 "src/parser.tab.c"
    break;

  case 267: /* multiplicative_expression: multiplicative_expression SLASH unary_expression  */
#line 2375 "src/parser.y"
                                                       { (yyval.expr) = expr_at(ast_binary(copy_const("/"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6577 "src/parser.tab.c"
    break;

  case 268: /* unary_expression: postfix_expression  */
#line 2379 "src/parser.y"
                         { (yyval.expr) = (yyvsp[0].expr); }
#line 6583 "src/parser.tab.c"
    break;

  case 269: /* unary_expression: MINUS unary_expression  */
#line 2380 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_unary(copy_const("-"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6589 "src/parser.tab.c"
    break;

  case 270: /* unary_expression: MODIFIER_PREFIX unary_expression  */
#line 2387 "src/parser.y"
                                       {
        (yyval.expr) = expr_at(ast_modifier_apply(parse_modifier_use((yyvsp[-1].text)), (yyvsp[0].expr)),
                     (yylsp[-1]).first_line, (yylsp[-1]).first_column);
      }
#line 6598 "src/parser.tab.c"
    break;

  case 271: /* unary_expression: NEW postfix_expression  */
#line 2391 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_new((yyvsp[0].expr), NULL), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6604 "src/parser.tab.c"
    break;

  case 272: /* unary_expression: NEW postfix_expression WITH record_literal  */
#line 2392 "src/parser.y"
                                                 { (yyval.expr) = expr_at(ast_new((yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-3]).first_line, (yylsp[-3]).first_column); }
#line 6610 "src/parser.tab.c"
    break;

  case 273: /* unary_expression: SPAWN IDENT LPAREN argument_list_opt RPAREN  */
#line 2393 "src/parser.y"
                                                  { (yyval.expr) = expr_at(ast_spawn((yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 6616 "src/parser.tab.c"
    break;

  case 274: /* postfix_expression: primary  */
#line 2397 "src/parser.y"
              { (yyval.expr) = (yyvsp[0].expr); }
#line 6622 "src/parser.tab.c"
    break;

  case 275: /* postfix_expression: postfix_expression LBRACKET expression RBRACKET  */
#line 2398 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_index((yyvsp[-3].expr), (yyvsp[-1].expr)), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6628 "src/parser.tab.c"
    break;

  case 276: /* postfix_expression: postfix_expression LBRACKET expression COMMA argument_list RBRACKET  */
#line 2402 "src/parser.y"
                                                                          {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[-3].expr));
        for (size_t i = 0; i < (yyvsp[-1].expr_list).count; i++) {
            items = ast_expr_list_append(items, (yyvsp[-1].expr_list).items[i]);
        }
        free((yyvsp[-1].expr_list).items);
        (yyval.expr) = expr_at(ast_index_list((yyvsp[-5].expr), items), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6641 "src/parser.tab.c"
    break;

  case 277: /* postfix_expression: postfix_expression DOT dot_field_name  */
#line 2410 "src/parser.y"
                                            { (yyval.expr) = expr_at(ast_field((yyvsp[-2].expr), (yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6647 "src/parser.tab.c"
    break;

  case 278: /* postfix_expression: postfix_expression PATH_LBRACE projection_names RBRACE  */
#line 2415 "src/parser.y"
                                                             {
        (yyval.expr) = expr_at(ast_project((yyvsp[-3].expr), (yyvsp[-1].name_list)), (yylsp[-2]).first_line, (yylsp[-2]).first_column);
      }
#line 6655 "src/parser.tab.c"
    break;

  case 279: /* postfix_expression: postfix_expression DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 2418 "src/parser.y"
                                                                   {
        /* Method call on an expression receiver where the method name is a bare
         * IDENT (the receiver ends in ) or ], e.g. make().show(), a[0].show()). */
        (yyval.expr) = expr_at(ast_method_call((yyvsp[-5].expr), (yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6665 "src/parser.tab.c"
    break;

  case 280: /* postfix_expression: postfix_expression DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2423 "src/parser.y"
                                                                             {
        /* Method call on an expression receiver where the lexer folded the final
         * `field.method(` into one QUALIFIED_IDENT (e.g. a.b.method(): the
         * `b.method` is a QUALIFIED_IDENT following `a DOT`). Split it: the field
         * extends the receiver, the tail is the method name. */
        char *field = NULL;
        char *method = NULL;
        split_qualified_ident((yyvsp[-3].text), &field, &method);
        AstExpr *recv = expr_at(ast_field((yyvsp[-5].expr), field), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
        (yyval.expr) = expr_at(ast_method_call(recv, method, (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6681 "src/parser.tab.c"
    break;

  case 281: /* comparison_operator: OP_EQ  */
#line 2437 "src/parser.y"
            { (yyval.text) = copy_const("="); }
#line 6687 "src/parser.tab.c"
    break;

  case 282: /* comparison_operator: OP_NE  */
#line 2438 "src/parser.y"
            { (yyval.text) = copy_const("!="); }
#line 6693 "src/parser.tab.c"
    break;

  case 283: /* comparison_operator: OP_GT  */
#line 2439 "src/parser.y"
            { (yyval.text) = copy_const(">"); }
#line 6699 "src/parser.tab.c"
    break;

  case 284: /* comparison_operator: OP_LT  */
#line 2440 "src/parser.y"
            { (yyval.text) = copy_const("<"); }
#line 6705 "src/parser.tab.c"
    break;

  case 285: /* comparison_operator: OP_GE  */
#line 2441 "src/parser.y"
            { (yyval.text) = copy_const(">="); }
#line 6711 "src/parser.tab.c"
    break;

  case 286: /* comparison_operator: OP_LE  */
#line 2442 "src/parser.y"
            { (yyval.text) = copy_const("<="); }
#line 6717 "src/parser.tab.c"
    break;

  case 287: /* comparison_operator: OP_NGT  */
#line 2443 "src/parser.y"
             { (yyval.text) = copy_const("!>"); }
#line 6723 "src/parser.tab.c"
    break;

  case 288: /* comparison_operator: OP_NLT  */
#line 2444 "src/parser.y"
             { (yyval.text) = copy_const("!<"); }
#line 6729 "src/parser.tab.c"
    break;

  case 289: /* comparison_operator: OP_NGE  */
#line 2445 "src/parser.y"
             { (yyval.text) = copy_const("!>="); }
#line 6735 "src/parser.tab.c"
    break;

  case 290: /* comparison_operator: OP_NLE  */
#line 2446 "src/parser.y"
             { (yyval.text) = copy_const("!<="); }
#line 6741 "src/parser.tab.c"
    break;

  case 291: /* primary: MODIFIER_VALUE  */
#line 2450 "src/parser.y"
                     {
        /* A DECLARATION IS NOT AN EXPRESSION CONTEXT, which is the line the
         * `server` block's literal-only head already draws. `type: {USD}`
         * names a type inside a `window`; `m = {USD}` is refused here rather
         * than becoming a 28th value kind with answers owed for rendering,
         * `encode` and comparison. See docs/qt_gui_design.md §5.2. */
        if (ctx->window_depth <= 0) {
            report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                (yylsp[0]).last_line, (yylsp[0]).last_column,
                                "a modifier names a type only inside a declaration; "
                                "apply it to something (`{USD}19.99`) or use a clause "
                                "(`x {USD}= 19.99`)");
            free((yyvsp[0].text));
            (yyvsp[0].text) = NULL;
            GB_REFUSE;
        }
        (yyval.expr) = expr_at(ast_string((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column);
      }
#line 6764 "src/parser.tab.c"
    break;

  case 292: /* primary: DOT dot_field_name  */
#line 2471 "src/parser.y"
                         { (yyval.expr) = expr_at(ast_column((yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6770 "src/parser.tab.c"
    break;

  case 293: /* primary: NUMBER  */
#line 2472 "src/parser.y"
             { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6776 "src/parser.tab.c"
    break;

  case 294: /* primary: WATCHERS LPAREN RPAREN  */
#line 2473 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_call(copy_const("watchers"), ast_expr_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6782 "src/parser.tab.c"
    break;

  case 295: /* primary: duration_terms  */
#line 2474 "src/parser.y"
                     {
        if ((yyvsp[0].duration).cells) {
            /* `40 columns` is the record `{ columns: 40 }`, a size the `ui`
             * backends convert; one term, a whole number of at least 1 */
            if ((yyvsp[0].duration).cells_mixed) {
                report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column,
                                    "a size in columns or rows is one term on its own, "
                                    "as `40 columns` or `12 rows`: it cannot join a duration or another size");
                GB_REFUSE;
            }
            if ((yyvsp[0].duration).cells_amount < 1 || (yyvsp[0].duration).cells_amount != floor((yyvsp[0].duration).cells_amount) || (yyvsp[0].duration).cells_amount > 100000) {
                report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column,
                                    "a size in columns or rows is a whole number from 1, as `40 columns`");
                GB_REFUSE;
            }
            AstRecordFieldList f = ast_record_field_list_empty();
            f = ast_record_field_list_append(f, copy_const((yyvsp[0].duration).cells == 1 ? "columns" : "rows"),
                                             expr_at(ast_number((yyvsp[0].duration).cells_amount, (long long)(yyvsp[0].duration).cells_amount, 1, 0),
                                                     (yylsp[0]).first_line, (yylsp[0]).first_column));
            (yyval.expr) = expr_at(ast_record(f), (yylsp[0]).first_line, (yylsp[0]).first_column);
        } else {
            (yyval.expr) = expr_at(ast_duration((yyvsp[0].duration)), (yylsp[0]).first_line, (yylsp[0]).first_column);
        }
      }
#line 6811 "src/parser.tab.c"
    break;

  case 296: /* primary: STRING  */
#line 2498 "src/parser.y"
             { (yyval.expr) = expr_at(ast_string((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6817 "src/parser.tab.c"
    break;

  case 297: /* primary: variable_name ident_suffix  */
#line 2499 "src/parser.y"
                                 {
        if ((yyvsp[0].ident_suffix).kind == IDENT_SUFFIX_CALL) {
            (yyval.expr) = expr_at(ast_call((yyvsp[-1].text), (yyvsp[0].ident_suffix).args), (yylsp[-1]).first_line, (yylsp[-1]).first_column);
        } else if ((yyvsp[0].ident_suffix).kind == IDENT_SUFFIX_FIELD) {
            (yyval.expr) = expr_at(ast_field(expr_at(ast_ident((yyvsp[-1].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column), (yyvsp[0].ident_suffix).name), (yylsp[0]).first_line, (yylsp[0]).first_column);
        } else if ((yyvsp[0].ident_suffix).kind == IDENT_SUFFIX_QUALIFIED_CALL) {
            (yyval.expr) = expr_at(ast_qualified_call((yyvsp[-1].text), (yyvsp[0].ident_suffix).name, (yyvsp[0].ident_suffix).args), (yylsp[0]).first_line, (yylsp[0]).first_column);
        } else if ((yyvsp[0].ident_suffix).kind == IDENT_SUFFIX_METHOD) {
            char *field = NULL;
            char *method = NULL;
            split_qualified_ident((yyvsp[0].ident_suffix).name, &field, &method);
            AstExpr *recv = expr_at(ast_field(expr_at(ast_ident((yyvsp[-1].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column), field), (yylsp[0]).first_line, (yylsp[0]).first_column);
            (yyval.expr) = expr_at(ast_method_call(recv, method, (yyvsp[0].ident_suffix).args), (yylsp[0]).first_line, (yylsp[0]).first_column);
        } else {
            (yyval.expr) = expr_at(ast_ident((yyvsp[-1].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column);
        }
      }
#line 6839 "src/parser.tab.c"
    break;

  case 298: /* primary: QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2516 "src/parser.y"
                                                      {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident((yyvsp[-3].text), &library, &name);
        (yyval.expr) = expr_at(ast_qualified_call(library, name, (yyvsp[-1].expr_list)), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 6850 "src/parser.tab.c"
    break;

  case 299: /* primary: ERROR_VALUE  */
#line 2522 "src/parser.y"
                  { (yyval.expr) = expr_at(ast_ident(copy_const("error")), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6856 "src/parser.tab.c"
    break;

  case 300: /* primary: TRUE  */
#line 2523 "src/parser.y"
           { (yyval.expr) = expr_at(ast_bool(1), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6862 "src/parser.tab.c"
    break;

  case 301: /* primary: FALSE  */
#line 2524 "src/parser.y"
            { (yyval.expr) = expr_at(ast_bool(0), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6868 "src/parser.tab.c"
    break;

  case 302: /* primary: NOTHING  */
#line 2525 "src/parser.y"
              { (yyval.expr) = expr_at(ast_null(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6874 "src/parser.tab.c"
    break;

  case 303: /* primary: UNKNOWN_VALUE  */
#line 2526 "src/parser.y"
                    { (yyval.expr) = expr_at(ast_unknown(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6880 "src/parser.tab.c"
    break;

  case 304: /* primary: LPAREN expression RPAREN  */
#line 2527 "src/parser.y"
                               { (yyval.expr) = (yyvsp[-1].expr); (yyval.expr)->parenthesized = 1; }
#line 6886 "src/parser.tab.c"
    break;

  case 305: /* primary: LBRACKET optional_newlines RBRACKET  */
#line 2528 "src/parser.y"
                                          { (yyval.expr) = expr_at(ast_array(ast_expr_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6892 "src/parser.tab.c"
    break;

  case 306: /* primary: LBRACKET optional_newlines array_argument_list optional_newlines RBRACKET  */
#line 2529 "src/parser.y"
                                                                                { (yyval.expr) = expr_at(ast_array((yyvsp[-2].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 6898 "src/parser.tab.c"
    break;

  case 307: /* primary: record_literal  */
#line 2530 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6904 "src/parser.tab.c"
    break;

  case 308: /* record_literal: LBRACE optional_newlines RBRACE  */
#line 2534 "src/parser.y"
                                      { (yyval.expr) = expr_at(ast_record(ast_record_field_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6910 "src/parser.tab.c"
    break;

  case 309: /* record_literal: LBRACE optional_newlines record_field_list optional_newlines RBRACE  */
#line 2535 "src/parser.y"
                                                                          { (yyval.expr) = expr_at(ast_record((yyvsp[-2].record_field_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 6916 "src/parser.tab.c"
    break;

  case 310: /* ident_suffix: %empty  */
#line 2539 "src/parser.y"
                          {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_NONE;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = ast_expr_list_empty();
      }
#line 6926 "src/parser.tab.c"
    break;

  case 311: /* ident_suffix: LPAREN argument_list_opt RPAREN  */
#line 2544 "src/parser.y"
                                      {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_CALL;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 6936 "src/parser.tab.c"
    break;

  case 312: /* ident_suffix: DOT dot_field_name ident_dot_suffix  */
#line 2549 "src/parser.y"
                                          {
        /* dot_field_name, not IDENT: a keyword is a legal FIELD name after a
         * dot, because nothing but a name can appear there. */
        (yyval.ident_suffix) = (yyvsp[0].ident_suffix);
        (yyval.ident_suffix).name = (yyvsp[-1].text);
      }
#line 6947 "src/parser.tab.c"
    break;

  case 313: /* ident_suffix: DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2555 "src/parser.y"
                                                          {
        /* var.field.method(args): the lexer folds the trailing `field.method(` into
         * one QUALIFIED_IDENT, so after `var DOT` we see it directly. This is the
         * first-dot case that the postfix `DOT QUALIFIED_IDENT` rule cannot reach
         * (the variable_name/ident_suffix path claims the first dot). */
        (yyval.ident_suffix).kind = IDENT_SUFFIX_METHOD;
        (yyval.ident_suffix).name = (yyvsp[-3].text);
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 6961 "src/parser.tab.c"
    break;

  case 314: /* ident_dot_suffix: %empty  */
#line 2567 "src/parser.y"
             {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_FIELD;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = ast_expr_list_empty();
      }
#line 6971 "src/parser.tab.c"
    break;

  case 315: /* ident_dot_suffix: LPAREN argument_list_opt RPAREN  */
#line 2572 "src/parser.y"
                                      {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_QUALIFIED_CALL;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 6981 "src/parser.tab.c"
    break;

  case 316: /* duration_terms: NUMBER IDENT  */
#line 2580 "src/parser.y"
                   {
        AstDuration duration = {0};
        char *bad = NULL;
        (yyval.duration) = duration_add_unit(duration, (yyvsp[-1].numlit).value, (yyvsp[0].text), &bad);
        if (bad) {
            duration_unit_error(ctx, bad, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                (yylsp[0]).last_line, (yylsp[0]).last_column);
            (yyvsp[0].text) = NULL;      /* duration_add_unit took the unit */
            GB_REFUSE;
        }
      }
#line 6997 "src/parser.tab.c"
    break;

  case 317: /* duration_terms: duration_terms NUMBER IDENT  */
#line 2591 "src/parser.y"
                                  {
        char *bad = NULL;
        (yyval.duration) = duration_add_unit((yyvsp[-2].duration), (yyvsp[-1].numlit).value, (yyvsp[0].text), &bad);
        if (bad) {
            duration_unit_error(ctx, bad, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                (yylsp[0]).last_line, (yylsp[0]).last_column);
            (yyvsp[0].text) = NULL;      /* duration_add_unit took the unit */
            GB_REFUSE;
        }
      }
#line 7012 "src/parser.tab.c"
    break;

  case 318: /* argument_list_opt: %empty  */
#line 2604 "src/parser.y"
             { (yyval.expr_list) = ast_expr_list_empty(); }
#line 7018 "src/parser.tab.c"
    break;

  case 319: /* argument_list_opt: argument_list  */
#line 2605 "src/parser.y"
                    { (yyval.expr_list) = (yyvsp[0].expr_list); }
#line 7024 "src/parser.tab.c"
    break;

  case 320: /* argument_list: expression  */
#line 2609 "src/parser.y"
                 { (yyval.expr_list) = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[0].expr)); }
#line 7030 "src/parser.tab.c"
    break;

  case 321: /* argument_list: argument_list COMMA expression  */
#line 2610 "src/parser.y"
                                     { (yyval.expr_list) = ast_expr_list_append((yyvsp[-2].expr_list), (yyvsp[0].expr)); }
#line 7036 "src/parser.tab.c"
    break;

  case 322: /* array_argument_list: expression  */
#line 2614 "src/parser.y"
                 { (yyval.expr_list) = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[0].expr)); }
#line 7042 "src/parser.tab.c"
    break;

  case 323: /* array_argument_list: array_argument_list COMMA optional_newlines expression  */
#line 2615 "src/parser.y"
                                                             { (yyval.expr_list) = ast_expr_list_append((yyvsp[-3].expr_list), (yyvsp[0].expr)); }
#line 7048 "src/parser.tab.c"
    break;

  case 324: /* parameter_list_opt: %empty  */
#line 2619 "src/parser.y"
             { (yyval.name_list) = ast_name_list_empty(); }
#line 7054 "src/parser.tab.c"
    break;

  case 325: /* parameter_list_opt: parameter_list  */
#line 2620 "src/parser.y"
                     { (yyval.name_list) = (yyvsp[0].name_list); }
#line 7060 "src/parser.tab.c"
    break;

  case 326: /* parameter_default: NUMBER  */
#line 2634 "src/parser.y"
             { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7066 "src/parser.tab.c"
    break;

  case 327: /* parameter_default: MINUS NUMBER  */
#line 2638 "src/parser.y"
                   { (yyval.expr) = expr_at(ast_number(-(yyvsp[0].numlit).value,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : -(yyvsp[0].numlit).exact,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : (yyvsp[0].numlit).is_exact,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : (yyvsp[0].numlit).scale),
                                  (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 7076 "src/parser.tab.c"
    break;

  case 328: /* parameter_default: PLUS NUMBER  */
#line 2643 "src/parser.y"
                  { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 7082 "src/parser.tab.c"
    break;

  case 329: /* parameter_default: STRING  */
#line 2644 "src/parser.y"
             { (yyval.expr) = expr_at(ast_string((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7088 "src/parser.tab.c"
    break;

  case 330: /* parameter_default: TRUE  */
#line 2645 "src/parser.y"
           { (yyval.expr) = expr_at(ast_bool(1), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7094 "src/parser.tab.c"
    break;

  case 331: /* parameter_default: FALSE  */
#line 2646 "src/parser.y"
            { (yyval.expr) = expr_at(ast_bool(0), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7100 "src/parser.tab.c"
    break;

  case 332: /* parameter_default: NOTHING  */
#line 2647 "src/parser.y"
              { (yyval.expr) = expr_at(ast_null(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7106 "src/parser.tab.c"
    break;

  case 333: /* parameter_default: UNKNOWN_VALUE  */
#line 2648 "src/parser.y"
                    { (yyval.expr) = expr_at(ast_unknown(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7112 "src/parser.tab.c"
    break;

  case 334: /* parameter_list: IDENT  */
#line 2652 "src/parser.y"
            { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 7118 "src/parser.tab.c"
    break;

  case 335: /* parameter_list: IDENT OP_EQ parameter_default  */
#line 2653 "src/parser.y"
                                    {
        (yyval.name_list) = ast_name_list_append_default(ast_name_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr));
      }
#line 7126 "src/parser.tab.c"
    break;

  case 336: /* parameter_list: parameter_list COMMA IDENT  */
#line 2656 "src/parser.y"
                                 { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 7132 "src/parser.tab.c"
    break;

  case 337: /* parameter_list: IDENT COLON type_lock  */
#line 2660 "src/parser.y"
                            {
        if (!type_lock_check(ctx, (yyvsp[-2].text), (yyvsp[0].type_lock).name, (yyvsp[0].type_lock).arg, (yylsp[0]).first_line, (yylsp[0]).first_column,
                             (yylsp[0]).last_line, (yylsp[0]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append(ast_name_list_empty(), (yyvsp[-2].text)), (yyvsp[0].type_lock));
      }
#line 7144 "src/parser.tab.c"
    break;

  case 338: /* parameter_list: IDENT COLON type_lock OP_EQ parameter_default  */
#line 2667 "src/parser.y"
                                                    {
        if (!type_lock_check(ctx, (yyvsp[-4].text), (yyvsp[-2].type_lock).name, (yyvsp[-2].type_lock).arg, (yylsp[-2]).first_line, (yylsp[-2]).first_column,
                             (yylsp[-2]).last_line, (yylsp[-2]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append_default(ast_name_list_empty(), (yyvsp[-4].text), (yyvsp[0].expr)), (yyvsp[-2].type_lock));
      }
#line 7156 "src/parser.tab.c"
    break;

  case 339: /* parameter_list: parameter_list COMMA IDENT COLON type_lock  */
#line 2674 "src/parser.y"
                                                 {
        if (!type_lock_check(ctx, (yyvsp[-2].text), (yyvsp[0].type_lock).name, (yyvsp[0].type_lock).arg, (yylsp[0]).first_line, (yylsp[0]).first_column,
                             (yylsp[0]).last_line, (yylsp[0]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append((yyvsp[-4].name_list), (yyvsp[-2].text)), (yyvsp[0].type_lock));
      }
#line 7168 "src/parser.tab.c"
    break;

  case 340: /* parameter_list: parameter_list COMMA IDENT COLON type_lock OP_EQ parameter_default  */
#line 2681 "src/parser.y"
                                                                         {
        if (!type_lock_check(ctx, (yyvsp[-4].text), (yyvsp[-2].type_lock).name, (yyvsp[-2].type_lock).arg, (yylsp[-2]).first_line, (yylsp[-2]).first_column,
                             (yylsp[-2]).last_line, (yylsp[-2]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append_default((yyvsp[-6].name_list), (yyvsp[-4].text), (yyvsp[0].expr)), (yyvsp[-2].type_lock));
      }
#line 7180 "src/parser.tab.c"
    break;

  case 341: /* parameter_list: parameter_list COMMA IDENT OP_EQ parameter_default  */
#line 2688 "src/parser.y"
                                                         {
        (yyval.name_list) = ast_name_list_append_default((yyvsp[-4].name_list), (yyvsp[-2].text), (yyvsp[0].expr));
      }
#line 7188 "src/parser.tab.c"
    break;

  case 342: /* field_name: dot_field_name  */
#line 2703 "src/parser.y"
                     { (yyval.text) = (yyvsp[0].text); }
#line 7194 "src/parser.tab.c"
    break;

  case 343: /* field_name: STRING  */
#line 2710 "src/parser.y"
             { (yyval.text) = (yyvsp[0].text); }
#line 7200 "src/parser.tab.c"
    break;

  case 344: /* projection_names: dot_field_name  */
#line 2719 "src/parser.y"
                     { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 7206 "src/parser.tab.c"
    break;

  case 345: /* projection_names: projection_names COMMA dot_field_name  */
#line 2720 "src/parser.y"
                                            { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 7212 "src/parser.tab.c"
    break;

  case 346: /* dot_field_name: IDENT  */
#line 2724 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 7218 "src/parser.tab.c"
    break;

  case 347: /* dot_field_name: AS  */
#line 2725 "src/parser.y"
                     { (yyval.text) = kw_name("as"); }
#line 7224 "src/parser.tab.c"
    break;

  case 348: /* dot_field_name: NEXT  */
#line 2726 "src/parser.y"
                     { (yyval.text) = kw_name("next"); }
#line 7230 "src/parser.tab.c"
    break;

  case 349: /* dot_field_name: STOP  */
#line 2727 "src/parser.y"
                     { (yyval.text) = kw_name("stop"); }
#line 7236 "src/parser.tab.c"
    break;

  case 350: /* dot_field_name: ERROR_VALUE  */
#line 2728 "src/parser.y"
                     { (yyval.text) = kw_name("error"); }
#line 7242 "src/parser.tab.c"
    break;

  case 351: /* dot_field_name: END  */
#line 2729 "src/parser.y"
                     { (yyval.text) = kw_name("end"); }
#line 7248 "src/parser.tab.c"
    break;

  case 352: /* dot_field_name: TO  */
#line 2730 "src/parser.y"
                     { (yyval.text) = kw_name("to"); }
#line 7254 "src/parser.tab.c"
    break;

  case 353: /* dot_field_name: IN  */
#line 2731 "src/parser.y"
                     { (yyval.text) = kw_name("in"); }
#line 7260 "src/parser.tab.c"
    break;

  case 354: /* dot_field_name: ON  */
#line 2732 "src/parser.y"
                     { (yyval.text) = kw_name("on"); }
#line 7266 "src/parser.tab.c"
    break;

  case 355: /* dot_field_name: NEW  */
#line 2733 "src/parser.y"
                     { (yyval.text) = kw_name("new"); }
#line 7272 "src/parser.tab.c"
    break;

  case 356: /* dot_field_name: EACH  */
#line 2734 "src/parser.y"
                     { (yyval.text) = kw_name("each"); }
#line 7278 "src/parser.tab.c"
    break;

  case 357: /* dot_field_name: WITH  */
#line 2735 "src/parser.y"
                     { (yyval.text) = kw_name("with"); }
#line 7284 "src/parser.tab.c"
    break;

  case 358: /* dot_field_name: WITHOUT  */
#line 2736 "src/parser.y"
                     { (yyval.text) = kw_name("without"); }
#line 7290 "src/parser.tab.c"
    break;

  case 359: /* dot_field_name: THEN  */
#line 2737 "src/parser.y"
                     { (yyval.text) = kw_name("then"); }
#line 7296 "src/parser.tab.c"
    break;

  case 360: /* dot_field_name: ELSE  */
#line 2738 "src/parser.y"
                     { (yyval.text) = kw_name("else"); }
#line 7302 "src/parser.tab.c"
    break;

  case 361: /* dot_field_name: FOR  */
#line 2739 "src/parser.y"
                     { (yyval.text) = kw_name("for"); }
#line 7308 "src/parser.tab.c"
    break;

  case 362: /* dot_field_name: IF  */
#line 2740 "src/parser.y"
                     { (yyval.text) = kw_name("if"); }
#line 7314 "src/parser.tab.c"
    break;

  case 363: /* dot_field_name: WHILE  */
#line 2741 "src/parser.y"
                     { (yyval.text) = kw_name("while"); }
#line 7320 "src/parser.tab.c"
    break;

  case 364: /* dot_field_name: DO  */
#line 2742 "src/parser.y"
                     { (yyval.text) = kw_name("do"); }
#line 7326 "src/parser.tab.c"
    break;

  case 365: /* dot_field_name: UNTIL  */
#line 2743 "src/parser.y"
                     { (yyval.text) = kw_name("until"); }
#line 7332 "src/parser.tab.c"
    break;

  case 366: /* dot_field_name: PRINT  */
#line 2744 "src/parser.y"
                     { (yyval.text) = kw_name("print"); }
#line 7338 "src/parser.tab.c"
    break;

  case 367: /* dot_field_name: RETURN  */
#line 2745 "src/parser.y"
                     { (yyval.text) = kw_name("return"); }
#line 7344 "src/parser.tab.c"
    break;

  case 368: /* dot_field_name: LOAD  */
#line 2746 "src/parser.y"
                     { (yyval.text) = kw_name("load"); }
#line 7350 "src/parser.tab.c"
    break;

  case 369: /* dot_field_name: USE  */
#line 2747 "src/parser.y"
                     { (yyval.text) = kw_name("use"); }
#line 7356 "src/parser.tab.c"
    break;

  case 370: /* dot_field_name: NOT  */
#line 2748 "src/parser.y"
                     { (yyval.text) = kw_name("not"); }
#line 7362 "src/parser.tab.c"
    break;

  case 371: /* dot_field_name: TRY  */
#line 2749 "src/parser.y"
                     { (yyval.text) = kw_name("try"); }
#line 7368 "src/parser.tab.c"
    break;

  case 372: /* dot_field_name: AND  */
#line 2750 "src/parser.y"
                     { (yyval.text) = kw_name("and"); }
#line 7374 "src/parser.tab.c"
    break;

  case 373: /* dot_field_name: OR  */
#line 2751 "src/parser.y"
                     { (yyval.text) = kw_name("or"); }
#line 7380 "src/parser.tab.c"
    break;

  case 374: /* dot_field_name: TRUE  */
#line 2752 "src/parser.y"
                     { (yyval.text) = kw_name("true"); }
#line 7386 "src/parser.tab.c"
    break;

  case 375: /* dot_field_name: FALSE  */
#line 2753 "src/parser.y"
                     { (yyval.text) = kw_name("false"); }
#line 7392 "src/parser.tab.c"
    break;

  case 376: /* dot_field_name: NOTHING  */
#line 2754 "src/parser.y"
                     { (yyval.text) = kw_name("nothing"); }
#line 7398 "src/parser.tab.c"
    break;

  case 377: /* dot_field_name: BREAK  */
#line 2755 "src/parser.y"
                     { (yyval.text) = kw_name("break"); }
#line 7404 "src/parser.tab.c"
    break;

  case 378: /* dot_field_name: CONTINUE  */
#line 2756 "src/parser.y"
                     { (yyval.text) = kw_name("continue"); }
#line 7410 "src/parser.tab.c"
    break;

  case 379: /* dot_field_name: GOTO  */
#line 2757 "src/parser.y"
                     { (yyval.text) = kw_name("goto"); }
#line 7416 "src/parser.tab.c"
    break;

  case 380: /* dot_field_name: GOSUB  */
#line 2758 "src/parser.y"
                     { (yyval.text) = kw_name("gosub"); }
#line 7422 "src/parser.tab.c"
    break;

  case 381: /* dot_field_name: SPAWN  */
#line 2759 "src/parser.y"
                     { (yyval.text) = kw_name("spawn"); }
#line 7428 "src/parser.tab.c"
    break;

  case 382: /* dot_field_name: EXPORT  */
#line 2760 "src/parser.y"
                     { (yyval.text) = kw_name("export"); }
#line 7434 "src/parser.tab.c"
    break;

  case 383: /* dot_field_name: LIBRARY  */
#line 2761 "src/parser.y"
                     { (yyval.text) = kw_name("library"); }
#line 7440 "src/parser.tab.c"
    break;

  case 384: /* dot_field_name: FUNCTION  */
#line 2762 "src/parser.y"
                     { (yyval.text) = kw_name("function"); }
#line 7446 "src/parser.tab.c"
    break;

  case 385: /* dot_field_name: MODIFIER  */
#line 2763 "src/parser.y"
                     { (yyval.text) = kw_name("modifier"); }
#line 7452 "src/parser.tab.c"
    break;

  case 386: /* dot_field_name: PROGRAM  */
#line 2764 "src/parser.y"
                     { (yyval.text) = kw_name("program"); }
#line 7458 "src/parser.tab.c"
    break;

  case 387: /* dot_field_name: WATCH  */
#line 2765 "src/parser.y"
                     { (yyval.text) = kw_name("watch"); }
#line 7464 "src/parser.tab.c"
    break;

  case 388: /* dot_field_name: WATCHERS  */
#line 2766 "src/parser.y"
                     { (yyval.text) = kw_name("watchers"); }
#line 7470 "src/parser.tab.c"
    break;

  case 389: /* dot_field_name: CONSIDER  */
#line 2767 "src/parser.y"
                     { (yyval.text) = kw_name("consider"); }
#line 7476 "src/parser.tab.c"
    break;

  case 390: /* dot_field_name: STEP  */
#line 2768 "src/parser.y"
                     { (yyval.text) = kw_name("step"); }
#line 7482 "src/parser.tab.c"
    break;

  case 391: /* dot_field_name: UNWATCH  */
#line 2769 "src/parser.y"
                     { (yyval.text) = kw_name("unwatch"); }
#line 7488 "src/parser.tab.c"
    break;

  case 392: /* dot_field_name: UNKNOWN_VALUE  */
#line 2770 "src/parser.y"
                     { (yyval.text) = kw_name("unknown"); }
#line 7494 "src/parser.tab.c"
    break;

  case 393: /* dot_field_name: DIM  */
#line 2771 "src/parser.y"
                     { (yyval.text) = kw_name("dim"); }
#line 7500 "src/parser.tab.c"
    break;

  case 394: /* record_field_list: field_name OP_EQ expression  */
#line 2775 "src/parser.y"
                                  { (yyval.record_field_list) = ast_record_field_list_append(ast_record_field_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7506 "src/parser.tab.c"
    break;

  case 395: /* record_field_list: field_name COLON expression  */
#line 2776 "src/parser.y"
                                  { (yyval.record_field_list) = ast_record_field_list_append(ast_record_field_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7512 "src/parser.tab.c"
    break;

  case 396: /* record_field_list: IDENT LPAREN field_policy RPAREN COLON expression  */
#line 2777 "src/parser.y"
                                                        { (yyval.record_field_list) = ast_record_field_list_append_policy(ast_record_field_list_empty(), (yyvsp[-5].text), (yyvsp[0].expr), (yyvsp[-3].field_policy).policy, (yyvsp[-3].field_policy).reset_expr); }
#line 7518 "src/parser.tab.c"
    break;

  case 397: /* record_field_list: record_field_list COMMA optional_newlines field_name OP_EQ expression  */
#line 2778 "src/parser.y"
                                                                            { (yyval.record_field_list) = ast_record_field_list_append((yyvsp[-5].record_field_list), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7524 "src/parser.tab.c"
    break;

  case 398: /* record_field_list: record_field_list COMMA optional_newlines field_name COLON expression  */
#line 2779 "src/parser.y"
                                                                            { (yyval.record_field_list) = ast_record_field_list_append((yyvsp[-5].record_field_list), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7530 "src/parser.tab.c"
    break;

  case 399: /* record_field_list: record_field_list COMMA optional_newlines IDENT LPAREN field_policy RPAREN COLON expression  */
#line 2780 "src/parser.y"
                                                                                                  { (yyval.record_field_list) = ast_record_field_list_append_policy((yyvsp[-8].record_field_list), (yyvsp[-5].text), (yyvsp[0].expr), (yyvsp[-3].field_policy).policy, (yyvsp[-3].field_policy).reset_expr); }
#line 7536 "src/parser.tab.c"
    break;

  case 400: /* field_policy: IDENT  */
#line 2788 "src/parser.y"
            {
        FieldPolicySpec spec;
        spec.reset_expr = NULL;
        if (strcmp((yyvsp[0].text), "copy") == 0) {
            spec.policy = AST_FIELD_POLICY_COPY;
        } else if (strcmp((yyvsp[0].text), "link") == 0) {
            spec.policy = AST_FIELD_POLICY_LINK;
        } else if (strcmp((yyvsp[0].text), "exclude") == 0) {
            spec.policy = AST_FIELD_POLICY_EXCLUDE;
        } else if (strcmp((yyvsp[0].text), "reset") == 0) {
            free((yyvsp[0].text));
            (yyvsp[0].text) = NULL;
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "reset policy requires a value, e.g. (reset 0)");
            GB_REFUSE;
        } else {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "unknown field policy (expected copy, link, reset, or exclude)");
            free((yyvsp[0].text));
            (yyvsp[0].text) = NULL;
            GB_REFUSE;
        }
        free((yyvsp[0].text));
        (yyval.field_policy) = spec;
      }
#line 7568 "src/parser.tab.c"
    break;

  case 401: /* field_policy: IDENT expression  */
#line 2815 "src/parser.y"
                       {
        FieldPolicySpec spec;
        if (strcmp((yyvsp[-1].text), "reset") == 0) {
            spec.policy = AST_FIELD_POLICY_RESET;
            spec.reset_expr = (yyvsp[0].expr);
        } else {
            free((yyvsp[-1].text));
            (yyvsp[-1].text) = NULL;
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "only the reset policy takes a value");
            GB_REFUSE;
        }
        free((yyvsp[-1].text));
        (yyval.field_policy) = spec;
      }
#line 7589 "src/parser.tab.c"
    break;


#line 7593 "src/parser.tab.c"

      default: break;
    }
  /* User semantic actions sometimes alter yychar, and that requires
     that yytoken be updated with the new translation.  We take the
     approach of translating immediately before every use of yytoken.
     One alternative is translating here after every semantic action,
     but that translation would be missed if the semantic action invokes
     YYABORT, YYACCEPT, or YYERROR immediately after altering yychar or
     if it invokes YYBACKUP.  In the case of YYABORT or YYACCEPT, an
     incorrect destructor might then be invoked immediately.  In the
     case of YYERROR or YYBACKUP, subsequent parser actions might lead
     to an incorrect destructor call or verbose syntax error message
     before the lookahead is translated.  */
  YY_SYMBOL_PRINT ("-> $$ =", YY_CAST (yysymbol_kind_t, yyr1[yyn]), &yyval, &yyloc);

  YYPOPSTACK (yylen);
  yylen = 0;

  *++yyvsp = yyval;
  *++yylsp = yyloc;

  /* Now 'shift' the result of the reduction.  Determine what state
     that goes to, based on the state we popped back to and the rule
     number reduced by.  */
  {
    const int yylhs = yyr1[yyn] - YYNTOKENS;
    const int yyi = yypgoto[yylhs] + *yyssp;
    yystate = (0 <= yyi && yyi <= YYLAST && yycheck[yyi] == *yyssp
               ? yytable[yyi]
               : yydefgoto[yylhs]);
  }

  goto yynewstate;


/*--------------------------------------.
| yyerrlab -- here on detecting error.  |
`--------------------------------------*/
yyerrlab:
  /* Make sure we have latest lookahead translation.  See comments at
     user semantic actions for why this is necessary.  */
  yytoken = yychar == YYEMPTY ? YYSYMBOL_YYEMPTY : YYTRANSLATE (yychar);
  /* If not already recovering from an error, report this error.  */
  if (!yyerrstatus)
    {
      ++yynerrs;
      {
        yypcontext_t yyctx
          = {yyssp, yytoken, &yylloc};
        char const *yymsgp = YY_("syntax error");
        int yysyntax_error_status;
        yysyntax_error_status = yysyntax_error (&yymsg_alloc, &yymsg, &yyctx);
        if (yysyntax_error_status == 0)
          yymsgp = yymsg;
        else if (yysyntax_error_status == -1)
          {
            if (yymsg != yymsgbuf)
              YYSTACK_FREE (yymsg);
            yymsg = YY_CAST (char *,
                             YYSTACK_ALLOC (YY_CAST (YYSIZE_T, yymsg_alloc)));
            if (yymsg)
              {
                yysyntax_error_status
                  = yysyntax_error (&yymsg_alloc, &yymsg, &yyctx);
                yymsgp = yymsg;
              }
            else
              {
                yymsg = yymsgbuf;
                yymsg_alloc = sizeof yymsgbuf;
                yysyntax_error_status = YYENOMEM;
              }
          }
        yyerror (&yylloc, ctx, yymsgp);
        if (yysyntax_error_status == YYENOMEM)
          YYNOMEM;
      }
    }

  yyerror_range[1] = yylloc;
  if (yyerrstatus == 3)
    {
      /* If just tried and failed to reuse lookahead token after an
         error, discard it.  */

      if (yychar <= YYEOF)
        {
          /* Return failure if at end of input.  */
          if (yychar == YYEOF)
            YYABORT;
        }
      else
        {
          yydestruct ("Error: discarding",
                      yytoken, &yylval, &yylloc, ctx);
          yychar = YYEMPTY;
        }
    }

  /* Else will try to reuse lookahead token after shifting the error
     token.  */
  goto yyerrlab1;


/*---------------------------------------------------.
| yyerrorlab -- error raised explicitly by YYERROR.  |
`---------------------------------------------------*/
yyerrorlab:
  /* Pacify compilers when the user code never invokes YYERROR and the
     label yyerrorlab therefore never appears in user code.  */
  if (0)
    YYERROR;
  ++yynerrs;

  /* Do not reclaim the symbols of the rule whose action triggered
     this YYERROR.  */
  YYPOPSTACK (yylen);
  yylen = 0;
  YY_STACK_PRINT (yyss, yyssp);
  yystate = *yyssp;
  goto yyerrlab1;


/*-------------------------------------------------------------.
| yyerrlab1 -- common code for both syntax error and YYERROR.  |
`-------------------------------------------------------------*/
yyerrlab1:
  yyerrstatus = 3;      /* Each real token shifted decrements this.  */

  /* Pop stack until we find a state that shifts the error token.  */
  for (;;)
    {
      yyn = yypact[yystate];
      if (!yypact_value_is_default (yyn))
        {
          yyn += YYSYMBOL_YYerror;
          if (0 <= yyn && yyn <= YYLAST && yycheck[yyn] == YYSYMBOL_YYerror)
            {
              yyn = yytable[yyn];
              if (0 < yyn)
                break;
            }
        }

      /* Pop the current state because it cannot handle the error token.  */
      if (yyssp == yyss)
        YYABORT;

      yyerror_range[1] = *yylsp;
      yydestruct ("Error: popping",
                  YY_ACCESSING_SYMBOL (yystate), yyvsp, yylsp, ctx);
      YYPOPSTACK (1);
      yystate = *yyssp;
      YY_STACK_PRINT (yyss, yyssp);
    }

  YY_IGNORE_MAYBE_UNINITIALIZED_BEGIN
  *++yyvsp = yylval;
  YY_IGNORE_MAYBE_UNINITIALIZED_END

  yyerror_range[2] = yylloc;
  ++yylsp;
  YYLLOC_DEFAULT (*yylsp, yyerror_range, 2);

  /* Shift the error token.  */
  YY_SYMBOL_PRINT ("Shifting", YY_ACCESSING_SYMBOL (yyn), yyvsp, yylsp);

  yystate = yyn;
  goto yynewstate;


/*-------------------------------------.
| yyacceptlab -- YYACCEPT comes here.  |
`-------------------------------------*/
yyacceptlab:
  yyresult = 0;
  goto yyreturnlab;


/*-----------------------------------.
| yyabortlab -- YYABORT comes here.  |
`-----------------------------------*/
yyabortlab:
  yyresult = 1;
  goto yyreturnlab;


/*-----------------------------------------------------------.
| yyexhaustedlab -- YYNOMEM (memory exhaustion) comes here.  |
`-----------------------------------------------------------*/
yyexhaustedlab:
  yyerror (&yylloc, ctx, YY_("memory exhausted"));
  yyresult = 2;
  goto yyreturnlab;


/*----------------------------------------------------------.
| yyreturnlab -- parsing is finished, clean up and return.  |
`----------------------------------------------------------*/
yyreturnlab:
  if (yychar != YYEMPTY)
    {
      /* Make sure we have latest lookahead translation.  See comments at
         user semantic actions for why this is necessary.  */
      yytoken = YYTRANSLATE (yychar);
      yydestruct ("Cleanup: discarding lookahead",
                  yytoken, &yylval, &yylloc, ctx);
    }
  /* Do not reclaim the symbols of the rule whose action triggered
     this YYABORT or YYACCEPT.  */
  YYPOPSTACK (yylen);
  YY_STACK_PRINT (yyss, yyssp);
  while (yyssp != yyss)
    {
      yydestruct ("Cleanup: popping",
                  YY_ACCESSING_SYMBOL (+*yyssp), yyvsp, yylsp, ctx);
      YYPOPSTACK (1);
    }
#ifndef yyoverflow
  if (yyss != yyssa)
    YYSTACK_FREE (yyss);
#endif
  if (yymsg != yymsgbuf)
    YYSTACK_FREE (yymsg);
  return yyresult;
}

#line 2838 "src/parser.y"


/* Reentrant parse core: all mutable parser state lives in a stack-allocated
 * gb_parse_ctx, so concurrent parses in one process share nothing. `path` labels
 * diagnostic locations (may be NULL) and `diags` is the sink (NULL => immediate
 * stderr via gb_report_to). This is the entry point gb_parse (frontend.c) uses. */
int parse_source_reentrant_at(const char *source, const char *path,
                              int first_line,
                              gb_diagnostics *diags, AstStmtList *out_program);

int parse_source_reentrant(const char *source, const char *path,
                           gb_diagnostics *diags, AstStmtList *out_program) {
    return parse_source_reentrant_at(source, path, 1, diags, out_program);
}

int (*gb_parse_shape_known)(const char *name) = NULL;
int (*gb_parse_database_known)(const char *name) = NULL;

/* the innermost function or program whose lines hold `line`, or -1 for the
   file's top level */
static long body_at(const gb_parse_ctx *ctx, int line) {
    long best = -1;
    for (size_t i = 0; i < ctx->body_span_count; i++) {
        const struct gb_body_span *b = &ctx->body_spans[i];
        if (b->first <= line && line <= b->last &&
            (best < 0 || b->last - b->first <
                         ctx->body_spans[best].last - ctx->body_spans[best].first)) {
            best = (long)i;
        }
    }
    return best;
}

/* whether the body a lock at `line` is written in binds `name`: one of its
   parameters, or a variable it assigns or loops over, anywhere in it. Not an
   enclosing scope's: a lock names its own body's variable or a shape. */
static int body_binds(const gb_parse_ctx *ctx, const char *name, int line) {
    long body = body_at(ctx, line);
    for (size_t i = 0; i < ctx->bound_name_count; i++) {
        if (strcmp(ctx->bound_names[i].name, name) == 0 &&
            body_at(ctx, ctx->bound_names[i].line) == body) {
            return 1;
        }
    }
    return 0;
}

/* EVERY LOCK THAT NAMED NO DATA TYPE names a shape this file declares, or one
 * the runtime already has (the prompt); otherwise it is refused here, before
 * anything runs, as `x:int` is. The first one only: one cause. 1 if refused. */
static int shape_refs_check(gb_parse_ctx *ctx) {
    static const char *const types[] = {
        "number", "string", "text", "boolean", "date", "time", "datetime",
        "duration", "money", "file", "dir", "vector", NULL
    };
    for (size_t i = 0; i < ctx->shape_ref_count; i++) {
        const struct gb_shape_ref *ref = &ctx->shape_refs[i];
        int known = gb_parse_shape_known && gb_parse_shape_known(ref->name);
        for (size_t j = 0; !known && j < ctx->shape_decl_count; j++) {
            known = strcmp(ctx->shape_decls[j], ref->name) == 0;
        }
        int bound = body_binds(ctx, ref->name, ref->line);
        if (ref->in_body && bound) {
            if (known) {
                char message[400];
                snprintf(message, sizeof message,
                         "'%s' names both a shape this file declares and a variable of this "
                         "function, so this lock could mean either; rename one", ref->name);
                report_syntax_error(ctx, ref->line, ref->column, ref->end_line,
                                    ref->end_column, message);
                return 1;
            }
            if (ref->slot) {
                ref->slot->by_value = 1;   /* a shape held in a variable (§6.4) */
            }
            continue;
        }
        if (known) {
            continue;
        }
        if (bound) {
            char message[400];
            snprintf(message, sizeof message,
                     "'%s' is a variable of this function, not a shape: a parameter's lock and "
                     "a return type name a shape this file declares. Lock a variable in the "
                     "body to the shape it holds instead, as `r:%s = row`", ref->name, ref->name);
            report_syntax_error(ctx, ref->line, ref->column, ref->end_line, ref->end_column,
                                message);
            return 1;
        }
        if (ref->in_body) {
            for (size_t j = 0; j < ctx->bound_name_count; j++) {
                if (strcmp(ctx->bound_names[j].name, ref->name) == 0) {
                    char message[512];
                    snprintf(message, sizeof message,
                             "'%s' is a variable, but not of the function this lock is written "
                             "in: a lock names a shape this file declares, or a variable of its "
                             "own function holding one, so pass %s in as a parameter",
                             ref->name, ref->name);
                    report_syntax_error(ctx, ref->line, ref->column, ref->end_line,
                                        ref->end_column, message);
                    return 1;
                }
            }
        }
        /* sized from the list, not a count of it: a twelfth type (vector)
           overran a buffer sized for eleven */
        size_t ntypes = 0;
        while (types[ntypes]) {
            ntypes++;
        }
        const char **words = malloc(sizeof *words *
                                    (ctx->shape_decl_count + ctx->bound_name_count + ntypes + 1));
        if (!words) {
            abort();
        }
        size_t n = 0;
        for (; types[n]; n++) {
            words[n] = types[n];
        }
        for (size_t j = 0; j < ctx->shape_decl_count; j++) {
            words[n++] = ctx->shape_decls[j];
        }
        /* a body's lock may name its own variables: a misspelt one is offered */
        long body = ref->in_body ? body_at(ctx, ref->line) : -2;
        for (size_t j = 0; j < ctx->bound_name_count; j++) {
            if (body_at(ctx, ctx->bound_names[j].line) == body) {
                words[n++] = ctx->bound_names[j].name;
            }
        }
        words[n] = NULL;
        const char *near = gb_nearest_word(ref->name, words);
        char message[512];
        if (near) {
            snprintf(message, sizeof message,
                     "'%s' is neither a data type nor a shape this file declares; did you mean %s?",
                     ref->name, near);
        } else {
            snprintf(message, sizeof message,
                     "'%s' is neither a data type nor a shape this file declares. The types are "
                     "number, string (or text), boolean, date, time, datetime, duration, "
                     "money(USD), file, dir and vector; a shape is declared with `shape %s ... "
                     "end shape`. "
                     "A lens such as {trimmed} is written in braces", ref->name, ref->name);
        }
        free(words);
        report_syntax_error(ctx, ref->line, ref->column, ref->end_line, ref->end_column, message);
        return 1;
    }
    return 0;
}

static void shape_refs_free(gb_parse_ctx *ctx) {
    for (size_t i = 0; i < ctx->shape_ref_count; i++) {
        free(ctx->shape_refs[i].name);
    }
    free(ctx->shape_refs);
    for (size_t i = 0; i < ctx->shape_decl_count; i++) {
        free(ctx->shape_decls[i]);
    }
    free(ctx->shape_decls);
    for (size_t i = 0; i < ctx->bound_name_count; i++) {
        free(ctx->bound_names[i].name);
    }
    free(ctx->bound_names);
    free(ctx->body_spans);
}

/* As above, for a buffer that is an excerpt: `first_line` is the line its first
 * character really has (see lexer_init_at). */
int parse_source_reentrant_at(const char *source, const char *path,
                              int first_line,
                              gb_diagnostics *diags, AstStmtList *out_program) {
    gb_parse_ctx ctx;
    /* EVERY FIELD IS SET BY HAND HERE, with no memset, so a new one that is not
     * listed carries whatever was on the stack. Measured the hard way: the
     * window depth below was read as garbage, which made `type: {USD}` refuse
     * INSIDE a declaration and `m = {USD}` succeed outside one -- wrong in both
     * directions at once, which is the signature of an uninitialised read
     * rather than of inverted logic. */
    ctx.window_depth = 0;
    ctx.empty_container[0] = '\0';
    ctx.empty_container_line = 0;
    ctx.empty_container_parens = 0;
    ctx.empty_container_parens_end = 0;
    ctx.leaf_container[0] = '\0';
    ctx.leaf_container_name[0] = '\0';
    ctx.leaf_container_line = 0;
    ctx.leaf_container_after = 0;
    ctx.escaped_quote_line = 0;
    ctx.escaped_quote_column = 0;
    ctx.escaped_quote_after = NULL;
    ctx.synth_parens = 0;
    ctx.shape_open = 0;
    ctx.shape_fn_depth = 0;
    ctx.shape_refs = NULL;
    ctx.shape_ref_count = 0;
    ctx.shape_decls = NULL;
    ctx.shape_decl_count = 0;
    ctx.bound_names = NULL;
    ctx.bound_name_count = 0;
    ctx.body_spans = NULL;
    ctx.body_span_count = 0;
    ctx.active_lexer = NULL;
    ctx.lexer_error_reported = 0;
    ctx.active_parse_path = path;
    ctx.parsed_program = ast_stmt_list_empty();
    ctx.diags = diags;
    ctx.la_line = 0;
    ctx.la_column = 0;
    ctx.la_end_line = 0;
    ctx.la_end_column = 0;
    ctx.tok_type = TOKEN_EOF;
    ctx.tok_prev_type = TOKEN_EOF;
    ctx.tok_word[0] = '\0';
    ctx.tok_prev_word[0] = '\0';
    ctx.tok_after = NULL;
    ctx.tok_start = NULL;
    ctx.tok_prev_start = NULL;
    ctx.tok_prev_after = NULL;
    ctx.fix.set = 0;
    ctx.bad_block_word[0] = '\0';
    ctx.bad_block_line = 0;
    ctx.bad_block_column = 0;

    Lexer lexer;
    lexer_init_at(&lexer, source, first_line);
    ctx.active_lexer = &lexer;

    int result = yyparse(&ctx);
    if (result == 0 && !ctx.lexer_error_reported && shape_refs_check(&ctx)) {
        result = 1;
    }
    shape_refs_free(&ctx);
    if (result != 0) {
        /* Empty unless `program` itself reduced, which a syntax error prevents;
         * non-empty on the YYABORT paths, where the root is built and then
         * refused. Freed either way rather than reasoned about per path. */
        ast_free_program(ctx.parsed_program);
        return result;
    }
    /* A diagnostic reported from yylex must fail the parse even when bison
     * ACCEPTED. yylex signals such a token by returning 0 -- end of file -- and
     * bison cannot tell that from a real one, so wherever the grammar allows a
     * program to end (top level, notably) it reduces the truncated prefix and
     * reports success. The file then ran up to the bad token and exited 0.
     * lexer_error_reported is the only evidence that the EOF was synthetic. */
    if (ctx.lexer_error_reported) {
        /* Accepted by the grammar and rejected by us: the root IS built, and
         * nobody is going to be handed it. */
        ast_free_program(ctx.parsed_program);
        return 1;
    }

    *out_program = ctx.parsed_program;
    return 0;
}

/* Legacy global-backed shims for the single-threaded CLI paths that still use
 * parse_set_source_path + parse_source: --add-loads (main.c), actor mode
 * (main.c), and eval.c's import loader. The sink comes from the process-global
 * active sink (main.c sets it around eval, so import parse errors are collected
 * and drained); the path from parse_set_source_path. gb_parse bypasses both. */
static const char *legacy_parse_path = NULL;

int parse_source(const char *source, AstStmtList *out_program) {
    return parse_source_reentrant(source, legacy_parse_path,
                                  gb_get_active_sink(), out_program);
}

void parse_set_source_path(const char *path) {
    legacy_parse_path = path;
}

/* Mirror of the former global yyerror location logic, sourced from the per-parse
 * ctx. Both Bison's syntax-error yyerror and the grammar's action-level error
 * reports funnel through here so their output stays byte-identical to the
 * pre-Phase-2 global reporter. */
/* Is this span a word the grammar has taken? `lexer_identifier_type` is the
 * authoritative classifier and already exported -- the keyword list lives in
 * exactly one place and this asks it rather than keeping a copy. */
static int word_is_reserved(const char *word) {
    return word && word[0] &&
           lexer_identifier_type(word, (int)strlen(word)) != TOKEN_IDENT;
}

/* Name the reserved word, when a reserved word is what went wrong.
 *
 * TWO SHAPES AND NO MORE, deliberately narrow: a note that fires on every
 * syntax error near a keyword would be wrong more often than right, and a
 * diagnostic that is sometimes a lie is worse than a terse one.
 *
 *   `function f(a, each)`  -- the reserved word IS the unexpected token, and
 *                             an identifier is what the grammar wanted there.
 *   `on = 0`               -- the unexpected token is the `=`, and the word
 *                             before it is reserved. An assignment is the one
 *                             context where that pairing cannot mean anything
 *                             else.
 *
 * The second rule is restricted to `=` on purpose. Taken generally -- "the
 * previous token was a keyword" -- it fires on `for i = 1 to` with the line
 * unfinished, where `to` is perfectly correct and the author never tried to
 * use it as a name. */
/* `a mod b` -> `mod(a, b)`, offered only when both operands are a plain name
 * or number and what stands either side binds looser than QBasic's MOD (which
 * is above + and -, below * and /), so the rewrite cannot regroup anything:
 * `x = a mod 7`, `if i mod 2 = 0 then`, `s + n mod 10`. Not `a * b mod 7`
 * (QBasic reads (a*b) MOD 7), not `-a mod 7`, not `a mod f(x)`. */
static int fix_atom_end(const char *p) {
    const char *q = p;
    if (isalpha((unsigned char)*q) || *q == '_') {
        while (isalnum((unsigned char)*q) || *q == '_') q++;
        char word[40];
        size_t n = (size_t)(q - p);
        if (n >= sizeof word) return 0;
        memcpy(word, p, n);
        word[n] = '\0';
        if (word_is_reserved(word)) return 0;
    } else if (isdigit((unsigned char)*q)) {
        while (isdigit((unsigned char)*q) || *q == '.') q++;
    } else {
        return 0;
    }
    return (int)(q - p);
}

/* a reserved word ends at p (looking left) or starts at p (looking right) */
static int fix_word_reserved(const char *from, const char *to) {
    char word[16];
    size_t n = (size_t)(to - from);
    if (n == 0 || n >= sizeof word) return 0;
    for (size_t i = 0; i < n; i++) word[i] = (char)tolower((unsigned char)from[i]);
    word[n] = '\0';
    return word_is_reserved(word);
}

static void operator_word_fix(gb_parse_ctx *ctx) {
    const char *base = ctx->active_lexer ? ctx->active_lexer->source : NULL;
    const char *left = ctx->tok_prev_start, *left_end = ctx->tok_prev_after;
    if (!base || !left || !left_end || left < base ||
        !(ctx->tok_prev_type == TOKEN_IDENT || ctx->tok_prev_type == TOKEN_NUMBER) ||
        fix_atom_end(left) != (int)(left_end - left)) {
        return;
    }
    /* what stands before the left operand */
    const char *b = left;
    while (b > base && (b[-1] == ' ' || b[-1] == '\t')) b--;
    if (b > base && b[-1] != '\n' && !strchr("=(,[<>+", b[-1])) {
        const char *w = b;
        while (w > base && (isalnum((unsigned char)w[-1]) || w[-1] == '_')) w--;
        if (w == b || !fix_word_reserved(w, b) || (w > base && w[-1] == '.')) {
            return;
        }
    }
    /* `+` only as a binary operator: something an operand ends with before it */
    if (b > base && b[-1] == '+') {
        const char *c = b - 1;
        while (c > base && (c[-1] == ' ' || c[-1] == '\t')) c--;
        if (c == base || !(isalnum((unsigned char)c[-1]) || c[-1] == '_' || c[-1] == ')' ||
                           c[-1] == ']' || c[-1] == '"')) {
            return;
        }
    }
    /* the right operand and what follows it */
    const char *r = ctx->tok_after;
    while (*r == ' ' || *r == '\t') r++;
    int rn = fix_atom_end(r);
    if (rn == 0) return;
    const char *after = r + rn;
    while (*after == ' ' || *after == '\t') after++;
    if (!(*after == '\0' || strchr("\n\r'),]=<>!+-", *after))) {
        const char *w = after;
        while (isalpha((unsigned char)*w)) w++;
        if (w == after || !fix_word_reserved(after, w)) {
            return;
        }
    }
    const char *right_end = r + rn;
    char text[200];
    int n = snprintf(text, sizeof text, "mod(%.*s, %.*s)", (int)(left_end - left), left, rn, r);
    if (n < 0 || (size_t)n >= sizeof text) return;
    fix_offer(ctx, left, right_end, text);
}

/* The one word a handler's header may end with. */
static int handler_word_is_public(gb_parse_ctx *ctx, const char *word, int line, int column,
                                  int end_line, int end_column) {
    if (strcmp(word, "public") == 0) {
        return 1;
    }
    char message[200];
    snprintf(message, sizeof message,
             "a handler's header may end with `public` (answered with no login under "
             "auth:), and nothing else, not '%.60s'", word);
    report_syntax_error(ctx, line, column, end_line, end_column, message);
    return 0;
}

/* A PYTHON SLICE, `xs[a:b]` (Matthew, 2026-12-01: a sentence and a fix, no
 * new syntax). The colon inside an index's brackets is the token bison
 * refuses. A part of a list is slice(xs, start, count) and of text
 * mid(text, start, count), both from 0, so the sentence names both. The fix
 * is offered only where it is certain to be the same reading: the list a
 * plain name (or a chain of fields), each bound a plain name or a number or
 * left out -- `xs[a:b]` slice(xs, a, b - a), `xs[:b]` slice(xs, 0, b),
 * `xs[a:]` slice(xs, a, count(xs) - a). A negative bound cannot be written
 * as one, which is where Python's reading would part from it. */
static const char *syntax_error_slice(gb_parse_ctx *ctx, const char *message) {
    static _Thread_local char advice[480];
    /* bison's raw sentence, before spell_bison_tokens: "expecting ']'" or a
       token name with RBRACKET in it, so the bracket alone is matched */
    const char *expecting = message ? strstr(message, "expecting") : NULL;
    int after_open = ctx->tok_prev_type == TOKEN_LBRACKET;   /* `xs[:b]` */
    if (ctx->tok_type != TOKEN_COLON ||
        !(after_open || (expecting && (strchr(expecting, ']') || strstr(expecting, "RBRACKET")))) ||
        !ctx->active_lexer || !ctx->active_lexer->source || !ctx->tok_start) {
        return NULL;
    }
    const char *base = ctx->active_lexer->source;
    const char *colon = ctx->tok_start;
    /* the `[` this colon is inside, on the same line */
    const char *open = colon;
    int depth = 0;
    while (open > base && open[-1] != '\n') {
        open--;
        if (*open == ']' || *open == ')') depth++;
        else if (*open == '(') depth--;
        else if (*open == '[') {
            if (depth == 0) break;
            depth--;
        }
    }
    if (*open != '[') {
        return NULL;
    }
    snprintf(advice, sizeof advice,
             "`[start:end]` is not gBASIC: a part of a list is slice(list, start, count) "
             "and of text mid(text, start, count), both counting from 0");
    /* the list: a name, or names joined by dots */
    const char *list_end = open;
    const char *list = list_end;
    while (list > base && (isalnum((unsigned char)list[-1]) || list[-1] == '_' || list[-1] == '.')) {
        list--;
    }
    if (list == list_end || !(isalpha((unsigned char)*list) || *list == '_') ||
        (list > base && !strchr(" \t=(,[+", list[-1]))) {
        return advice;
    }
    for (const char *w = list; w < list_end;) {
        const char *e = w;
        while (e < list_end && *e != '.') e++;
        if (e == w || fix_word_reserved(w, e)) return advice;
        w = e < list_end ? e + 1 : e;
    }
    /* the bounds: a plain name or number each, or nothing */
    const char *a = open + 1;
    while (a < colon && (*a == ' ' || *a == '\t')) a++;
    int an = a < colon ? fix_atom_end(a) : 0;
    const char *a_end = a + an;
    while (a_end < colon && (*a_end == ' ' || *a_end == '\t')) a_end++;
    if (a_end != colon) return advice;
    const char *b = colon + 1;
    while (*b == ' ' || *b == '\t') b++;
    int bn = *b == ']' ? 0 : fix_atom_end(b);
    const char *close = b + bn;
    while (*close == ' ' || *close == '\t') close++;
    if (*close != ']' || (an == 0 && bn == 0)) return advice;
    int ln = (int)(list_end - list);
    char text[240];
    int n;
    if (an == 0) {
        n = snprintf(text, sizeof text, "slice(%.*s, 0, %.*s)", ln, list, bn, b);
    } else if (bn == 0) {
        n = snprintf(text, sizeof text, "slice(%.*s, %.*s, count(%.*s) - %.*s)",
                     ln, list, an, a, ln, list, an, a);
    } else {
        n = snprintf(text, sizeof text, "slice(%.*s, %.*s, %.*s - %.*s)",
                     ln, list, an, a, bn, b, an, a);
    }
    if (n < 0 || (size_t)n >= sizeof text) return advice;
    fix_offer(ctx, list, close + 1, text);
    snprintf(advice, sizeof advice,
             "`[start:end]` is not gBASIC: a part of a list is slice(list, start, count) "
             "and of text mid(text, start, count), both counting from 0; here, %s", text);
    return advice;
}

/* AN OPERATOR WORD AFTER A NAME (2026-11-25). `7 mod 3` is read as a
 * duration, so duration_unit_error names the remedy; `i mod 7` is a name
 * followed by a name, and said only `unexpected name, expecting `)``. The
 * word must follow something an expression ends with, and be one
 * operator_word_remedy knows, so it names a call that exists. */
static const char *syntax_error_operator_word(gb_parse_ctx *ctx) {
    static _Thread_local char advice[160];
    char lowered[8];
    size_t i = 0;
    for (; ctx->tok_word[i] && i + 1 < sizeof(lowered); i++) {
        lowered[i] = (char)tolower((unsigned char)ctx->tok_word[i]);
    }
    if (ctx->tok_word[i]) {
        return NULL;
    }
    lowered[i] = '\0';
    const char *remedy = operator_word_remedy(lowered);
    TokenType before = ctx->tok_prev_type;
    if (!remedy || ctx->tok_type != TOKEN_IDENT ||
        !(before == TOKEN_IDENT || before == TOKEN_NUMBER || before == TOKEN_STRING ||
          before == TOKEN_RPAREN || before == TOKEN_RBRACKET)) {
        return NULL;
    }
    snprintf(advice, sizeof advice, "'%s' is not an operator in gBASIC; %s", ctx->tok_word, remedy);
    if (strcmp(lowered, "mod") == 0) {
        operator_word_fix(ctx);
    }
    return advice;
}

static const char *syntax_error_reserved_word(gb_parse_ctx *ctx, const char *message) {
    if (!message) {
        return NULL;
    }
    if (word_is_reserved(ctx->tok_word) && strstr(message, "IDENT")) {
        return ctx->tok_word;
    }
    if (ctx->tok_type == TOKEN_OP_EQ && word_is_reserved(ctx->tok_prev_word)) {
        return ctx->tok_prev_word;
    }
    /* THE THIRD SHAPE, and the one the first two miss: a reserved word at the
     * START of a statement. `each = 5`, `to = 1` and `step = 3` are exactly
     * the ordinary English words a beginner reaches for, and bison offers no
     * expected list at all there -- just `unexpected EACH` -- so neither rule
     * above fires. The `=` has not been lexed yet (the reserved word IS the
     * lookahead), so this asks the SOURCE whether one follows: read-only, one
     * character, and it cannot disturb a parse that is already over.
     *
     * Requiring the `=` is what keeps it honest. Without it the note would
     * fire on every misplaced keyword -- `then` with no `if` -- where the
     * author never tried to use the word as a name and the note would be a
     * true sentence about the wrong mistake. */
    if (word_is_reserved(ctx->tok_word) && ctx->tok_after) {
        const char *p = ctx->tok_after;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '=') {
            return ctx->tok_word;
        }
    }
    return NULL;
}

/* `load NAME as ALIAS from "path"` -> `load NAME from "path" as ALIAS`, when
 * the line is exactly that (`p` is just past `load `) and the lookahead is
 * the `from`. */
static void load_alias_fix(gb_parse_ctx *ctx, const char *p) {
    const char *name = p;
    int nn = fix_atom_end(name);
    if (nn == 0 || !isalpha((unsigned char)*name)) return;
    const char *q = name + nn;
    while (*q == ' ' || *q == '\t') q++;
    const char *as = q;
    if (strncmp(q, "as", 2) != 0 || (q[2] != ' ' && q[2] != '\t')) return;
    q += 2;
    while (*q == ' ' || *q == '\t') q++;
    const char *alias = q;
    int an = fix_atom_end(alias);
    if (an == 0 || !isalpha((unsigned char)*alias)) return;
    q = alias + an;
    while (*q == ' ' || *q == '\t') q++;
    if (q != ctx->tok_start) return;
    q += 4;                                     /* `from` */
    while (*q == ' ' || *q == '\t') q++;
    if (*q != '"') return;
    const char *path = q++;
    while (*q && *q != '"' && *q != '\n') {
        if (*q == '\\' && q[1]) q++;
        q++;
    }
    if (*q != '"') return;
    const char *path_end = ++q;
    while (*q == ' ' || *q == '\t' || *q == '\r') q++;
    if (*q && *q != '\n' && *q != '\'') return;
    char text[256];
    int n = snprintf(text, sizeof text, "from %.*s as %.*s", (int)(path_end - path), path, an, alias);
    if (n < 0 || (size_t)n >= sizeof text) return;
    fix_offer(ctx, as, path_end, text);
}

/* THE CLASSIC-BASIC STATEMENT WORDS THAT ARE NOT RESERVED, AND MUST NOT BE.
 *
 * `dim` has had a sentence since the beginning; `let` and `rem` did not, which
 * is what makes it an inconsistency rather than a policy -- the same shape as
 * nine module dispatchers each holding their own copy of one format. Measured
 * 2026-10-04 by sweeping what a QBasic reader types: `MOD`, `&` and `dim` each
 * name a remedy, while `<>`, `let` and `rem` gave a bare syntax error.
 *
 * AND THE TWO HERE WERE WORSE THAN TERSE, THEY MISDIRECTED. `let x = 1` and
 * `rem a note` parse as the beginning of a CALL, so bison reported `expecting
 * LPAREN` -- telling a beginner to add a parenthesis, which is the one change
 * that cannot help. Reports-the-wrong-cause, in a beginner's path, for the word
 * every BASIC book opens with.
 *
 * A MESSAGE, NOT A KEYWORD, which is the rule `sub` already set above: `let`
 * and `rem` are ordinary identifiers and reserving them would break any program
 * that uses one as a name. So the SOURCE is asked, read-only and after the
 * parse is already over, exactly as the statement-initial reserved-word rule
 * does one function up -- here by walking back to the start of the error's own
 * line, since `let` sits two tokens behind the `=` the parser tripped on and
 * the ctx carries only one.
 *
 * `(` IS THE DISCRIMINATOR: a program may legitimately define `function
 * let(x)`, and a syntax error INSIDE such a call must not be answered with
 * advice about a statement the author did not write. */
static const char *syntax_error_basic_word(gb_parse_ctx *ctx) {
    if (!ctx->tok_after || !ctx->active_lexer || !ctx->active_lexer->source) {
        return NULL;
    }
    const char *base = ctx->active_lexer->source;
    const char *p = ctx->tok_after;
    if (p < base) {
        return NULL;
    }
    /* an error AT the newline that ends a line (`endif` alone) is that line's,
       not the next one's */
    if (p > base && p[-1] == '\n') {
        p--;
    }
    while (p > base && p[-1] != '\n') {
        p--;
    }
    /* VB'S AND QBASIC'S LINE CONTINUATION (DOGFOOD 2026-10-15): a `_` alone at
       the end of the line before, which bison reported as the next line's
       first token being unexpected. `_` is a legal name and `my_` an ordinary
       one, so only a `_` standing alone counts. */
    if (p > base) {
        const char *q = p - 1;          /* the line feed */
        while (q > base && (q[-1] == ' ' || q[-1] == '\t' || q[-1] == '\r')) {
            q--;
        }
        if (q > base && q[-1] == '_' &&
            (q - 1 == base || !(isalnum((unsigned char)q[-2]) || q[-2] == '_'))) {
            return "a `_` ending the line before is VB's line continuation, which gBASIC does not have: inside "
                   "( [ { a line continues by itself, so delete the `_`; outside them, put the expression in "
                   "parentheses";
        }
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    const char *w = p;
    /* A BUILT-IN FUNCTION WRITTEN AS A STATEMENT, `sleep 0.1` (DOGFOOD
       2026-11-18): QBasic's SLEEP takes its argument bare, and bison's
       `unexpected NUMBER` names neither the word nor the parentheses. A name
       followed by `(`, `=`, `.`, `[` or a line's end is something else. */
    {
        const char *q = p;
        while ((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '_') {
            q++;
        }
        size_t fn = (size_t)(q - p);
        const char *after = q;
        while (*after == ' ' || *after == '\t') {
            after++;
        }
        static _Thread_local char call_advice[200];
        /* not `exit`, whose classic `exit for` is answered below */
        int classic_exit = fn == 4 && tolower((unsigned char)p[0]) == 'e' && tolower((unsigned char)p[1]) == 'x' &&
                           tolower((unsigned char)p[2]) == 'i' && tolower((unsigned char)p[3]) == 't';
        if (!classic_exit && fn > 0 && fn < 40 && after > q && *after != '(' && *after != '=' && *after != '.' &&
            *after != '[' && *after != '\n' && *after != '\r' && *after != '\0' && *after != '\'') {
            char name[40];
            memcpy(name, p, fn);
            name[fn] = '\0';
            if (gbasic_builtin_function(name)) {
                snprintf(call_advice, sizeof call_advice,
                         "`%s` is a function, so its arguments go in parentheses: write `%s(...)`", name, name);
                /* the rest of the line, to a comment, in the parentheses */
                const char *e = after;
                char quote = 0;
                while (*e && *e != '\n' && (quote || *e != '\'')) {
                    if (quote && *e == '\\' && e[1]) {
                        e++;
                    } else if (*e == '"') {
                        quote = !quote;
                    }
                    e++;
                }
                while (e > after && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) {
                    e--;
                }
                char text[200];
                int tn = snprintf(text, sizeof text, "(%.*s)", (int)(e - after), after);
                if (!quote && e > after && tn > 0 && (size_t)tn < sizeof text) {
                    fix_offer(ctx, q, e, text);
                }
                return call_advice;
            }
        }
    }
    while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) {
        p++;
    }
    size_t n = (size_t)(p - w);
    if (n < 3 || n > 6) {
        return NULL;
    }
    char word[8];
    for (size_t i = 0; i < n; i++) {
        char c = w[i];
        word[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    word[n] = '\0';
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    /* `try` ALONE ON A LINE is another language's block (2026-11-07): gBASIC's
       `try` is an expression, and the reader needs to be told so, not that a
       newline was unexpected */
    if (strcmp(word, "try") == 0 && (*p == '\n' || *p == '\r' || *p == '\0' || *p == ':' || *p == '{')) {
        return "`try` is an expression, not a block: write `x = try f(a)` (the value, or nothing if it raised; "
               "`if error then` reads what it caught), or put several statements under `on error goto next`";
    }
    if (strcmp(word, "catch") == 0) {
        return "`catch` is not gBASIC; there is no try/catch block: write `x = try f(a)` and then `if error then`, "
               "or catch a whole function with `on error goto label`";
    }
    /* QBasic's other print separator (2026-11-26): `print a, b` and
       `print(a, b)` said "unexpected `,`", which names no rule */
    if (strcmp(word, "print") == 0 && ctx->tok_type == TOKEN_COMMA) {
        return "`print` takes one expression; join the parts with + -- print a + \" \" + b";
    }
    if (*p == '(') {
        return NULL;       /* a call, not a classic-BASIC statement */
    }
    /* QBasic's and VB's loop exits (DOGFOOD 2026-11-18): `exit for` said
       `unexpected FOR`, which names the half that is right */
    if (strcmp(word, "exit") == 0) {
        if (strncmp(p, "function", 8) == 0 || strncmp(p, "sub", 3) == 0) {
            return "`exit function` is not gBASIC; leave a function with `return`";
        }
        static _Thread_local char exit_advice[220];
        const char *nx = p;
        while ((*nx >= 'a' && *nx <= 'z') || (*nx >= 'A' && *nx <= 'Z')) {
            nx++;
        }
        snprintf(exit_advice, sizeof exit_advice,
                 "`exit %.*s` is not gBASIC; leave a loop with `break` (a `for` by its variable, `break i`)",
                 (int)(nx - p), p);
        return exit_advice;
    }
    /* AN ALIAS WRITTEN BEFORE THE PATH (2026-11-25): `load x as y from "f"`
       said `unexpected name, expecting end of line` at `from`; the alias goes
       last */
    if (strcmp(word, "load") == 0 && strcmp(ctx->tok_word, "from") == 0) {
        load_alias_fix(ctx, p);
        return "the alias goes last: write `load NAME from \"path\" as ALIAS`";
    }
    if (strcmp(word, "let") == 0) {
        fix_offer(ctx, w, p, "");
        return "`let` is not a gBASIC statement; assign directly (x = 1)";
    }
    if (strcmp(word, "rem") == 0) {
        fix_offer(ctx, w, w + n, "'");
        return "`rem` is not a gBASIC comment; a comment starts with ' and runs to the end of the line";
    }
    /* VB's, Ada's and Python's spellings of a chain (DOGFOOD 2026-11-02): the
       same misdirection, `expecting LPAREN`, for the word every one of those
       readers types */
    if (strcmp(word, "elseif") == 0) {
        fix_offer(ctx, w, w + n, "else if");
        return "`elseif` is not gBASIC; write `else if`, two words, and one `end if` closes the whole chain";
    }
    if (strcmp(word, "elsif") == 0) {
        fix_offer(ctx, w, w + n, "else if");
        return "`elsif` is not gBASIC; write `else if`, two words, and one `end if` closes the whole chain";
    }
    if (strcmp(word, "elif") == 0) {
        fix_offer(ctx, w, w + n, "else if");
        return "`elif` is not gBASIC; write `else if`, two words, and one `end if` closes the whole chain";
    }
    if (strcmp(word, "endif") == 0) {
        fix_offer(ctx, w, w + n, "end if");
        return "`endif` is not gBASIC; an if ends with `end if`, two words";
    }
    /* QBasic's and VB's loop closers (2026-11-29): `wend` said only
       `unexpected end of line`, at the line after it */
    if (strcmp(word, "wend") == 0 || strcmp(word, "endwhile") == 0) {
        fix_offer(ctx, w, w + n, "end while");
        return strcmp(word, "wend") == 0
            ? "`wend` is not gBASIC; a while ends with `end while`, two words"
            : "`endwhile` is not gBASIC; a while ends with `end while`, two words";
    }
    /* VB's `do ... loop`: `loop until c` is gBASIC's `until c`, a certain fix;
       a bare `loop` has none, since gBASIC's needs a condition */
    if (strcmp(word, "loop") == 0 && strcmp(ctx->tok_word, "until") == 0) {
        fix_offer(ctx, w, p, "");
        return "`loop` is not gBASIC; a do ends with `until <condition>` alone: drop `loop`";
    }
    if (strcmp(word, "loop") == 0) {
        return "`loop` is not gBASIC; a do ends with `until <condition>`, which runs the body "
               "until it holds (or write `while <condition> ... end while`)";
    }
    return NULL;
}

/* BISON NAMES ITS TOKENS, AND A READER KNOWS THEM BY WHAT THEY WROTE
 * (Matthew, 2026-11-20, beside `syntax error` for "lexer error"):
 * `unexpected RPAREN, expecting IDENT` is the grammar's vocabulary, so each
 * name is spelled as it is typed -- `unexpected `)`, expecting name`. A
 * keyword is its own word, asked of the lexer's classifier so the list lives
 * in one place; the rest are this table. A token missing from both prints
 * its bison name, and run_qbasic_diagnostics' `spelled` tier fails on one.
 *
 * ONLY BISON'S OWN SENTENCE: a message that starts "syntax error, ", and only
 * up to the first ` -- `, past which is advice written in words already.
 * Runs AFTER the reserved-word note, which asks the bison text for "IDENT". */
static const struct { const char *name; const char *shown; } bison_spelled[] = {
    { "IDENT", "name" }, { "QUALIFIED_IDENT", "library name (`lib.name`)" },
    { "STRING", "string" }, { "NUMBER", "number" },
    { "NEWLINE", "end of line" }, { "SQL_TEXT", "SQL" },
    { "LENS_CONTENT", "lens" }, { "MODIFIER_PREFIX", "modifier (`{...}`)" },
    { "MODIFIER_VALUE", "modifier (`{...}`)" },
    { "WINDOW_OPEN", "`window`" }, { "DATABASE_OPEN", "`database`" },
    { "SQL_OPEN", "`sql`" }, { "SHAPE_OPEN", "`shape`" }, { "CONSIDER_IF", "`if`" },
    { "CONSIDER_ELSE", "`else`" }, { "END_CONSIDER", "`end consider`" },
    { "ERROR_VALUE", "`error`" }, { "UNKNOWN_VALUE", "`unknown`" },
    { "WAIT", "`wait`" },   /* a keyword only before `until`, so the lexer's list lacks it */
    { "PLUS_EQ", "`+=`" }, { "MINUS_EQ", "`-=`" }, { "STAR_EQ", "`*=`" },
    { "SLASH_EQ", "`/=`" },
    { "OP_EQ", "`=`" }, { "OP_NE", "`!=`" }, { "OP_GT", "`>`" }, { "OP_LT", "`<`" },
    { "OP_GE", "`>=`" }, { "OP_LE", "`<=`" }, { "OP_NGT", "`!>`" },
    { "OP_NLT", "`!<`" }, { "OP_NGE", "`!>=`" }, { "OP_NLE", "`!<=`" },
    { "PLUS", "`+`" }, { "MINUS", "`-`" }, { "STAR", "`*`" }, { "SLASH", "`/`" },
    { "LPAREN", "`(`" }, { "RPAREN", "`)`" }, { "LBRACKET", "`[`" },
    { "RBRACKET", "`]`" }, { "LBRACE", "`{`" }, { "RBRACE", "`}`" },
    { "PATH_LBRACE", "`{`" }, { "COMMA", "`,`" }, { "COLON", "`:`" },
    { "DOT", "`.`" },
};

static int spell_bison_tokens(const char *message, char *out, size_t size) {
    static const char lead[] = "syntax error, ";
    if (!message || strncmp(message, lead, sizeof lead - 1) != 0) {
        return 0;
    }
    const char *advice = strstr(message, " -- ");
    size_t used = 0;
    const char *p = message;
    while (*p && used + 1 < size) {
        if ((advice && p >= advice) || !isupper((unsigned char)*p) ||
            (p > message && (isalnum((unsigned char)p[-1]) || p[-1] == '_'))) {
            out[used++] = *p++;
            continue;
        }
        const char *e = p;
        while (isupper((unsigned char)*e) || *e == '_' || isdigit((unsigned char)*e)) {
            e++;
        }
        int len = (int)(e - p);
        const char *shown = NULL;
        char word[64];
        for (size_t i = 0; i < sizeof bison_spelled / sizeof bison_spelled[0]; i++) {
            if ((int)strlen(bison_spelled[i].name) == len &&
                strncmp(bison_spelled[i].name, p, len) == 0) {
                shown = bison_spelled[i].shown;
                break;
            }
        }
        if (!shown && len > 1 && len < (int)sizeof(word) - 2) {
            char lower[48];
            for (int i = 0; i < len; i++) {
                lower[i] = (char)tolower((unsigned char)p[i]);
            }
            lower[len] = '\0';
            if (lexer_identifier_type(lower, len) != TOKEN_IDENT) {
                snprintf(word, sizeof word, "`%s`", lower);
                shown = word;
            }
        }
        if (shown) {
            int n = snprintf(out + used, size - used, "%s", shown);
            if (n < 0 || (size_t)n >= size - used) {
                return 0;
            }
            used += (size_t)n;
        } else {
            size_t n = (size_t)len < size - used - 1 ? (size_t)len : size - used - 1;
            memcpy(out + used, p, n);
            used += n;
        }
        p = e;
    }
    if (*p) {
        return 0;
    }
    out[used] = '\0';
    return 1;
}

static void report_syntax_error(gb_parse_ctx *ctx, int line, int column,
                                int end_line, int end_column, const char *message) {
    if (ctx->lexer_error_reported) {
        ctx->fix.set = 0;
        return;
    }
    /* the caller's fix (a type lock's), unless advice below replaces the
       message, which then brings its own or none */
    int fix_set = ctx->fix.set;
    gb_span fix_span = ctx->fix.span;
    char fix_text[sizeof ctx->fix.text];
    memcpy(fix_text, ctx->fix.text, sizeof fix_text);
    ctx->fix.set = 0;
    /* A BAD BLOCK HEAD OUTRANKS WHATEVER THE BODY TRIPPED ON, because the body
     * is only being read at all on the strength of that head (DOGFOOD 31). */
    char block_message[320];
    if (ctx->bad_block_word[0]) {
        gb_format_unknown_block(block_message, sizeof(block_message),
                                ctx->bad_block_word);
        line = ctx->bad_block_line;
        column = ctx->bad_block_column;
        end_line = line;
        end_column = column + (int)strlen(ctx->bad_block_word);
        message = block_message;
        ctx->bad_block_word[0] = '\0';
        fix_set = 0;
    }
    /* A CLASSIC-BASIC STATEMENT WORD REPLACES the message rather than appending
     * to it, unlike the reserved-word note: bison's own sentence here is about
     * a parenthesis it wanted, which is the wrong advice entirely, so carrying
     * it alongside would leave the misdirection in place beside the fix. */
    const char *basic_word = syntax_error_basic_word(ctx);
    if (basic_word) {
        message = basic_word;
        fix_set = ctx->fix.set;
        fix_span = ctx->fix.span;
        memcpy(fix_text, ctx->fix.text, sizeof fix_text);
    }
    ctx->fix.set = 0;
    const char *operator_word = syntax_error_operator_word(ctx);
    if (operator_word) {
        message = operator_word;
        fix_set = ctx->fix.set;
        fix_span = ctx->fix.span;
        memcpy(fix_text, ctx->fix.text, sizeof fix_text);
    }
    ctx->fix.set = 0;
    /* A CONTAINER WITH EMPTY PARENTHESES, `column()`, earlier in this window:
       read as a part, its `end column` closed the window, and whatever this
       error is, it is that one's consequence */
    char container_advice[400];
    if (ctx->empty_container[0] && !basic_word && !operator_word) {
        snprintf(container_advice, sizeof container_advice,
                 "`%s()` at line %d has empty parentheses, which is how a part is written "
                 "(`stretch()`), so it was read as one and its `end %s` closed the window early: "
                 "write a container as `%s` alone, or with options, as `%s( spacing: 6 )`",
                 ctx->empty_container, ctx->empty_container_line, ctx->empty_container,
                 ctx->empty_container, ctx->empty_container);
        message = container_advice;
        /* certain: the parentheses are the whole mistake */
        fix_set = 1;
        fix_span = (gb_span){ ctx->empty_container_line, ctx->empty_container_parens,
                              ctx->empty_container_line, ctx->empty_container_parens_end };
        fix_text[0] = '\0';
        line = ctx->empty_container_line;
        column = 0;
        end_line = line;
        end_column = 0;
        operator_word = container_advice;   /* no shape-line rewording */
        ctx->empty_container[0] = '\0';
    }
    /* A PART WITH A NAME AND NO PARENTHESES, `memo draft`, earlier in this
       window: read as a container, its body swallowed what followed */
    char leaf_advice[400];
    if (ctx->leaf_container[0] && !basic_word && !operator_word) {
        snprintf(leaf_advice, sizeof leaf_advice,
                 "`%s %s` at line %d has no parentheses, which is how a container is written "
                 "(`tabs book`), so it was read as one and the `end` lines after it closed the "
                 "wrong blocks: a %s is a part, written `%s %s()`",
                 ctx->leaf_container, ctx->leaf_container_name, ctx->leaf_container_line,
                 ctx->leaf_container, ctx->leaf_container, ctx->leaf_container_name);
        message = leaf_advice;
        /* certain: the parentheses are the whole mistake */
        fix_set = 1;
        fix_span = (gb_span){ ctx->leaf_container_line, ctx->leaf_container_after,
                              ctx->leaf_container_line, ctx->leaf_container_after };
        snprintf(fix_text, sizeof fix_text, "()");
        line = ctx->leaf_container_line;
        column = 0;
        end_line = line;
        end_column = 0;
        operator_word = leaf_advice;   /* no shape-line rewording */
        ctx->leaf_container[0] = '\0';
    }
    /* A STRING THAT RAN ON PAST `\"`, just before this error */
    char quote_advice[400];
    if (ctx->escaped_quote_line && !basic_word && !operator_word) {
        snprintf(quote_advice, sizeof quote_advice,
                 "the string at line %d, column %d holds `\\\"`, which is a quote inside the "
                 "string rather than its end, so it ran on past where it was meant to stop: "
                 "a backslash on its own is written `\\\\` (`\"c:\\\\\"`), or `chr(92)`",
                 ctx->escaped_quote_line, ctx->escaped_quote_column);
        message = quote_advice;
        line = ctx->escaped_quote_line;
        column = ctx->escaped_quote_column;
        end_line = line;
        end_column = column;
        operator_word = quote_advice;   /* no shape-line rewording */
        ctx->escaped_quote_line = 0;
    }
    const char *slice_advice = operator_word || basic_word ? NULL : syntax_error_slice(ctx, message);
    if (slice_advice) {
        message = slice_advice;
        fix_set = ctx->fix.set;
        fix_span = ctx->fix.span;
        memcpy(fix_text, ctx->fix.text, sizeof fix_text);
        operator_word = slice_advice;   /* the shape-line rewording below is not for it */
    }
    ctx->fix.set = 0;
    /* a line of a shape's own body that is neither a field nor a method */
    /* bison's own sentence only: an action's refusal (`n:int`) says more */
    /* ...and the line opened with a word a field can be named (a keyword is
       one: `next:node`), followed by something that cannot go on a field */
    int after_first_word = 0;
    if (ctx->tok_prev_start && ctx->active_lexer && ctx->active_lexer->source) {
        const char *b = ctx->tok_prev_start;
        while (b > ctx->active_lexer->source && (b[-1] == ' ' || b[-1] == '\t')) b--;
        after_first_word = (b == ctx->active_lexer->source || b[-1] == '\n') &&
                           ctx->tok_type != TOKEN_COLON && ctx->tok_type != TOKEN_OP_EQ &&
                           ctx->tok_type != TOKEN_LPAREN;
    }
    int shape_line = ctx->shape_open && ctx->shape_fn_depth == 0 && !basic_word &&
                     !operator_word &&
                     (ctx->tok_prev_type == TOKEN_NEWLINE || after_first_word) &&
                     ctx->tok_type != TOKEN_NEWLINE && ctx->tok_type != TOKEN_EOF && message &&
                     strncmp(message, "syntax error, ", 14) == 0;
    if (shape_line) {
        message = "a shape's body holds fields (`name:type = default`, or `name = value`) and "
                  "methods (`function ... end function`), and this line is neither";
        fix_set = 0;
    }
    char reworded[768];
    const char *reserved = shape_line ? NULL : syntax_error_reserved_word(ctx, message);
    if (reserved) {
        snprintf(reworded, sizeof(reworded),
                 "%s -- '%s' is a reserved word and cannot be used as a name",
                 message, reserved);
        message = reworded;
    }
    char spelled[896];
    if (spell_bison_tokens(message, spelled, sizeof(spelled))) {
        message = spelled;
    }
    if (line <= 0 && ctx->active_lexer) {
        line = ctx->active_lexer->line;
        column = ctx->active_lexer->column;
    }
    if (line <= 0) {
        line = 1;
    }
    if (column <= 0) {
        column = 1;
    }
    /* End of the offending token; fall back to the start if it looks unset or
     * inverted. */
    if (end_line < line || (end_line == line && end_column < column)) {
        end_line = line;
        end_column = column;
    }
    report_diag(ctx, GB_DIAG_PARSE_ERROR, line, column, end_line, end_column, message);
    if (fix_set) {
        gb_diagnostics_set_fix(ctx->diags, fix_span, fix_text);
    }
}

static int yylex(YYSTYPE *lvalp, YYLTYPE *llocp, gb_parse_ctx *ctx) {
    if (ctx->synth_parens > 0) {
        /* the `(` then the `)` of a bare `stretch`, at the word's end */
        int which = ctx->synth_parens--;
        llocp->first_line = llocp->last_line = ctx->la_end_line;
        llocp->first_column = llocp->last_column = ctx->la_end_column;
        return which == 2 ? LPAREN : RPAREN;
    }
    Token token = lexer_next(ctx->active_lexer);
    llocp->first_line = token.line;
    llocp->first_column = token.column;
    llocp->last_line = token.line;
    llocp->last_column = token.column + token.length;
    /* Record the lookahead location so action-level error reporting reproduces
     * exactly what the former global yyerror read from the global yylloc. */
    ctx->la_line = token.line;
    ctx->la_column = token.column;
    ctx->la_end_line = token.line;
    ctx->la_end_column = token.column + token.length;

    /* Roll the last-two-tokens window (see gb_parse_ctx). The SPELLING is the
     * author's own bytes, so a message can quote what they typed. */
    ctx->tok_prev_type = ctx->tok_type;
    memcpy(ctx->tok_prev_word, ctx->tok_word, sizeof(ctx->tok_word));
    ctx->tok_type = token.type;
    ctx->tok_prev_start = ctx->tok_start;
    ctx->tok_prev_after = ctx->tok_after;
    ctx->tok_start = token.start;
    ctx->tok_after = token.start + token.length;
    if (token.type == TOKEN_SHAPE_OPEN) {
        ctx->shape_open = 1;
        ctx->shape_fn_depth = 0;
    } else if (ctx->shape_open && token.type == TOKEN_FUNCTION) {
        ctx->shape_fn_depth += ctx->tok_prev_type == TOKEN_END ? -1 : 1;
    } else if (ctx->shape_open && ctx->tok_prev_type == TOKEN_END && token.type == TOKEN_IDENT &&
               token.length == 5 && strncmp(token.start, "shape", 5) == 0) {
        ctx->shape_open = 0;
    }
    if (ctx->tok_prev_type == TOKEN_NEWLINE) {
        ctx->escaped_quote_line = 0;   /* a new line: that string's line is done */
    }
    /* the token after that string: in the fumble, the quote that ended it
       was the OPENING quote of the author's next string, so what follows
       touches it (`"c:\" + "d"` ends `+ "` and `d` follows at once). Anything
       else, `"say \"hi\""` then a space, is a string meant as written */
    if (ctx->escaped_quote_line && ctx->tok_prev_type == TOKEN_STRING &&
        !(token.start == ctx->escaped_quote_after &&
          (token.type == TOKEN_IDENT || token.type == TOKEN_NUMBER))) {
        ctx->escaped_quote_line = 0;
    }
    ctx->tok_word[0] = '\0';
    if (token.length > 0 && (size_t)token.length < sizeof(ctx->tok_word) &&
        (isalpha((unsigned char)token.start[0]) || token.start[0] == '_')) {
        memcpy(ctx->tok_word, token.start, (size_t)token.length);
        ctx->tok_word[token.length] = '\0';
    }

    switch (token.type) {
    case TOKEN_EOF: return 0;
    case TOKEN_IDENT:
        lvalp->text = copy_text(token.start, token.length);
        /* a window item that is a bare `stretch` or `separator`, the only
         * two leaves that take neither a name nor options */
        if (ctx->window_depth > 0 && ctx->tok_prev_type == TOKEN_NEWLINE &&
            ((token.length == 7 && strncmp(token.start, "stretch", 7) == 0) ||
             (token.length == 9 && strncmp(token.start, "separator", 9) == 0))) {
            const char *after = token.start + token.length;
            while (*after == ' ' || *after == '\t') {
                after++;
            }
            if (*after == '\n' || *after == '\r' || *after == '\0' || *after == '\'') {
                ctx->synth_parens = 2;
            }
        }
        /* a part's word, a name, and the line's end: `memo draft`, which the
         * grammar reads as a named container. Remembered for an error that
         * may follow; nothing is changed here */
        if (ctx->window_depth > 0 && ctx->tok_prev_type == TOKEN_NEWLINE &&
            (size_t)token.length < sizeof ctx->leaf_container) {
            char word[24];
            memcpy(word, token.start, (size_t)token.length);
            word[token.length] = '\0';
            const char *name = token.start + token.length;
            while (*name == ' ' || *name == '\t') {
                name++;
            }
            const char *name_end = name;
            while (isalnum((unsigned char)*name_end) || *name_end == '_') {
                name_end++;
            }
            const char *after = name_end;
            while (*after == ' ' || *after == '\t') {
                after++;
            }
            if (name_end > name && name > token.start + token.length &&
                (isalpha((unsigned char)*name) || *name == '_') &&
                (size_t)(name_end - name) < sizeof ctx->leaf_container_name &&
                (*after == '\n' || *after == '\r' || *after == '\0' || *after == '\'') &&
                gb_window_word_known(word) && !gb_window_word_is_container(word)) {
                memcpy(ctx->leaf_container, word, (size_t)token.length + 1);
                memcpy(ctx->leaf_container_name, name, (size_t)(name_end - name));
                ctx->leaf_container_name[name_end - name] = '\0';
                ctx->leaf_container_line = token.line;
                ctx->leaf_container_after = token.column + (int)(name_end - token.start);
            }
        }
        return IDENT;
    case TOKEN_QUALIFIED_IDENT:
        lvalp->text = copy_text(token.start, token.length);
        return QUALIFIED_IDENT;
    case TOKEN_AS: return AS;
    case TOKEN_NUMBER:
    {
        /* Convert exactly the token's bytes (handles decimal and 0x hex), so a
         * following character can never extend what strtod reads. */
        /* ALL OF IT: a literal longer than this buffer used to be cut to
         * its first 63 characters, so `1` and 69 zeros read as 1e62
         * (2026-11-15); a longer one is copied to the heap. */
        char small[64];
        size_t nlen = token.length > 0 ? (size_t)token.length : 0;
        char *numbuf = nlen < sizeof small ? small : malloc(nlen + 1);
        if (!numbuf) {
            abort();
        }
        memcpy(numbuf, token.start, nlen);
        numbuf[nlen] = '\0';
        lvalp->numlit.value = strtod(numbuf, NULL);
        /* EXACTNESS COMES FROM THE DIGITS. An integer literal the runtime can
         * hold exactly is EXACT; everything else is inexact, which is what every
         * number in this language was until now.
         *
         * DECIMAL AND HEX INTEGERS ONLY. A literal carrying a `.` or an exponent
         * is inexact BY DESIGN rather than by omission: `1e20` is integral and
         * exactly representable, and the notation still says "approximately this
         * magnitude" -- `number("100000000000000000000")` is how to ask for the
         * integer. Recorded as an open decision in the design and settled here.
         *
         * OUT OF `int64` RANGE IS INEXACT, not an error: the double is what the
         * language has always given for such a literal, and refusing would stop a
         * program that runs today. */
        lvalp->numlit.exact = 0;
        lvalp->numlit.is_exact = 0;
        lvalp->numlit.scale = 0;
        /* AN EXACT DECIMAL (docs/exact_decimal_design.md §2): a literal with a
         * point and no exponent is its digits, `6331.475` exactly, where it
         * was the nearest double. One that does not fit an int64 at scale <= 18
         * stays the double, as an out-of-range integer does. `2.0` is the
         * exact DECIMAL 2, not the exact integer (see gb_decimal_from_text). */
        if (strchr(numbuf, '.') && !strpbrk(numbuf, "eExX")) {
            long long mantissa = 0;
            int scale = 0;
            if (gb_decimal_from_text(numbuf, &mantissa, &scale)) {
                lvalp->numlit.exact = mantissa;
                lvalp->numlit.scale = scale;
                lvalp->numlit.value = gb_decimal_to_double(mantissa, scale);
            }
            if (numbuf != small) {
                free(numbuf);
            }
            return NUMBER;
        }
        {
            const char *digits = numbuf;
            int base = 10;
            if (numbuf[0] == '0' && (numbuf[1] == 'x' || numbuf[1] == 'X')) {
                digits = numbuf + 2;
                base = 16;
            }
            int integral = digits[0] != '\0';
            for (const char *c = digits; *c; c++) {
                int ok = base == 16
                    ? ((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f') ||
                       (*c >= 'A' && *c <= 'F'))
                    : (*c >= '0' && *c <= '9');
                if (!ok) {
                    integral = 0;
                    break;
                }
            }
            if (integral) {
                errno = 0;
                char *end = NULL;
                long long parsed = strtoll(digits, &end, base);
                if (errno == 0 && end && *end == '\0') {
                    lvalp->numlit.exact = parsed;
                    lvalp->numlit.is_exact = 1;
                    /* The double is kept in sync as a LOSSY VIEW, which is what
                     * lets every existing reader of it go on being correct. */
                    lvalp->numlit.value = (double)parsed;
                }
            }
        }
        if (numbuf != small) {
            free(numbuf);
        }
        return NUMBER;
    }
    case TOKEN_STRING:
    {
        int ok = 0;
        lvalp->text = copy_string_literal(ctx, token.start, token.length, token.line, token.column, &ok);
        if (!ok) {
            ctx->lexer_error_reported = 1;
            return 0;
        }
        for (int i = 1; i + 1 < token.length - 1; i++) {
            if (token.start[i] == '\\') {
                if (token.start[i + 1] == '"') {
                    ctx->escaped_quote_line = token.line;
                    ctx->escaped_quote_column = token.column;
                    ctx->escaped_quote_after = token.start + token.length;
                    break;
                }
                i++;   /* the escaped character, whatever it is */
            }
        }
        return STRING;
    }
    case TOKEN_LENS_CONTENT:
        lvalp->text = copy_text(token.start, token.length);
        return LENS_CONTENT;
    case TOKEN_IF: return IF;
    case TOKEN_CONSIDER_IF: return CONSIDER_IF;
    case TOKEN_THEN: return THEN;
    case TOKEN_ELSE: return ELSE;
    case TOKEN_CONSIDER_ELSE: return CONSIDER_ELSE;
    case TOKEN_END: return END;
    case TOKEN_END_CONSIDER: return END_CONSIDER;
    case TOKEN_PRINT: return PRINT;
    case TOKEN_TRUE: return TRUE;
    case TOKEN_FALSE: return FALSE;
    case TOKEN_NOTHING: return NOTHING;
    case TOKEN_UNKNOWN: return UNKNOWN_VALUE;
    case TOKEN_AND: return AND;
    case TOKEN_OR: return OR;
    case TOKEN_NOT: return NOT;
    case TOKEN_TRY: return TRY;
    case TOKEN_EXCLUDING: return EXCLUDING;
    case TOKEN_INTERSECTING: return INTERSECTING;
    case TOKEN_WITH: return WITH;
    case TOKEN_NEW: return NEW;
    case TOKEN_SPAWN: return SPAWN;
    case TOKEN_FOR: return FOR;
    case TOKEN_TO: return TO;
    case TOKEN_STEP: return STEP;
    case TOKEN_DO: return DO;
    case TOKEN_UNTIL: return UNTIL;
    case TOKEN_WAIT: return WAIT;
    case TOKEN_IN: return IN;
    case TOKEN_EACH: return EACH;
    case TOKEN_WHILE: return WHILE;
    case TOKEN_CONSIDER: return CONSIDER;
    case TOKEN_BREAK: return BREAK;
    case TOKEN_CONTINUE: return CONTINUE;
    case TOKEN_FUNCTION: return FUNCTION;
    case TOKEN_RETURN: return RETURN;
    case TOKEN_GOTO: return GOTO;
    case TOKEN_GOSUB: return GOSUB;
    case TOKEN_WATCH: return WATCH;
    case TOKEN_UNWATCH: return UNWATCH;
    case TOKEN_WITHOUT: return WITHOUT;
    case TOKEN_WATCHERS: return WATCHERS;
    case TOKEN_ON: return ON;
    case TOKEN_PLUS_EQ: return PLUS_EQ;
    case TOKEN_MINUS_EQ: return MINUS_EQ;
    case TOKEN_STAR_EQ: return STAR_EQ;
    case TOKEN_SLASH_EQ: return SLASH_EQ;
    case TOKEN_NEXT: return NEXT;
    case TOKEN_STOP: return STOP;
    case TOKEN_ERROR_VALUE: return ERROR_VALUE;
    case TOKEN_MODIFIER: return MODIFIER;
    case TOKEN_PROGRAM: return PROGRAM;
    case TOKEN_LIBRARY: return LIBRARY;
    case TOKEN_LOAD: return LOAD;
    case TOKEN_USE: return USE;
    case TOKEN_EXPORT: return EXPORT;
    case TOKEN_OP_EQ: return OP_EQ;
    case TOKEN_OP_NE: return OP_NE;
    case TOKEN_OP_GT: return OP_GT;
    case TOKEN_OP_LT: return OP_LT;
    case TOKEN_OP_GE: return OP_GE;
    case TOKEN_OP_LE: return OP_LE;
    case TOKEN_OP_NGT: return OP_NGT;
    case TOKEN_OP_NLT: return OP_NLT;
    case TOKEN_OP_NGE: return OP_NGE;
    case TOKEN_OP_NLE: return OP_NLE;
    case TOKEN_PLUS: return PLUS;
    case TOKEN_MINUS: return MINUS;
    case TOKEN_STAR: return STAR;
    case TOKEN_SLASH: return SLASH;
    case TOKEN_LPAREN:
        /* PLAT-BRACE: `(` means a call or grouping and NOTHING else. The
         * ninety-line lookahead that used to decide between a call and a
         * modifier clause is gone with the paren clause spelling, and with it
         * the residual it could not close (docs/brace_modifier_design.md). */
        return LPAREN;
    case TOKEN_RPAREN: return RPAREN;
    case TOKEN_LBRACKET: return LBRACKET;
    case TOKEN_RBRACKET: return RBRACKET;
    case TOKEN_COMMA: return COMMA;
    case TOKEN_MODIFIER_PREFIX:
        lvalp->text = copy_text(token.start, token.length);
        return MODIFIER_PREFIX;
    case TOKEN_MODIFIER_VALUE:
        lvalp->text = copy_text(token.start, token.length);
        return MODIFIER_VALUE;
    case TOKEN_WINDOW_OPEN:
        /* RAISED HERE RATHER THAN IN A MID-RULE ACTION, which measured 4
         * conflicts: a mid-rule action is an empty nonterminal, and three
         * alternatives sharing `WINDOW_OPEN <action>` make the parser choose
         * before it has seen enough. This token appears nowhere but a window
         * head, so raising the depth as it is produced has the same effect and
         * costs nothing. It is lowered at each block's reduction. */
        ctx->window_depth++;
        ctx->empty_container[0] = '\0';   /* a new window: an earlier one's note is not about it */
        ctx->leaf_container[0] = '\0';
        return WINDOW_OPEN;
    case TOKEN_DATABASE_OPEN: return DATABASE_OPEN;
    case TOKEN_SQL_OPEN: return SQL_OPEN;
    case TOKEN_SHAPE_OPEN: return SHAPE_OPEN;
    case TOKEN_SQL_TEXT:
        lvalp->text = copy_text(token.start, token.length);
        return SQL_TEXT;
    case TOKEN_LBRACE: return LBRACE;
    case TOKEN_PATH_LBRACE: return PATH_LBRACE;
    case TOKEN_RBRACE: return RBRACE;
    case TOKEN_DOT: return DOT;
    case TOKEN_COLON: return COLON;
    case TOKEN_NEWLINE: return NEWLINE;
    case TOKEN_ERROR:
        if (ctx->active_lexer->error_message[0]) {
            report_diag_lexeme(ctx, GB_DIAG_LEX_DETAIL, token.line, token.column,
                               token.start, token.length, ctx->active_lexer->error_message);
            /* QBasic's not-equal, whose message names the one spelling */
            if (token.length == 2 && token.start[0] == '<' && token.start[1] == '>') {
                gb_diagnostics_set_fix(ctx->diags,
                                       (gb_span){ token.line, token.column, token.line, token.column + 2 },
                                       "!=");
            }
        } else {
            report_diag_lexeme(ctx, GB_DIAG_LEX_ERROR, token.line, token.column,
                               token.start, token.length, "unexpected token");
        }
        ctx->lexer_error_reported = 1;
        return 0;
    case TOKEN_DIM:
        /* `dim` is lexed as a keyword for ONE reason: to be refused with advice
         * where someone arriving from QBasic would type it. There is no dim
         * statement -- assignment creates a variable -- and reserving the word
         * to say so is worth more than freeing it, because as an ordinary
         * identifier `dim x` would still fail, just less usefully.
         *
         * THE REFUSAL USED TO HAPPEN HERE, at token delivery, which fired it in
         * every position rather than the one it was written for: `{ dim: 7 }`
         * and `r.dim` were both rejected as "not a gBASIC statement" at a
         * position where no statement is possible. Every other keyword is a
         * legal field name (see dot_field_name) and `dim` was the sole
         * exception -- nothing chose that. The token is delivered now and the
         * grammar decides, which is the difference between asking WHAT the
         * word was and asking WHERE it appeared. */
        return DIM;
    default:
        /* Backstop for a token added to the lexer and not to the grammar. It
         * used to fprintf straight to stderr: unlocated, absent from the
         * diagnostics sink, and so under --json-diagnostics a bare line in the
         * middle of a JSON stream. Every diagnostic goes through the sink. */
        report_diag_lexeme(ctx, GB_DIAG_PARSE_ERROR, token.line, token.column,
                           token.start, token.length,
                           "token has no place in the grammar");
        ctx->lexer_error_reported = 1;
        return 0;
    }
}

/* Bison's syntax-error entry point. In the pure parser llocp points at the
 * offending lookahead token's location (what the former global yyerror read from
 * the global yylloc); report_syntax_error applies the shared fallback logic. */
static void yyerror(YYLTYPE *llocp, gb_parse_ctx *ctx, const char *message) {
    report_syntax_error(ctx, llocp->first_line, llocp->first_column,
                        llocp->last_line, llocp->last_column, message);
}
