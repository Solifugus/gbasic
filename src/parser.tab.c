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

#line 1264 "src/parser.tab.c"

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
#define YYLAST   3937

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  99
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  92
/* YYNRULES -- Number of rules.  */
#define YYNRULES  399
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  960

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
       0,  1148,  1148,  1152,  1153,  1154,  1158,  1159,  1160,  1161,
    1162,  1163,  1164,  1165,  1166,  1167,  1168,  1169,  1170,  1171,
    1172,  1173,  1174,  1175,  1176,  1177,  1178,  1179,  1180,  1181,
    1182,  1183,  1184,  1185,  1186,  1187,  1193,  1204,  1214,  1215,
    1231,  1241,  1255,  1256,  1259,  1271,  1272,  1273,  1274,  1278,
    1279,  1283,  1291,  1295,  1296,  1297,  1308,  1308,  1316,  1320,
    1321,  1325,  1326,  1327,  1328,  1332,  1338,  1342,  1345,  1346,
    1352,  1357,  1366,  1379,  1408,  1409,  1410,  1414,  1419,  1436,
    1443,  1454,  1463,  1472,  1483,  1497,  1502,  1524,  1530,  1536,
    1542,  1545,  1551,  1552,  1556,  1557,  1558,  1562,  1563,  1564,
    1565,  1566,  1567,  1568,  1569,  1570,  1571,  1572,  1573,  1574,
    1575,  1576,  1577,  1578,  1579,  1580,  1581,  1582,  1583,  1584,
    1585,  1586,  1587,  1588,  1594,  1605,  1609,  1617,  1627,  1640,
    1643,  1649,  1656,  1662,  1663,  1664,  1665,  1666,  1667,  1683,
    1699,  1720,  1721,  1725,  1729,  1732,  1740,  1746,  1753,  1754,
    1758,  1759,  1779,  1778,  1786,  1785,  1809,  1823,  1824,  1825,
    1826,  1839,  1844,  1851,  1857,  1862,  1869,  1882,  1885,  1888,
    1894,  1909,  1913,  1923,  1931,  1932,  1933,  1938,  1943,  1947,
    1952,  1957,  1971,  1986,  1991,  2002,  2017,  2022,  2028,  2029,
    2030,  2034,  2037,  2044,  2054,  2057,  2060,  2066,  2067,  2071,
    2072,  2076,  2082,  2083,  2084,  2085,  2090,  2105,  2110,  2115,
    2125,  2129,  2130,  2134,  2141,  2145,  2154,  2155,  2159,  2160,
    2164,  2168,  2175,  2178,  2181,  2190,  2200,  2203,  2206,  2212,
    2219,  2229,  2230,  2231,  2232,  2233,  2234,  2235,  2236,  2237,
    2238,  2239,  2247,  2248,  2252,  2253,  2259,  2260,  2264,  2265,
    2287,  2288,  2292,  2293,  2294,  2300,  2301,  2302,  2306,  2307,
    2308,  2312,  2313,  2314,  2318,  2319,  2326,  2330,  2331,  2332,
    2336,  2337,  2341,  2349,  2354,  2357,  2362,  2376,  2377,  2378,
    2379,  2380,  2381,  2382,  2383,  2384,  2385,  2389,  2410,  2411,
    2412,  2413,  2437,  2438,  2455,  2461,  2462,  2463,  2464,  2465,
    2466,  2467,  2468,  2469,  2473,  2474,  2478,  2483,  2488,  2494,
    2506,  2511,  2519,  2530,  2543,  2544,  2548,  2549,  2553,  2554,
    2558,  2559,  2573,  2577,  2582,  2583,  2584,  2585,  2586,  2587,
    2591,  2592,  2595,  2599,  2606,  2613,  2620,  2627,  2642,  2649,
    2658,  2659,  2663,  2664,  2665,  2666,  2667,  2668,  2669,  2670,
    2671,  2672,  2673,  2674,  2675,  2676,  2677,  2678,  2679,  2680,
    2681,  2682,  2683,  2684,  2685,  2686,  2687,  2688,  2689,  2690,
    2691,  2692,  2693,  2694,  2695,  2696,  2697,  2698,  2699,  2700,
    2701,  2702,  2703,  2704,  2705,  2706,  2707,  2708,  2709,  2710,
    2714,  2715,  2716,  2717,  2718,  2719,  2727,  2754,  2773,  2774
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
    -640,    89,  1566,  -640,    73,    16,   104,   132,   224,   231,
    -640,   948,  -640,   792,   948,   256,    58,   177,   948,   948,
     279,   286,   386,   948,    57,    57,   343,   948,   250,   259,
      60,  -640,  1011,   368,   325,   338,   387,   455,   272,  -640,
    -640,   262,   326,   283,   284,   290,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,   313,  -640,   327,   329,  -640,
    -640,  -640,  -640,  -640,   349,   377,   399,   401,   405,   412,
     414,   422,  -640,   315,   948,   948,   363,   394,   320,   440,
     480,  -640,  -640,   468,  1113,  -640,  -640,  -640,  -640,  -640,
    1050,   948,  1152,   554,   476,  -640,  1113,   948,  -640,  -640,
    3798,    69,   542,  -640,    47,   534,  -640,  -640,   600,   445,
     463,  -640,   199,  -640,  -640,   568,   512,  -640,  -640,   503,
     133,   596,  -640,   507,   508,  -640,  -640,   519,   523,  -640,
    -640,  -640,   524,    57,  -640,   160,   513,  -640,   948,   520,
      77,    20,  3866,  -640,  -640,  -640,  -640,  -640,   459,  -640,
     571,   529,   525,    78,  -640,   612,  -640,   368,  -640,  -640,
    -640,  -640,  -640,  -640,   948,   948,  -640,  3594,   948,   212,
     613,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  3186,  -640,   531,   528,   536,  3254,
    3322,   620,  -640,  -640,   948,  -640,  -640,  -640,    40,   539,
     540,  -640,   543,   836,  1221,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,   948,  3662,  -640,   679,  1050,  1050,
    1050,  1113,  1113,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,   682,  1113,  1113,  1113,  1113,  1113,   948,
    3798,  3730,   625,   948,   948,   948,   948,   627,   613,   193,
    1429,  -640,   608,   632,   632,    57,    74,    57,  -640,   633,
     598,  -640,  -640,  -640,    84,  -640,    86,  -640,   552,   632,
    -640,   637,   632,  -640,   639,   641,   642,   604,  -640,   328,
     643,   564,   570,  -640,  -640,   948,   948,   573,   582,   575,
    -640,   563,    -6,  -640,    83,  -640,   948,  -640,   569,    87,
     572,   150,   232,  1361,   580,   574,   948,  -640,  -640,  -640,
    -640,  -640,   576,  -640,   578,   584,   602,   606,   607,  -640,
    -640,   589,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,   590,   191,   534,  -640,   445,   445,  1113,   522,
     463,   463,  -640,  -640,   361,   460,  -640,   609,   611,  -640,
    -640,  -640,   614,   616,   619,   647,   141,   948,   698,   613,
     948,  1634,   948,   470,   230,   621,   622,   624,   288,   618,
     513,  1702,  -640,   948,  1770,  -640,  -640,  -640,  -640,   948,
     626,  -640,   628,   629,  1838,   688,  -640,  -640,   637,  -640,
     948,   630,   948,   948,  -640,  -640,   553,   948,   711,  -640,
     948,   948,   631,  -640,  -640,  -640,    66,  -640,   634,   704,
     716,   720,   386,  -640,  -640,  -640,   255,  -640,  -640,   640,
    -640,   324,   413,  -640,   948,   948,  -640,  1498,   613,   700,
    1050,   522,  -640,   948,  -640,  3798,   948,   948,   635,  -640,
     948,   948,   948,   728,   644,   689,   155,   645,   697,   712,
     948,   653,   721,   478,   613,   472,   747,   479,   658,  -640,
     707,  -640,   705,   680,  -640,  -640,   672,   701,   764,   676,
     437,  -640,   684,   685,   687,   690,  -640,   948,   692,  -640,
    -640,  -640,  -640,  1291,    39,   771,  -640,  -640,   748,   691,
     693,   948,   711,   613,  -640,   907,  -640,  -640,   694,   695,
      88,   760,  -640,   211,  -640,  -640,   447,  -640,   699,   702,
    -640,  1906,    71,   708,   709,   737,  -640,   948,   948,   784,
    -640,   710,   713,   767,  -640,   715,  -640,  -640,  -640,  -640,
    -640,  -640,   791,   795,  -640,   733,   613,  -640,   281,   613,
    -640,  -640,  1974,   718,   719,  -640,  2042,  -640,   722,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,   724,   144,  -640,
     729,   296,   109,   802,   810,  -640,  -640,   814,   215,   817,
     808,  -640,   734,   740,   181,  -640,  -640,  -640,   948,  -640,
     742,   743,   948,  -640,   744,  -640,  -640,  -640,  2110,   789,
     106,  -640,   948,  -640,  -640,  -640,   948,  1906,   752,   753,
     787,  -640,  -640,   754,  3062,  -640,  -640,  -640,   478,   757,
    2178,   478,   613,   758,  2246,  2314,   797,  -640,  -640,   790,
    2382,  -640,  2450,   948,   577,   854,   855,  -640,  -640,   216,
     711,   948,   948,    43,   766,   857,  3390,  -640,   768,   765,
     777,   861,   778,   851,  -640,   307,   948,  -640,   856,  2518,
    -640,  -640,   858,  2586,  -640,   846,   793,  -640,   794,   798,
    1906,  1906,  1906,   799,  -640,  -640,  -640,   948,  3062,  -640,
    -640,  -640,   800,   801,   804,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,   806,  -640,   811,   812,  -640,
    -640,   815,   819,   824,   826,   827,   829,   833,   834,  -640,
    -640,  -640,   843,  -640,   830,  -640,   876,   832,   837,   838,
     841,   870,  -640,   818,   860,   178,   848,   849,   933,   862,
    -640,  -640,   864,   950,  3458,  -640,  -640,   955,   866,   355,
     217,  -640,   957,  -640,   868,  -640,   959,   948,   613,   871,
     872,   941,  3119,   944,   875,  -640,  -640,  -640,  -640,  -640,
    -640,  -640,  1906,  1906,   877,  3062,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,  -640,
    2654,   879,   478,  2722,   880,   881,  -640,  -640,   883,   884,
    3526,   632,   978,  -640,  -640,  -640,   890,   894,  -640,   987,
     898,   375,   220,   311,   900,  -640,   902,   994,   905,   321,
    -640,   906,   908,   197,  -640,  -640,   909,  -640,   910,   912,
    -640,  1906,  1906,  -640,  -640,  -640,   954,  -640,  -640,   964,
    -640,  -640,  -640,  -640,   914,   390,   923,  -640,  2790,  -640,
     948,   357,   918,  -640,   927,  1018,  1019,  -640,  -640,   930,
    -640,  1021,  -640,  -640,   948,  -640,  1498,  -640,  1498,   700,
    -640,  -640,  -640,  1906,   932,   934,  -640,   935,   492,   965,
    -640,  1026,  -640,  -640,   938,   939,   382,   424,  -640,  2858,
     943,   946,  -640,  -640,  -640,  -640,  -640,  -640,   430,  -640,
     613,  -640,   947,   953,   436,  -640,  -640,  1031,  1046,   998,
    -640,  -640,  1052,   441,   967,  2926,  -640,  -640,  1058,   969,
     970,   971,   972,  1063,  -640,  1064,   975,  -640,  -640,  -640,
    -640,   976,  2994,   977,  -640,  -640,  1069,  -640,   981,  -640
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_int16 yydefact[] =
{
       3,     0,     2,     1,    53,     0,     0,     0,     0,     0,
      36,     0,    54,     0,     0,     0,     0,     0,     0,     0,
     216,   218,     0,   211,     0,     0,     0,     0,     0,     0,
       0,    55,     0,     0,     0,     0,     0,     0,     0,     4,
       5,     0,     0,    49,     0,     0,     9,    13,    15,    14,
      16,    17,    18,    19,    20,     0,    22,     0,     0,    23,
      12,    11,    10,    26,     0,     0,     0,     0,     0,     0,
       0,     0,    35,     0,   314,   314,     0,     0,     0,     0,
     289,    53,   292,     0,     0,   287,   296,   297,   298,   299,
       0,     0,     0,     0,     0,   295,     0,     0,   398,   398,
       0,   306,     0,   242,   244,   246,   248,   250,   252,   255,
     258,   261,   264,   270,   303,   291,     0,    65,    68,     0,
       0,     0,     3,     0,     0,   217,   219,     0,     0,   212,
     214,   215,    53,     0,   199,     0,   150,   147,     0,     0,
       0,     0,     0,   210,    61,    63,    62,    64,   141,    59,
       0,     0,     0,   134,   136,   133,   135,     0,     6,    58,
      45,    46,    47,    48,     0,     0,    56,     0,     0,     0,
     213,     7,     8,    21,    24,    25,    27,    28,    29,    30,
      31,    32,    33,    34,     0,   316,     0,   315,     0,     0,
       0,     0,   157,   312,   314,   266,   251,   243,   267,     0,
       0,   265,     0,     0,     0,   342,   343,   389,   358,   355,
     356,   347,   362,   370,   371,   372,   388,   368,   369,   366,
     367,   353,   351,   377,   357,   348,   386,   360,   361,   349,
     352,   359,   385,   373,   374,   380,   363,   375,   376,   383,
     387,   354,   384,   350,   344,   345,   346,   381,   382,   379,
     364,   365,   378,   288,   314,     0,   293,     0,     0,     0,
       0,     0,     0,   277,   278,   279,   280,   281,   282,   283,
     284,   285,   286,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     3,     0,   320,   320,     0,     0,     0,     3,     0,
     148,     3,   209,   208,     0,   207,     0,   204,   342,   320,
      60,     0,   320,     3,     0,     0,     0,     0,    37,     0,
       0,   342,     0,    52,    38,     0,     0,    42,     0,   342,
     339,     0,     0,   338,     0,    67,     0,    69,     0,     0,
       0,     0,     0,     0,     0,     0,   314,   290,   300,   301,
     399,   318,   398,   304,   398,     0,     0,   310,    53,     3,
     231,    49,   232,   233,   234,   235,   236,   237,   238,   239,
     240,   241,     0,     0,   247,   249,   256,   257,     0,   253,
     259,   260,   262,   263,     0,     0,   340,   342,     0,   273,
     313,    66,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    92,   330,     0,   321,     0,     0,     0,
     151,     0,   200,     0,     0,   206,   205,   202,   203,   314,
       0,   143,     0,     0,     0,   139,   137,   138,     0,    50,
       0,     0,   314,   314,    41,    39,     0,     0,     0,   154,
       0,     0,     0,   398,   317,   174,     0,   168,     0,     0,
       0,   347,   380,   158,   160,   159,     0,   294,   268,     0,
     398,     0,     0,   307,   314,   314,   308,     0,     0,   226,
       0,   254,   271,     0,   274,     0,   314,   314,     0,     3,
       0,     0,     0,     0,     0,     0,     0,     0,    54,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     3,
      54,   149,    54,     0,   142,     3,     0,    54,     0,     0,
       0,    57,     0,     0,     0,     0,    40,   396,     0,   188,
     390,   391,   152,     0,     0,     0,   174,   167,     0,     0,
       0,     0,     0,     0,   269,     0,   302,   305,     0,     0,
       0,    54,   220,     0,   221,   245,     0,   341,     0,     0,
       3,     0,     0,     0,     0,     0,     3,     0,     0,     0,
      87,     0,     0,     0,    94,     0,   322,   325,   326,   327,
     328,   329,     0,     0,   331,   333,     0,     3,   332,     0,
       3,     3,     0,     0,     0,    72,     0,     3,     0,   140,
       3,    51,    70,    71,    44,    43,   397,     0,     0,   188,
     342,     0,     0,     0,     0,   175,   176,     0,     0,     0,
       0,   156,     0,     0,     0,   319,   309,   311,     0,     3,
       0,     0,     0,     3,     0,   272,   275,   276,     0,    54,
      55,    77,     0,     3,     3,     3,     0,     0,     0,     0,
       0,    88,    94,     0,    93,    89,   324,   323,     0,     0,
       0,     0,     0,     0,     0,     0,    54,   145,   201,    54,
       0,   132,     0,     0,     0,     0,     0,   189,   190,     0,
       0,     0,     0,     0,     0,     0,     0,   174,     0,     0,
       0,     0,     0,     0,   163,     0,     0,   161,     0,     0,
     223,   222,     0,     0,   227,    54,     0,    75,     0,     0,
       0,     0,     0,     0,    78,     3,     3,     0,    90,    94,
     124,    95,     0,     0,     0,   100,   102,   104,   103,   105,
      96,   106,   107,   108,   109,     0,   111,     0,     0,   101,
     114,     0,     0,     0,     0,     0,     0,     0,     0,   123,
     334,     3,    54,   337,   335,     3,    54,    54,     0,     0,
      54,    54,   392,     0,   197,     0,     0,     0,     0,     0,
     393,   394,     0,     0,     0,   174,   174,     0,     0,     0,
       0,   172,     0,   174,     0,   169,     0,     0,     0,     0,
       0,    54,     0,    54,     0,    74,    76,     3,    85,    79,
      81,     3,     0,     0,     0,    91,    97,    98,    99,   110,
     112,   113,   115,   116,   117,   118,   119,   120,   121,   122,
       0,     0,     0,     0,     0,     0,   144,   129,     0,     0,
       0,   320,     0,   191,   155,     3,     0,     0,   174,     0,
       0,     0,     0,     0,     0,   177,     0,     0,     0,     0,
     171,     0,     0,     0,   162,     3,     0,     3,     0,     0,
      73,     0,     0,    80,    82,     3,    54,   125,   336,    54,
     126,   146,   131,   130,     0,     0,     0,   198,     0,   153,
       0,     0,     0,   179,     0,     0,     0,   174,   174,     0,
       3,     0,   170,   166,     0,   164,     0,   224,     0,   226,
     228,    86,    83,     0,     0,     0,   188,     0,     0,    54,
     395,     0,   174,   178,     0,     0,     0,     0,   180,     0,
       0,     0,   225,   230,   229,    84,   127,   128,     0,   188,
       0,     3,     0,     0,     0,   182,   184,     0,     0,    54,
     173,   165,     0,     0,     0,     0,   196,   183,     0,     0,
       0,     0,     0,     0,     3,    54,     0,   185,   181,   187,
     195,     0,     0,     0,   186,   194,    54,   192,     0,   193
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -640,  -640,  -102,  -640,  -242,  -287,   911,  -640,    -2,   980,
    -640,  -640,   929,  -240,  -236,  -617,  -629,  -614,  -612,  -611,
    -610,  -640,  -640,  -564,  -640,  -338,  -609,  -608,  -605,  -219,
     922,   657,  -604,  -603,  -591,  -119,  -640,  -640,  -640,  -640,
    -640,  -640,  -640,  -587,  -515,  -640,  -597,  -640,  -640,   796,
    -586,  -212,  -208,  -207,  -585,  -203,  -189,  -188,  -183,  -581,
    -522,   200,  -514,    33,   636,   828,   839,   -83,  -640,  -232,
     334,   322,   -65,  1000,   822,  -640,   751,  -640,  -640,  -640,
     -38,  -354,  -640,  -284,  -639,  -640,   579,  -640,   -87,  -186,
    -516,   -93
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
      43,   396,   669,   339,   341,   454,   204,   196,   704,   740,
     407,   608,   743,   253,   296,   360,   613,   362,   354,   195,
     290,   363,   130,   131,   134,   420,   620,   715,   423,   624,
     716,   201,   717,   718,   719,   722,   723,   188,   364,   724,
     726,   727,   379,   602,   102,   365,   117,   118,   762,   366,
     367,   123,   124,   728,   368,   253,   129,   729,   730,   734,
     137,    81,   120,   739,   140,   143,   440,   603,   369,   370,
     258,   788,   789,   790,   371,   306,   510,    73,   708,   345,
     323,   302,   314,   259,   307,    12,   763,   441,   415,     3,
     417,   715,   358,   315,   716,     5,   717,   718,   719,   722,
     723,   604,    75,   724,   726,   727,   121,   303,    76,   525,
      81,   618,   486,   673,   674,   632,    12,   728,    13,   546,
      31,   729,   730,   734,   197,   141,    14,   739,   279,   764,
     202,   134,   304,   605,    12,   280,    77,   765,   281,    20,
      21,   305,    23,    24,    25,   795,   471,   416,   664,   418,
      30,    31,   675,    32,   759,   254,   344,    36,    37,    74,
     526,   409,   770,   853,   854,   633,   297,   255,   357,    31,
     442,   300,   665,   858,   446,   443,   408,   375,   715,   443,
     285,   716,   619,   717,   718,   719,   722,   723,   482,   401,
     724,   726,   727,   386,   389,   676,   411,   318,   319,   414,
     697,   324,   558,   677,   728,   286,   666,   575,   729,   730,
     734,   424,   382,   383,   739,   358,   355,   470,     5,   602,
     664,   602,   891,   892,   602,   287,   288,   259,    78,   160,
     161,   162,   163,   483,   622,    79,   351,   448,   667,    12,
     397,    13,   443,   681,   758,   837,   614,   559,   875,    14,
     832,   833,   297,   686,   298,   361,   456,   467,   839,   461,
     119,   462,    20,    21,   915,    23,    24,    25,   848,   884,
     822,   122,   823,    30,    31,   687,    32,   604,   666,   604,
      36,    37,   604,   125,   325,   398,   399,   279,    43,   649,
     126,   885,   653,   134,   280,   134,   138,   281,   360,   918,
     362,   360,   493,   362,   363,   623,   721,   363,   459,   605,
     667,   605,   384,   871,   605,   602,   391,   392,   393,   394,
     139,   364,   933,   494,   364,   602,   449,   531,   365,   151,
     450,   365,   366,   367,   159,   366,   367,   368,   157,   876,
     368,   532,   152,   160,   161,   162,   163,   132,   533,   881,
     523,   369,   370,   651,   369,   370,   158,   371,   434,   435,
     371,   602,   906,   907,   912,   744,   913,   535,   671,   444,
     721,    12,   144,   604,   652,   498,   170,   551,   171,   777,
     297,   503,   191,   604,   172,   901,   602,   924,   547,   672,
     127,   153,   154,   128,   512,   513,   145,   582,   164,    43,
     778,   184,   712,   586,   713,   605,    31,   173,   714,    43,
     927,   146,    43,   536,   165,   605,   166,   429,   350,   604,
     430,   174,    43,   175,   167,   725,   538,   539,   602,   133,
     484,   147,   731,   487,   664,   489,   732,   733,   548,   549,
     602,   735,   836,   176,   604,   664,   501,   443,   628,   189,
     472,   605,   928,   473,   637,   736,   737,   721,   932,   155,
     156,   738,   874,   144,   938,    43,   712,   443,   713,   943,
     516,   177,   714,   520,   521,   650,   605,   897,   654,   655,
     190,   566,   443,   567,   193,   660,   604,   145,   662,   725,
     769,   843,   666,   178,   490,   179,   731,   491,   604,   180,
     732,   733,   146,   666,   537,   735,   181,   350,   182,   568,
     569,   570,   571,   552,   553,   554,   183,   689,   605,   736,
     737,   693,   147,   563,   667,   738,   591,   275,   276,   336,
     605,   700,   701,   702,   192,   667,   625,   866,   361,   336,
     360,   361,   362,   261,   262,   309,   363,   277,   278,    43,
     596,   474,   475,   712,   194,   713,   514,   515,   199,   714,
     572,   573,   200,   364,   612,   576,   577,   257,   615,   260,
     365,   282,   579,   580,   366,   367,   725,   283,   831,   368,
      43,   753,   754,   731,    43,   920,   921,   732,   733,   284,
     638,   639,   735,   369,   370,   376,   377,   380,   381,   371,
     289,   291,   292,   792,   793,   293,   736,   737,   159,   294,
     295,   299,   738,   311,   301,   312,   316,   327,   335,   313,
     336,   261,   262,   337,   342,   346,    43,   347,   698,   390,
     348,   395,   402,   934,   865,    43,   404,   412,   419,   810,
     413,   421,    43,   813,   425,   426,   428,   427,    43,   431,
     432,   688,    43,    43,   437,   692,   433,   439,    43,   436,
      43,   438,   480,   445,    99,   699,   447,   457,   460,   703,
     443,   463,   263,   264,   265,   266,   267,   268,   269,   270,
     271,   272,   468,   358,   469,   851,     5,    43,   464,   852,
     166,    43,   465,    74,   481,   476,   752,   477,    43,    43,
      43,   478,   485,   508,   760,   761,    43,    12,   495,    13,
     479,   497,   499,   504,   496,   517,   506,    14,   528,   779,
     529,   511,   505,   868,   530,   522,   543,   534,   527,   550,
      20,    21,   555,    23,    24,    25,   557,   562,   556,   560,
     794,    30,    31,   886,    32,   888,   561,   564,    36,    37,
     565,   578,   581,   893,   263,   264,   265,   266,   267,   268,
     269,   270,   271,   272,   583,   584,   587,   585,   589,   588,
     590,   592,   593,   359,   594,   607,   609,   595,   909,   597,
     361,   616,   617,   621,   636,   610,   626,   611,   640,   627,
      43,    43,   643,    43,   646,    80,    81,    82,   647,    83,
      84,    85,   634,   635,   641,   648,   678,   642,    43,   645,
     842,    43,   657,   658,   679,   670,   661,   663,   680,   935,
      12,   682,   683,    86,    87,    88,    89,   685,   684,    90,
      91,   696,    92,    93,   707,   116,   690,   691,   694,    80,
      81,    82,   952,    83,    84,    85,   705,   706,   709,    43,
      43,   741,   745,    94,   748,    31,   749,    95,   756,   757,
     766,   767,   771,   772,    12,   774,    43,    86,    87,    88,
      89,   773,   775,    90,    91,    96,    92,    93,    97,   776,
      98,   780,    99,   782,    43,   784,    43,   785,   786,   815,
     100,    43,   787,   791,   796,   797,   811,    94,   798,    31,
     799,    95,   812,   900,   820,   800,   801,    43,   818,   802,
      80,    81,    82,   803,    83,    84,    85,   911,   804,    96,
     805,   806,    97,   807,    98,   349,    99,   808,   809,   814,
     350,   816,   817,    43,   100,    12,   819,   826,    86,    87,
      88,    89,   824,   825,    90,    91,   821,    92,    93,   827,
      43,    80,    81,    82,   829,    83,    84,    85,   828,   834,
     835,   838,   840,   841,   846,   844,   845,   849,    94,   850,
      31,   855,    95,   857,   860,   861,    12,   862,   863,    86,
      87,    88,    89,   867,   869,    90,    91,   870,    92,    93,
      96,   872,   873,    97,   877,    98,   878,    99,   879,   880,
     882,   350,   883,   887,   889,   100,   890,   894,   896,    94,
     898,    31,   902,    95,    80,    81,    82,   895,    83,    84,
      85,   903,   904,   905,   908,   910,   916,   922,   917,   919,
     923,    96,   925,   926,    97,   939,    98,   930,    99,    12,
     931,   936,    86,    87,    88,    89,   100,   937,    90,    91,
     940,    92,    93,    80,    81,    82,   942,    83,    84,    85,
     941,   944,   946,   947,   948,   949,   950,   951,   953,   954,
     955,   957,    94,   958,    31,   959,    95,   310,    12,   317,
     326,    86,    87,    88,    89,   509,   373,    90,   273,   914,
      92,    93,   198,   410,    96,   378,   458,    97,   374,    98,
       0,    99,   601,     0,     0,     0,   545,     0,     0,   142,
       0,    94,     0,    31,     0,    95,    80,    81,    82,     0,
      83,    84,    85,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    96,     0,     0,    97,     0,    98,     0,
      99,    12,     0,     0,    86,    87,    88,    89,   100,     0,
       0,     0,     0,    92,    93,    80,    81,    82,     0,    83,
       0,    85,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,    94,     0,    31,     0,    95,     0,
      12,     0,     0,    86,    87,    88,    89,     0,     0,     0,
       0,     0,     0,     0,     0,     0,    96,     0,     0,    97,
       0,    98,     0,    99,     0,     0,     0,     0,     0,     0,
       0,   100,     0,    94,     0,    31,     0,    95,     0,     0,
       0,     0,     0,     0,     0,   329,   330,     0,     0,     0,
       0,     0,     0,     0,     0,     0,   206,   207,    97,     0,
      98,     0,    99,     0,   208,     0,   209,   210,     0,   211,
     100,   212,   213,   214,   215,   216,   217,   218,   219,   220,
     221,   222,   223,   224,   225,   226,   227,   228,   229,   230,
     231,   232,   233,   234,   235,   236,   237,   238,   239,   240,
       0,   241,   242,   243,   244,   245,   246,   247,   248,   249,
     250,   251,   252,     0,     0,   600,   330,     0,     0,     0,
       0,     0,     0,     0,     0,     0,   206,   207,     0,     0,
       0,     0,   353,     0,   208,   350,   209,   210,     0,   211,
       0,   212,   213,   214,   215,   216,   217,   218,   219,   220,
     221,   222,   223,   224,   225,   226,   227,   228,   229,   230,
     231,   232,   233,   234,   235,   236,   237,   238,   239,   240,
       0,   241,   242,   243,   244,   245,   246,   247,   248,   249,
     250,   251,   252,     0,     0,   205,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,   206,   207,     0,     0,
       0,     0,     0,     0,   208,   350,   209,   210,     0,   451,
       0,   212,   213,   214,   215,   216,   217,   218,   219,   220,
     221,   222,   223,   224,   225,   226,   227,   228,   229,   230,
     231,   232,   233,   234,   452,   236,   237,   238,   239,   240,
       0,   241,   242,   243,   244,   245,   246,   247,   248,   249,
     250,   251,   252,     4,     0,     0,     5,     0,     0,     6,
       7,     8,     9,     0,     0,    10,     0,     0,     0,     0,
       0,     0,    11,     0,     0,   453,     0,    12,     0,    13,
       0,     0,     0,     0,     0,     0,     0,    14,    15,     0,
       0,    16,     0,     0,    17,   400,     0,     0,    18,    19,
      20,    21,    22,    23,    24,    25,    26,    27,    28,    29,
       0,    30,    31,     0,    32,    33,    34,    35,    36,    37,
      38,     0,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,    39,   540,     0,   541,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,    12,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   488,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     500,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   502,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   507,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   629,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,   630,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   656,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     659,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   695,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   742,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   746,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   747,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     750,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   751,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   781,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   783,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   856,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     859,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   899,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   929,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   945,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   956,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,   358,     0,     0,     5,
       0,     0,     6,     0,     0,     0,     0,     0,   710,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
      12,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,   358,    30,    31,     5,    32,    33,    34,
      35,    36,    37,    38,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,    12,     0,    13,
       0,     0,     0,     0,     0,     0,   711,    14,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
      20,    21,     0,    23,    24,    25,     0,     0,     0,     0,
       0,    30,    31,     0,    32,     0,     0,     0,    36,    37,
     329,   330,     0,     0,     0,     0,     0,     0,     0,     0,
       0,   206,   207,     0,     0,     0,     0,     0,     0,   208,
       0,   209,   210,   847,   211,     0,   212,   213,   214,   215,
     216,   217,   218,   219,   220,   221,   222,   223,   224,   225,
     226,   227,   228,   229,   230,   231,   232,   233,   234,   235,
     236,   237,   238,   239,   240,     0,   241,   242,   243,   244,
     245,   246,   247,   248,   249,   250,   251,   252,   329,   330,
       0,     0,     0,     0,     0,     0,     0,     0,     0,   206,
     207,     0,     0,   331,     0,     0,     0,   208,     0,   209,
     210,     0,   211,     0,   212,   213,   214,   215,   216,   217,
     218,   219,   220,   221,   222,   223,   224,   225,   226,   227,
     228,   229,   230,   231,   232,   233,   234,   235,   236,   237,
     238,   239,   240,     0,   241,   242,   243,   244,   245,   246,
     247,   248,   249,   250,   251,   252,   329,   330,     0,     0,
       0,     0,     0,     0,     0,     0,     0,   206,   207,     0,
       0,   338,     0,     0,     0,   208,     0,   209,   210,     0,
     211,     0,   212,   213,   214,   215,   216,   217,   218,   219,
     220,   221,   222,   223,   224,   225,   226,   227,   228,   229,
     230,   231,   232,   233,   234,   235,   236,   237,   238,   239,
     240,     0,   241,   242,   243,   244,   245,   246,   247,   248,
     249,   250,   251,   252,   329,   330,     0,     0,     0,     0,
       0,     0,     0,     0,     0,   206,   207,     0,     0,   340,
       0,     0,     0,   208,     0,   209,   210,     0,   211,     0,
     212,   213,   214,   215,   216,   217,   218,   219,   220,   221,
     222,   223,   224,   225,   226,   227,   228,   229,   230,   231,
     232,   233,   234,   235,   236,   237,   238,   239,   240,     0,
     241,   242,   243,   244,   245,   246,   247,   248,   249,   250,
     251,   252,   329,   330,     0,     0,     0,     0,     0,     0,
       0,     0,     0,   206,   207,     0,     0,   768,     0,     0,
       0,   208,     0,   209,   210,     0,   211,     0,   212,   213,
     214,   215,   216,   217,   218,   219,   220,   221,   222,   223,
     224,   225,   226,   227,   228,   229,   230,   231,   232,   233,
     234,   235,   236,   237,   238,   239,   240,     0,   241,   242,
     243,   244,   245,   246,   247,   248,   249,   250,   251,   252,
     329,   330,     0,     0,     0,     0,     0,     0,     0,     0,
       0,   206,   207,     0,     0,   830,     0,     0,     0,   208,
       0,   209,   210,     0,   211,     0,   212,   213,   214,   215,
     216,   217,   218,   219,   220,   221,   222,   223,   224,   225,
     226,   227,   228,   229,   230,   231,   232,   233,   234,   235,
     236,   237,   238,   239,   240,     0,   241,   242,   243,   244,
     245,   246,   247,   248,   249,   250,   251,   252,   321,     0,
       0,   322,     0,     0,     0,     0,     0,     0,     0,   206,
     207,     0,     0,   864,     0,     0,     0,   208,     0,   209,
     210,     0,   211,     0,   212,   213,   214,   215,   216,   217,
     218,   219,   220,   221,   222,   223,   224,   225,   226,   227,
     228,   229,   230,   231,   232,   233,   234,   235,   236,   237,
     238,   239,   240,     0,   241,   242,   243,   244,   245,   246,
     247,   248,   249,   250,   251,   252,   205,     0,     0,   356,
       0,     0,     0,     0,     0,     0,     0,   206,   207,     0,
       0,     0,     0,     0,     0,   208,     0,   209,   210,     0,
     211,     0,   212,   213,   214,   215,   216,   217,   218,   219,
     220,   221,   222,   223,   224,   225,   226,   227,   228,   229,
     230,   231,   232,   233,   234,   235,   236,   237,   238,   239,
     240,     0,   241,   242,   243,   244,   245,   246,   247,   248,
     249,   250,   251,   252,   387,     0,     0,   388,     0,     0,
       0,     0,     0,     0,     0,   206,   207,     0,     0,     0,
       0,     0,     0,   208,     0,   209,   210,     0,   211,     0,
     212,   213,   214,   215,   216,   217,   218,   219,   220,   221,
     222,   223,   224,   225,   226,   227,   228,   229,   230,   231,
     232,   233,   234,   235,   236,   237,   238,   239,   240,     0,
     241,   242,   243,   244,   245,   246,   247,   248,   249,   250,
     251,   252,   205,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,   206,   207,     0,     0,     0,     0,     0,
       0,   208,     0,   209,   210,     0,   211,     0,   212,   213,
     214,   215,   216,   217,   218,   219,   220,   221,   222,   223,
     224,   225,   226,   227,   228,   229,   230,   231,   232,   233,
     234,   235,   236,   237,   238,   239,   240,     0,   241,   242,
     243,   244,   245,   246,   247,   248,   249,   250,   251,   252,
     308,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,   206,   207,     0,     0,     0,     0,     0,     0,   208,
       0,   209,   210,     0,   211,     0,   212,   213,   214,   215,
     216,   217,   218,   219,   220,   221,   222,   223,   224,   225,
     226,   227,   228,   229,   230,   231,   232,   233,   234,   235,
     236,   237,   238,   239,   240,     0,   241,   242,   243,   244,
     245,   246,   247,   248,   249,   250,   251,   252
};

static const yytype_int16 yycheck[] =
{
       2,   288,   599,   189,   190,   343,    99,    90,   637,   648,
     294,   526,   651,   100,   133,   257,   532,   257,   204,    84,
     122,   257,    24,    25,    26,   309,   540,   644,   312,   543,
     644,    96,   644,   644,   644,   644,   644,    75,   257,   644,
     644,   644,   274,     4,    11,   257,    13,    14,     5,   257,
     257,    18,    19,   644,   257,   142,    23,   644,   644,   644,
      27,     4,     4,   644,     4,    32,    72,    28,   257,   257,
      23,   700,   701,   702,   257,    55,   430,     4,   642,    39,
     167,     4,     4,    36,    64,    28,    43,    93,     4,     0,
       4,   708,     4,    15,   708,     7,   708,   708,   708,   708,
     708,    62,    86,   708,   708,   708,    48,    30,     4,    43,
       4,    23,   399,     4,     5,    44,    28,   708,    30,   473,
      63,   708,   708,   708,    91,    65,    38,   708,    88,    86,
      97,   133,    55,    94,    28,    95,     4,    94,    98,    51,
      52,    64,    54,    55,    56,   709,   378,    63,     4,    63,
      62,    63,    43,    65,   670,    86,   194,    69,    70,    86,
      94,    87,   677,   792,   793,    94,    92,    98,   255,    63,
      87,   138,    28,   812,    87,    92,   295,   260,   795,    92,
      47,   795,    94,   795,   795,   795,   795,   795,    47,   291,
     795,   795,   795,   280,   281,    86,   298,   164,   165,   301,
      94,   168,    47,    94,   795,    72,    62,   494,   795,   795,
     795,   313,   277,   278,   795,     4,   254,    26,     7,     4,
       4,     4,   851,   852,     4,    92,    93,    36,     4,    17,
      18,    19,    20,    92,    23,     4,   203,    87,    94,    28,
      47,    30,    92,    28,    28,    28,   533,    92,    28,    38,
     765,   766,    92,    72,    94,   257,   343,   359,   773,   352,
       4,   354,    51,    52,   893,    54,    55,    56,   782,    72,
      92,    94,    94,    62,    63,    94,    65,    62,    62,    62,
      69,    70,    62,     4,    72,    92,    93,    88,   290,   576,
       4,    94,   579,   295,    95,   297,    46,    98,   540,   896,
     540,   543,    72,   543,   540,    94,   644,   543,   346,    94,
      94,    94,   279,   828,    94,     4,   283,   284,   285,   286,
      61,   540,   919,    93,   543,     4,    94,    72,   540,     4,
      98,   543,   540,   540,     8,   543,   543,   540,    66,    28,
     543,    86,     4,    17,    18,    19,    20,     4,    93,    28,
     443,   540,   540,    72,   543,   543,    94,   540,   325,   326,
     543,     4,   877,   878,   886,   652,   888,   460,    72,   336,
     708,    28,     4,    62,    93,    87,    93,   479,    94,    72,
      92,   419,    62,    62,    94,    28,     4,   902,   475,    93,
       4,     4,     5,     7,   432,   433,    28,   499,    72,   401,
      93,    86,   644,   505,   644,    94,    63,    94,   644,   411,
      28,    43,   414,    89,    88,    94,    90,    89,    94,    62,
      92,    94,   424,    94,    98,   644,   464,   465,     4,    86,
     397,    63,   644,   400,     4,   402,   644,   644,   476,   477,
       4,   644,    87,    94,    62,     4,   413,    92,   550,    86,
      89,    94,    28,    92,   556,   644,   644,   795,    28,     4,
       5,   644,    87,     4,    28,   467,   708,    92,   708,    28,
     437,    94,   708,   440,   441,   577,    94,    87,   580,   581,
      86,     3,    92,     5,     4,   587,    62,    28,   590,   708,
     676,   778,    62,    94,    24,    94,   708,    27,    62,    94,
     708,   708,    43,    62,    91,   708,    94,    94,    94,    31,
      32,    33,    34,   480,   481,   482,    94,   619,    94,   708,
     708,   623,    63,   490,    94,   708,    89,    82,    83,    92,
      94,   633,   634,   635,    94,    94,    89,   821,   540,    92,
     782,   543,   782,    21,    22,    86,   782,    84,    85,   551,
     517,    91,    92,   795,    86,   795,     3,     4,     4,   795,
      82,    83,    86,   782,   531,    93,    94,    25,   535,    35,
     782,     3,    93,    94,   782,   782,   795,    65,   764,   782,
     582,     4,     5,   795,   586,    93,    94,   795,   795,    86,
     557,   558,   795,   782,   782,   261,   262,   275,   276,   782,
       4,    94,    94,   705,   706,    86,   795,   795,     8,    86,
      86,    98,   795,    42,    94,    86,     4,     4,    87,    94,
      92,    21,    22,    87,     4,    86,   628,    87,   630,     4,
      87,     4,    24,   920,   820,   637,     4,     4,    86,   741,
      42,     4,   644,   745,     5,     4,    42,     5,   650,     6,
      86,   618,   654,   655,    72,   622,    86,    94,   660,    86,
     662,    86,    43,    94,    90,   632,    94,    87,    92,   636,
      92,    87,    72,    73,    74,    75,    76,    77,    78,    79,
      80,    81,    93,     4,    94,   787,     7,   689,    86,   791,
      90,   693,    86,    86,    47,    86,   663,    86,   700,   701,
     702,    87,     4,    15,   671,   672,   708,    28,    87,    30,
      94,    87,    94,    87,    92,     4,    87,    38,    14,   686,
       4,    91,    94,   825,     4,    94,    26,    87,    94,    94,
      51,    52,     4,    54,    55,    56,    47,    25,    94,    94,
     707,    62,    63,   845,    65,   847,    49,    94,    69,    70,
      29,     4,    94,   855,    72,    73,    74,    75,    76,    77,
      78,    79,    80,    81,    57,    60,    94,    87,     4,    68,
      94,    87,    87,    94,    87,     4,    28,    87,   880,    87,
     782,    87,    87,    23,    47,    94,    87,    94,     4,    87,
     792,   793,    25,   795,     3,     3,     4,     5,     3,     7,
       8,     9,    94,    94,    94,    72,     4,    94,   810,    94,
     777,   813,    94,    94,     4,    86,    94,    93,     4,   921,
      28,     4,    14,    31,    32,    33,    34,    87,    94,    37,
      38,    42,    40,    41,    47,    43,    94,    94,    94,     3,
       4,     5,   944,     7,     8,     9,    94,    94,    94,   851,
     852,    94,    94,    61,    57,    63,    66,    65,     4,     4,
      94,     4,    94,    98,    28,     4,   868,    31,    32,    33,
      34,    94,    94,    37,    38,    83,    40,    41,    86,    28,
      88,    25,    90,    25,   886,    39,   888,    94,    94,    57,
      98,   893,    94,    94,    94,    94,    53,    61,    94,    63,
      94,    65,    72,   870,    86,    94,    94,   909,    67,    94,
       3,     4,     5,    94,     7,     8,     9,   884,    94,    83,
      94,    94,    86,    94,    88,    89,    90,    94,    94,    53,
      94,    94,    94,   935,    98,    28,    66,     4,    31,    32,
      33,    34,    94,    94,    37,    38,    86,    40,    41,    87,
     952,     3,     4,     5,     4,     7,     8,     9,    94,     4,
      94,     4,    94,     4,    23,    94,    94,    23,    61,    94,
      63,    94,    65,    94,    94,    94,    28,    94,    94,    31,
      32,    33,    34,     5,    94,    37,    38,    93,    40,    41,
      83,     4,    94,    86,    94,    88,    94,    90,     4,    94,
      94,    94,    94,    94,    94,    98,    94,    53,    94,    61,
      87,    63,    94,    65,     3,     4,     5,    53,     7,     8,
       9,    94,     4,     4,    94,     4,    94,    62,    94,    94,
       4,    83,    94,    94,    86,     4,    88,    94,    90,    28,
      94,    94,    31,    32,    33,    34,    98,    94,    37,    38,
       4,    40,    41,     3,     4,     5,     4,     7,     8,     9,
      62,    94,     4,    94,    94,    94,    94,     4,     4,    94,
      94,    94,    61,     4,    63,    94,    65,   148,    28,   157,
     169,    31,    32,    33,    34,   428,   258,    37,   108,   889,
      40,    41,    92,   297,    83,   273,   345,    86,   259,    88,
      -1,    90,   523,    -1,    -1,    -1,   470,    -1,    -1,    98,
      -1,    61,    -1,    63,    -1,    65,     3,     4,     5,    -1,
       7,     8,     9,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    83,    -1,    -1,    86,    -1,    88,    -1,
      90,    28,    -1,    -1,    31,    32,    33,    34,    98,    -1,
      -1,    -1,    -1,    40,    41,     3,     4,     5,    -1,     7,
      -1,     9,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    61,    -1,    63,    -1,    65,    -1,
      28,    -1,    -1,    31,    32,    33,    34,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    83,    -1,    -1,    86,
      -1,    88,    -1,    90,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    98,    -1,    61,    -1,    63,    -1,    65,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,     4,     5,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    86,    -1,
      88,    -1,    90,    -1,    23,    -1,    25,    26,    -1,    28,
      98,    30,    31,    32,    33,    34,    35,    36,    37,    38,
      39,    40,    41,    42,    43,    44,    45,    46,    47,    48,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      -1,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,    -1,    -1,     4,     5,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,
      -1,    -1,    91,    -1,    23,    94,    25,    26,    -1,    28,
      -1,    30,    31,    32,    33,    34,    35,    36,    37,    38,
      39,    40,    41,    42,    43,    44,    45,    46,    47,    48,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      -1,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,    -1,    -1,     4,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    94,    25,    26,    -1,    28,
      -1,    30,    31,    32,    33,    34,    35,    36,    37,    38,
      39,    40,    41,    42,    43,    44,    45,    46,    47,    48,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      -1,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,
      11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,
      -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,
      -1,    42,    -1,    -1,    45,    46,    -1,    -1,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    59,    60,
      -1,    62,    63,    -1,    65,    66,    67,    68,    69,    70,
      71,    -1,     4,    -1,    -1,     7,    -1,    -1,    10,    11,
      12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    -1,    94,    26,    -1,    28,    -1,    30,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,
      42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    59,    60,    -1,
      62,    63,    -1,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,
      -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,
      -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    59,    60,    -1,    62,    63,
      -1,    65,    66,    67,    68,    69,    70,    71,     4,    -1,
      -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,
      16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,
      94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,
      -1,    -1,    -1,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    59,    60,    -1,    62,    63,    -1,    65,
      66,    67,    68,    69,    70,    71,     4,    -1,    -1,     7,
      -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,
      28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,
      -1,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    59,    60,    -1,    62,    63,    -1,    65,    66,    67,
      68,    69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,
      10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,
      30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,
      -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    59,
      60,    -1,    62,    63,    -1,    65,    66,    67,    68,    69,
      70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,
      12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,
      42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    59,    60,    -1,
      62,    63,    -1,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,
      -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,
      -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    59,    60,    -1,    62,    63,
      -1,    65,    66,    67,    68,    69,    70,    71,     4,    -1,
      -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,
      16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,
      94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,
      -1,    -1,    -1,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    59,    60,    -1,    62,    63,    -1,    65,
      66,    67,    68,    69,    70,    71,     4,    -1,    -1,     7,
      -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,
      28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,
      -1,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    59,    60,    -1,    62,    63,    -1,    65,    66,    67,
      68,    69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,
      10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,
      30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,
      -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    59,
      60,    -1,    62,    63,    -1,    65,    66,    67,    68,    69,
      70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,
      12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,
      42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    59,    60,    -1,
      62,    63,    -1,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,
      -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,
      -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    59,    60,    -1,    62,    63,
      -1,    65,    66,    67,    68,    69,    70,    71,     4,    -1,
      -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,
      16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,
      94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,
      -1,    -1,    -1,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    59,    60,    -1,    62,    63,    -1,    65,
      66,    67,    68,    69,    70,    71,     4,    -1,    -1,     7,
      -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,
      28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,
      -1,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    59,    60,    -1,    62,    63,    -1,    65,    66,    67,
      68,    69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,
      10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,
      30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,
      -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    59,
      60,    -1,    62,    63,    -1,    65,    66,    67,    68,    69,
      70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,
      12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,
      42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    59,    60,    -1,
      62,    63,    -1,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,
      -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,
      -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    59,    60,    -1,    62,    63,
      -1,    65,    66,    67,    68,    69,    70,    71,     4,    -1,
      -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,
      16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,
      94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,
      -1,    -1,    -1,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    59,    60,    -1,    62,    63,    -1,    65,
      66,    67,    68,    69,    70,    71,     4,    -1,    -1,     7,
      -1,    -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,
      28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,
      -1,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    59,    60,    -1,    62,    63,    -1,    65,    66,    67,
      68,    69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,
      10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,
      30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,
      -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    59,
      60,    -1,    62,    63,    -1,    65,    66,    67,    68,    69,
      70,    71,     4,    -1,    -1,     7,    -1,    -1,    10,    11,
      12,    13,    -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    -1,    -1,    94,    -1,    28,    -1,    30,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    38,    39,    -1,    -1,
      42,    -1,    -1,    45,    -1,    -1,    -1,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    59,    60,    -1,
      62,    63,    -1,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,     7,    -1,    -1,    10,    11,    12,    13,
      -1,    -1,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    -1,    94,    -1,    28,    -1,    30,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    38,    39,    -1,    -1,    42,    -1,
      -1,    45,    -1,    -1,    -1,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    59,    60,    -1,    62,    63,
      -1,    65,    66,    67,    68,    69,    70,    71,     4,    -1,
      -1,     7,    -1,    -1,    10,    11,    12,    13,    -1,    -1,
      16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,
      94,    -1,    28,    -1,    30,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    38,    39,    -1,    -1,    42,    -1,    -1,    45,
      -1,    -1,    -1,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    59,    60,    -1,    62,    63,    -1,    65,
      66,    67,    68,    69,    70,    71,     4,    -1,    -1,     7,
      -1,    -1,    10,    -1,    -1,    -1,    -1,    -1,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,
      28,    -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      38,    39,    -1,    -1,    42,    -1,    -1,    45,    -1,    -1,
      -1,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    59,    60,     4,    62,    63,     7,    65,    66,    67,
      68,    69,    70,    71,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    28,    -1,    30,
      -1,    -1,    -1,    -1,    -1,    -1,    94,    38,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      51,    52,    -1,    54,    55,    56,    -1,    -1,    -1,    -1,
      -1,    62,    63,    -1,    65,    -1,    -1,    -1,    69,    70,
       4,     5,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    15,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    25,    26,    94,    28,    -1,    30,    31,    32,    33,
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
      64,    65,    66,    67,    68,    69,    70,    71,     4,    -1,
      -1,     7,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,
      16,    -1,    -1,    87,    -1,    -1,    -1,    23,    -1,    25,
      26,    -1,    28,    -1,    30,    31,    32,    33,    34,    35,
      36,    37,    38,    39,    40,    41,    42,    43,    44,    45,
      46,    47,    48,    49,    50,    51,    52,    53,    54,    55,
      56,    57,    58,    -1,    60,    61,    62,    63,    64,    65,
      66,    67,    68,    69,    70,    71,     4,    -1,    -1,     7,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,
      -1,    -1,    -1,    -1,    -1,    23,    -1,    25,    26,    -1,
      28,    -1,    30,    31,    32,    33,    34,    35,    36,    37,
      38,    39,    40,    41,    42,    43,    44,    45,    46,    47,
      48,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    -1,    60,    61,    62,    63,    64,    65,    66,    67,
      68,    69,    70,    71,     4,    -1,    -1,     7,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    25,    26,    -1,    28,    -1,
      30,    31,    32,    33,    34,    35,    36,    37,    38,    39,
      40,    41,    42,    43,    44,    45,    46,    47,    48,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    -1,
      60,    61,    62,    63,    64,    65,    66,    67,    68,    69,
      70,    71,     4,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    15,    16,    -1,    -1,    -1,    -1,    -1,
      -1,    23,    -1,    25,    26,    -1,    28,    -1,    30,    31,
      32,    33,    34,    35,    36,    37,    38,    39,    40,    41,
      42,    43,    44,    45,    46,    47,    48,    49,    50,    51,
      52,    53,    54,    55,    56,    57,    58,    -1,    60,    61,
      62,    63,    64,    65,    66,    67,    68,    69,    70,    71,
       4,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    15,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,
      -1,    25,    26,    -1,    28,    -1,    30,    31,    32,    33,
      34,    35,    36,    37,    38,    39,    40,    41,    42,    43,
      44,    45,    46,    47,    48,    49,    50,    51,    52,    53,
      54,    55,    56,    57,    58,    -1,    60,    61,    62,    63,
      64,    65,    66,    67,    68,    69,    70,    71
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
      86,    86,    92,    94,    94,    94,     4,    87,    94,     4,
      87,   188,   143,   143,     4,    94,    87,    28,     4,   143,
      94,     4,   162,   104,    94,    94,    23,    94,   161,    23,
      94,   101,   101,   115,   115,    94,    28,    94,   183,    28,
      94,    94,    94,    94,    87,   188,   182,     5,   101,    94,
      93,   143,     4,    94,    87,    28,    28,    94,    94,     4,
      94,    28,    94,    94,    72,    94,   101,    94,   101,    94,
      94,   115,   115,   101,    53,    53,    94,    87,    87,    28,
     162,    28,    94,    94,     4,     4,   143,   143,    94,   101,
       4,   162,   159,   159,   160,   115,    94,    94,   145,    94,
      93,    94,    62,     4,   143,    94,    94,    28,    28,    28,
      94,    94,    28,   145,   104,   101,    94,    94,    28,     4,
       4,    62,     4,    28,    94,    28,     4,    94,    94,    94,
      94,     4,   101,     4,    94,    94,    28,    94,     4,    94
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
     144,   144,   144,   144,   144,   144,   144,   144,   145,   145,
     145,   146,   146,   146,   146,   146,   146,   147,   147,   148,
     148,   149,   150,   150,   150,   150,   150,   150,   150,   150,
     151,   152,   152,   153,   154,   155,   156,   156,   157,   157,
     158,   158,   159,   159,   159,   159,   160,   160,   160,   160,
     160,   161,   161,   161,   161,   161,   161,   161,   161,   161,
     161,   161,   162,   162,   163,   163,   164,   164,   165,   165,
     166,   166,   167,   167,   167,   168,   168,   168,   169,   169,
     169,   170,   170,   170,   171,   171,   171,   171,   171,   171,
     172,   172,   172,   172,   172,   172,   172,   173,   173,   173,
     173,   173,   173,   173,   173,   173,   173,   174,   174,   174,
     174,   174,   174,   174,   174,   174,   174,   174,   174,   174,
     174,   174,   174,   174,   175,   175,   176,   176,   176,   176,
     177,   177,   178,   178,   179,   179,   180,   180,   181,   181,
     182,   182,   183,   183,   183,   183,   183,   183,   183,   183,
     184,   184,   184,   184,   184,   184,   184,   184,   185,   185,
     186,   186,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     187,   187,   187,   187,   187,   187,   187,   187,   187,   187,
     188,   188,   188,   188,   188,   188,   189,   189,   190,   190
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
       6,     9,     7,     8,     7,     9,    10,     9,     0,     2,
       2,     3,    10,    12,    10,     9,     7,     1,     3,     1,
       3,     7,     4,     4,     3,     4,     4,     3,     3,     3,
       2,     1,     2,     2,     2,     2,     1,     2,     1,     2,
       6,     6,     3,     3,     6,     7,     0,     3,     6,     7,
       7,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     2,     1,     5,     1,     3,     1,     3,
       1,     2,     1,     3,     4,     1,     3,     3,     1,     3,
       3,     1,     3,     3,     1,     2,     2,     2,     4,     5,
       1,     4,     6,     3,     4,     6,     6,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     2,     1,
       3,     1,     1,     2,     4,     1,     1,     1,     1,     1,
       3,     3,     5,     1,     3,     5,     0,     3,     3,     5,
       0,     3,     2,     3,     0,     1,     1,     3,     1,     4,
       0,     1,     1,     2,     2,     1,     1,     1,     1,     1,
       1,     3,     3,     3,     5,     5,     7,     5,     1,     1,
       1,     3,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       3,     3,     6,     6,     6,     9,     1,     2,     0,     2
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
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3561 "src/parser.tab.c"
        break;

    case YYSYMBOL_STRING: /* STRING  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3567 "src/parser.tab.c"
        break;

    case YYSYMBOL_LENS_CONTENT: /* LENS_CONTENT  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3573 "src/parser.tab.c"
        break;

    case YYSYMBOL_QUALIFIED_IDENT: /* QUALIFIED_IDENT  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3579 "src/parser.tab.c"
        break;

    case YYSYMBOL_MODIFIER_PREFIX: /* MODIFIER_PREFIX  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3585 "src/parser.tab.c"
        break;

    case YYSYMBOL_MODIFIER_VALUE: /* MODIFIER_VALUE  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3591 "src/parser.tab.c"
        break;

    case YYSYMBOL_SQL_TEXT: /* SQL_TEXT  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3597 "src/parser.tab.c"
        break;

    case YYSYMBOL_program: /* program  */
#line 1143 "src/parser.y"
            { (void) ((*yyvaluep).stmt_list); }
#line 3603 "src/parser.tab.c"
        break;

    case YYSYMBOL_statement_list: /* statement_list  */
#line 1076 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3609 "src/parser.tab.c"
        break;

    case YYSYMBOL_statement: /* statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3615 "src/parser.tab.c"
        break;

    case YYSYMBOL_assignment: /* assignment  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3621 "src/parser.tab.c"
        break;

    case YYSYMBOL_type_lock: /* type_lock  */
#line 1131 "src/parser.y"
            { ast_type_lock_free(((*yyvaluep).type_lock)); }
#line 3627 "src/parser.tab.c"
        break;

    case YYSYMBOL_lvalue: /* lvalue  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3633 "src/parser.tab.c"
        break;

    case YYSYMBOL_variable_name: /* variable_name  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3639 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_lens: /* comparison_lens  */
#line 1125 "src/parser.y"
            { ast_free_modifier_use(((*yyvaluep).modifier)); }
#line 3645 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_name: /* modifier_name  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3651 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_word: /* modifier_word  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3657 "src/parser.tab.c"
        break;

    case YYSYMBOL_print_statement: /* print_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3663 "src/parser.tab.c"
        break;

    case YYSYMBOL_call_statement: /* call_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3669 "src/parser.tab.c"
        break;

    case YYSYMBOL_with_lock_statement: /* with_lock_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3675 "src/parser.tab.c"
        break;

    case YYSYMBOL_for_end: /* for_end  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3681 "src/parser.tab.c"
        break;

    case YYSYMBOL_for_each_statement: /* for_each_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3687 "src/parser.tab.c"
        break;

    case YYSYMBOL_do_loop_statement: /* do_loop_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3693 "src/parser.tab.c"
        break;

    case YYSYMBOL_while_statement: /* while_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3699 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_statement: /* consider_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3705 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_branch_list: /* consider_branch_list  */
#line 1123 "src/parser.y"
            { ast_free_consider_branch_list(((*yyvaluep).consider_branch_list)); }
#line 3711 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_else_opt: /* consider_else_opt  */
#line 1076 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3717 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_statement_list: /* consider_statement_list  */
#line 1076 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3723 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_body_statement: /* consider_body_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3729 "src/parser.tab.c"
        break;

    case YYSYMBOL_function_statement: /* function_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3735 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_statement: /* modifier_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3741 "src/parser.tab.c"
        break;

    case YYSYMBOL_program_statement: /* program_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3747 "src/parser.tab.c"
        break;

    case YYSYMBOL_library_statement: /* library_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3753 "src/parser.tab.c"
        break;

    case YYSYMBOL_use_statement: /* use_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3759 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_signature: /* modifier_signature  */
#line 1126 "src/parser.y"
            { ast_free_modifier_signature(((*yyvaluep).modifier_signature)); }
#line 3765 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_context: /* modifier_context  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3771 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_statement: /* watch_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3777 "src/parser.tab.c"
        break;

    case YYSYMBOL_unwatch_statement: /* unwatch_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3783 "src/parser.tab.c"
        break;

    case YYSYMBOL_wait_statement: /* wait_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3789 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_target_list: /* watch_target_list  */
#line 1124 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 3795 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_statement: /* server_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3801 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_block: /* shape_block  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3807 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_body: /* shape_body  */
#line 1133 "src/parser.y"
            { ast_free_shape_body(((*yyvaluep).shape_body)); }
#line 3813 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_field: /* shape_field  */
#line 1132 "src/parser.y"
            { ast_free_shape_field(((*yyvaluep).shape_field)); }
#line 3819 "src/parser.tab.c"
        break;

    case YYSYMBOL_gsql_block: /* gsql_block  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3825 "src/parser.tab.c"
        break;

    case YYSYMBOL_window_block: /* window_block  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3831 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_item_list: /* server_item_list  */
#line 1130 "src/parser.y"
            { ast_free_server_item_list(((*yyvaluep).server_item_list)); }
#line 3837 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_item: /* server_item  */
#line 1129 "src/parser.y"
            { AstServerItemList one = ast_server_item_list_append(ast_server_item_list_empty(), ((*yyvaluep).server_item)); ast_free_server_item_list(one); }
#line 3843 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_string_list: /* server_string_list  */
#line 1124 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 3849 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_target_path: /* watch_target_path  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3855 "src/parser.tab.c"
        break;

    case YYSYMBOL_without_watchers_statement: /* without_watchers_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3861 "src/parser.tab.c"
        break;

    case YYSYMBOL_on_error_statement: /* on_error_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3867 "src/parser.tab.c"
        break;

    case YYSYMBOL_error_statement: /* error_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3873 "src/parser.tab.c"
        break;

    case YYSYMBOL_return_statement: /* return_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3879 "src/parser.tab.c"
        break;

    case YYSYMBOL_label_statement: /* label_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3885 "src/parser.tab.c"
        break;

    case YYSYMBOL_goto_statement: /* goto_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3891 "src/parser.tab.c"
        break;

    case YYSYMBOL_gosub_statement: /* gosub_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3897 "src/parser.tab.c"
        break;

    case YYSYMBOL_break_statement: /* break_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3903 "src/parser.tab.c"
        break;

    case YYSYMBOL_continue_statement: /* continue_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3909 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_statement: /* if_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3915 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_block_tail: /* if_block_tail  */
#line 1076 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3921 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_inline_tail: /* if_inline_tail  */
#line 1076 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3927 "src/parser.tab.c"
        break;

    case YYSYMBOL_inline_statement: /* inline_statement  */
#line 1120 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3933 "src/parser.tab.c"
        break;

    case YYSYMBOL_expression: /* expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3939 "src/parser.tab.c"
        break;

    case YYSYMBOL_conditional_expression: /* conditional_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3945 "src/parser.tab.c"
        break;

    case YYSYMBOL_or_expression: /* or_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3951 "src/parser.tab.c"
        break;

    case YYSYMBOL_and_expression: /* and_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3957 "src/parser.tab.c"
        break;

    case YYSYMBOL_not_expression: /* not_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3963 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_expression: /* comparison_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3969 "src/parser.tab.c"
        break;

    case YYSYMBOL_set_expression: /* set_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3975 "src/parser.tab.c"
        break;

    case YYSYMBOL_additive_expression: /* additive_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3981 "src/parser.tab.c"
        break;

    case YYSYMBOL_multiplicative_expression: /* multiplicative_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3987 "src/parser.tab.c"
        break;

    case YYSYMBOL_unary_expression: /* unary_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3993 "src/parser.tab.c"
        break;

    case YYSYMBOL_postfix_expression: /* postfix_expression  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3999 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_operator: /* comparison_operator  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4005 "src/parser.tab.c"
        break;

    case YYSYMBOL_primary: /* primary  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4011 "src/parser.tab.c"
        break;

    case YYSYMBOL_record_literal: /* record_literal  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4017 "src/parser.tab.c"
        break;

    case YYSYMBOL_ident_suffix: /* ident_suffix  */
#line 1127 "src/parser.y"
            { free(((*yyvaluep).ident_suffix).name); ast_free_expr_list(((*yyvaluep).ident_suffix).args); }
#line 4023 "src/parser.tab.c"
        break;

    case YYSYMBOL_ident_dot_suffix: /* ident_dot_suffix  */
#line 1127 "src/parser.y"
            { free(((*yyvaluep).ident_suffix).name); ast_free_expr_list(((*yyvaluep).ident_suffix).args); }
#line 4029 "src/parser.tab.c"
        break;

    case YYSYMBOL_argument_list_opt: /* argument_list_opt  */
#line 1121 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4035 "src/parser.tab.c"
        break;

    case YYSYMBOL_argument_list: /* argument_list  */
#line 1121 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4041 "src/parser.tab.c"
        break;

    case YYSYMBOL_array_argument_list: /* array_argument_list  */
#line 1121 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4047 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_list_opt: /* parameter_list_opt  */
#line 1124 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4053 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_default: /* parameter_default  */
#line 1119 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4059 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_list: /* parameter_list  */
#line 1124 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4065 "src/parser.tab.c"
        break;

    case YYSYMBOL_field_name: /* field_name  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4071 "src/parser.tab.c"
        break;

    case YYSYMBOL_projection_names: /* projection_names  */
#line 1124 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4077 "src/parser.tab.c"
        break;

    case YYSYMBOL_dot_field_name: /* dot_field_name  */
#line 1118 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4083 "src/parser.tab.c"
        break;

    case YYSYMBOL_record_field_list: /* record_field_list  */
#line 1122 "src/parser.y"
            { ast_free_record_field_list(((*yyvaluep).record_field_list)); }
#line 4089 "src/parser.tab.c"
        break;

    case YYSYMBOL_field_policy: /* field_policy  */
#line 1128 "src/parser.y"
            { ast_free_expr(((*yyvaluep).field_policy).reset_expr); }
#line 4095 "src/parser.tab.c"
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

#line 4195 "src/parser.tab.c"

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
#line 1148 "src/parser.y"
                     { ctx->parsed_program = (yyvsp[0].stmt_list); (yyval.stmt_list) = (yyvsp[0].stmt_list); }
#line 4408 "src/parser.tab.c"
    break;

  case 3: /* statement_list: %empty  */
#line 1152 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 4414 "src/parser.tab.c"
    break;

  case 4: /* statement_list: statement_list NEWLINE  */
#line 1153 "src/parser.y"
                             { (yyval.stmt_list) = (yyvsp[-1].stmt_list); }
#line 4420 "src/parser.tab.c"
    break;

  case 5: /* statement_list: statement_list statement  */
#line 1154 "src/parser.y"
                               { (yyval.stmt_list) = ast_stmt_list_append((yyvsp[-1].stmt_list), (yyvsp[0].stmt)); }
#line 4426 "src/parser.tab.c"
    break;

  case 6: /* statement: assignment NEWLINE  */
#line 1158 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4432 "src/parser.tab.c"
    break;

  case 7: /* statement: print_statement NEWLINE  */
#line 1159 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4438 "src/parser.tab.c"
    break;

  case 8: /* statement: call_statement NEWLINE  */
#line 1160 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4444 "src/parser.tab.c"
    break;

  case 9: /* statement: with_lock_statement  */
#line 1161 "src/parser.y"
                          { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4450 "src/parser.tab.c"
    break;

  case 10: /* statement: window_block  */
#line 1162 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4456 "src/parser.tab.c"
    break;

  case 11: /* statement: gsql_block  */
#line 1163 "src/parser.y"
                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4462 "src/parser.tab.c"
    break;

  case 12: /* statement: shape_block  */
#line 1164 "src/parser.y"
                  { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4468 "src/parser.tab.c"
    break;

  case 13: /* statement: for_each_statement  */
#line 1165 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4474 "src/parser.tab.c"
    break;

  case 14: /* statement: while_statement  */
#line 1166 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4480 "src/parser.tab.c"
    break;

  case 15: /* statement: do_loop_statement  */
#line 1167 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4486 "src/parser.tab.c"
    break;

  case 16: /* statement: consider_statement  */
#line 1168 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4492 "src/parser.tab.c"
    break;

  case 17: /* statement: function_statement  */
#line 1169 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4498 "src/parser.tab.c"
    break;

  case 18: /* statement: modifier_statement  */
#line 1170 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4504 "src/parser.tab.c"
    break;

  case 19: /* statement: program_statement  */
#line 1171 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4510 "src/parser.tab.c"
    break;

  case 20: /* statement: library_statement  */
#line 1172 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4516 "src/parser.tab.c"
    break;

  case 21: /* statement: use_statement NEWLINE  */
#line 1173 "src/parser.y"
                            { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4522 "src/parser.tab.c"
    break;

  case 22: /* statement: watch_statement  */
#line 1174 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4528 "src/parser.tab.c"
    break;

  case 23: /* statement: server_statement  */
#line 1175 "src/parser.y"
                       { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4534 "src/parser.tab.c"
    break;

  case 24: /* statement: unwatch_statement NEWLINE  */
#line 1176 "src/parser.y"
                                { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4540 "src/parser.tab.c"
    break;

  case 25: /* statement: wait_statement NEWLINE  */
#line 1177 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4546 "src/parser.tab.c"
    break;

  case 26: /* statement: without_watchers_statement  */
#line 1178 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4552 "src/parser.tab.c"
    break;

  case 27: /* statement: on_error_statement NEWLINE  */
#line 1179 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4558 "src/parser.tab.c"
    break;

  case 28: /* statement: error_statement NEWLINE  */
#line 1180 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4564 "src/parser.tab.c"
    break;

  case 29: /* statement: return_statement NEWLINE  */
#line 1181 "src/parser.y"
                               { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4570 "src/parser.tab.c"
    break;

  case 30: /* statement: label_statement NEWLINE  */
#line 1182 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4576 "src/parser.tab.c"
    break;

  case 31: /* statement: goto_statement NEWLINE  */
#line 1183 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4582 "src/parser.tab.c"
    break;

  case 32: /* statement: gosub_statement NEWLINE  */
#line 1184 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4588 "src/parser.tab.c"
    break;

  case 33: /* statement: break_statement NEWLINE  */
#line 1185 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4594 "src/parser.tab.c"
    break;

  case 34: /* statement: continue_statement NEWLINE  */
#line 1186 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4600 "src/parser.tab.c"
    break;

  case 35: /* statement: if_statement  */
#line 1187 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4606 "src/parser.tab.c"
    break;

  case 36: /* statement: DIM  */
#line 1193 "src/parser.y"
          {
        (yyval.stmt) = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column,
                            (yylsp[0]).last_line, (yylsp[0]).last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
#line 4619 "src/parser.tab.c"
    break;

  case 37: /* assignment: lvalue OP_EQ expression  */
#line 1204 "src/parser.y"
                              {
        if ((yyvsp[-2].expr)->kind == AST_EXPR_IDENT) {
            bound_note(ctx, (yyvsp[-2].expr)->as.ident, (yylsp[-2]).first_line);
        }
        (yyval.stmt) = ast_assign((yyvsp[-2].expr), ast_modifier_none(), (yyvsp[0].expr));
      }
#line 4630 "src/parser.tab.c"
    break;

  case 38: /* assignment: lvalue compound_op expression  */
#line 1214 "src/parser.y"
                                    { (yyval.stmt) = ast_assign_op((yyvsp[-2].expr), ast_modifier_none(), (yyvsp[0].expr), (yyvsp[-1].op_char)); }
#line 4636 "src/parser.tab.c"
    break;

  case 39: /* assignment: lvalue comparison_lens compound_op expression  */
#line 1215 "src/parser.y"
                                                    {
        if (!is_modifier_target_expr((yyvsp[-3].expr))) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        (yyval.stmt) = ast_assign_op((yyvsp[-3].expr), (yyvsp[-2].modifier), (yyvsp[0].expr), (yyvsp[-1].op_char));
      }
#line 4650 "src/parser.tab.c"
    break;

  case 40: /* assignment: variable_name COLON type_lock OP_EQ expression  */
#line 1231 "src/parser.y"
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
#line 4665 "src/parser.tab.c"
    break;

  case 41: /* assignment: lvalue comparison_lens OP_EQ expression  */
#line 1241 "src/parser.y"
                                              {
        if (!is_modifier_target_expr((yyvsp[-3].expr))) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        (yyval.stmt) = ast_assign((yyvsp[-3].expr), (yyvsp[-2].modifier), (yyvsp[0].expr));
      }
#line 4679 "src/parser.tab.c"
    break;

  case 42: /* type_lock: IDENT  */
#line 1255 "src/parser.y"
            { (yyval.type_lock) = ast_type_lock((yyvsp[0].text), NULL, (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 4685 "src/parser.tab.c"
    break;

  case 43: /* type_lock: IDENT LPAREN IDENT RPAREN  */
#line 1256 "src/parser.y"
                                { (yyval.type_lock) = ast_type_lock((yyvsp[-3].text), (yyvsp[-1].text), (yylsp[-3]).first_line, (yylsp[-3]).first_column); }
#line 4691 "src/parser.tab.c"
    break;

  case 44: /* type_lock: IDENT LPAREN NUMBER RPAREN  */
#line 1259 "src/parser.y"
                                 {
        char digits[64];
        if ((yyvsp[-1].numlit).is_exact && (yyvsp[-1].numlit).exact >= 0) {
            snprintf(digits, sizeof digits, "%lld", (yyvsp[-1].numlit).exact);
        } else {
            snprintf(digits, sizeof digits, "%.17g", (yyvsp[-1].numlit).value);
        }
        (yyval.type_lock) = ast_type_lock((yyvsp[-3].text), kw_name(digits), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
    }
#line 4705 "src/parser.tab.c"
    break;

  case 45: /* compound_op: PLUS_EQ  */
#line 1271 "src/parser.y"
               { (yyval.op_char) = '+'; }
#line 4711 "src/parser.tab.c"
    break;

  case 46: /* compound_op: MINUS_EQ  */
#line 1272 "src/parser.y"
               { (yyval.op_char) = '-'; }
#line 4717 "src/parser.tab.c"
    break;

  case 47: /* compound_op: STAR_EQ  */
#line 1273 "src/parser.y"
               { (yyval.op_char) = '*'; }
#line 4723 "src/parser.tab.c"
    break;

  case 48: /* compound_op: SLASH_EQ  */
#line 1274 "src/parser.y"
               { (yyval.op_char) = '/'; }
#line 4729 "src/parser.tab.c"
    break;

  case 49: /* lvalue: variable_name  */
#line 1278 "src/parser.y"
                                 { (yyval.expr) = expr_at(ast_ident((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 4735 "src/parser.tab.c"
    break;

  case 50: /* lvalue: lvalue LBRACKET expression RBRACKET  */
#line 1279 "src/parser.y"
                                                       { (yyval.expr) = expr_at(ast_index((yyvsp[-3].expr), (yyvsp[-1].expr)), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 4741 "src/parser.tab.c"
    break;

  case 51: /* lvalue: lvalue LBRACKET expression COMMA argument_list RBRACKET  */
#line 1283 "src/parser.y"
                                                                           {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[-3].expr));
        for (size_t i = 0; i < (yyvsp[-1].expr_list).count; i++) {
            items = ast_expr_list_append(items, (yyvsp[-1].expr_list).items[i]);
        }
        free((yyvsp[-1].expr_list).items);
        (yyval.expr) = expr_at(ast_index_list((yyvsp[-5].expr), items), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 4754 "src/parser.tab.c"
    break;

  case 52: /* lvalue: lvalue DOT dot_field_name  */
#line 1291 "src/parser.y"
                                             { (yyval.expr) = expr_at(ast_field((yyvsp[-2].expr), (yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 4760 "src/parser.tab.c"
    break;

  case 53: /* variable_name: IDENT  */
#line 1295 "src/parser.y"
                         { (yyval.text) = (yyvsp[0].text); }
#line 4766 "src/parser.tab.c"
    break;

  case 54: /* variable_name: END  */
#line 1296 "src/parser.y"
                       { (yyval.text) = copy_const("end"); }
#line 4772 "src/parser.tab.c"
    break;

  case 55: /* variable_name: NEXT  */
#line 1297 "src/parser.y"
                        { (yyval.text) = copy_const("next"); }
#line 4778 "src/parser.tab.c"
    break;

  case 56: /* $@1: %empty  */
#line 1308 "src/parser.y"
             { lexer_begin_lens_content(ctx->active_lexer); }
#line 4784 "src/parser.tab.c"
    break;

  case 57: /* comparison_lens: LBRACE $@1 LENS_CONTENT RBRACE  */
#line 1308 "src/parser.y"
                                                                                  {
        (yyval.modifier) = parse_modifier_use((yyvsp[-1].text));
      }
#line 4792 "src/parser.tab.c"
    break;

  case 58: /* comparison_lens: MODIFIER_PREFIX  */
#line 1316 "src/parser.y"
                      { (yyval.modifier) = parse_modifier_use((yyvsp[0].text)); }
#line 4798 "src/parser.tab.c"
    break;

  case 59: /* modifier_name: modifier_word  */
#line 1320 "src/parser.y"
                    { (yyval.text) = (yyvsp[0].text); }
#line 4804 "src/parser.tab.c"
    break;

  case 60: /* modifier_name: modifier_name modifier_word  */
#line 1321 "src/parser.y"
                                  { (yyval.text) = join_words((yyvsp[-1].text), (yyvsp[0].text)); }
#line 4810 "src/parser.tab.c"
    break;

  case 61: /* modifier_word: IDENT  */
#line 1325 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 4816 "src/parser.tab.c"
    break;

  case 62: /* modifier_word: TO  */
#line 1326 "src/parser.y"
         { (yyval.text) = copy_const("to"); }
#line 4822 "src/parser.tab.c"
    break;

  case 63: /* modifier_word: END  */
#line 1327 "src/parser.y"
          { (yyval.text) = copy_const("end"); }
#line 4828 "src/parser.tab.c"
    break;

  case 64: /* modifier_word: NEXT  */
#line 1328 "src/parser.y"
           { (yyval.text) = copy_const("next"); }
#line 4834 "src/parser.tab.c"
    break;

  case 65: /* print_statement: PRINT expression  */
#line 1332 "src/parser.y"
                       { (yyval.stmt) = ast_print((yyvsp[0].expr)); }
#line 4840 "src/parser.tab.c"
    break;

  case 66: /* print_statement: PRINT TO ERROR_VALUE expression  */
#line 1338 "src/parser.y"
                                      { (yyval.stmt) = ast_print_error((yyvsp[0].expr)); }
#line 4846 "src/parser.tab.c"
    break;

  case 67: /* call_statement: IDENT LPAREN argument_list_opt RPAREN  */
#line 1342 "src/parser.y"
                                            { (yyval.stmt) = ast_expr_stmt(ast_call((yyvsp[-3].text), (yyvsp[-1].expr_list))); }
#line 4852 "src/parser.tab.c"
    break;

  case 68: /* call_statement: TRY expression  */
#line 1345 "src/parser.y"
                     { (yyval.stmt) = ast_expr_stmt(expr_at(ast_unary(copy_const("try"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column)); }
#line 4858 "src/parser.tab.c"
    break;

  case 69: /* call_statement: QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 1346 "src/parser.y"
                                                      {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident((yyvsp[-3].text), &library, &name);
        (yyval.stmt) = ast_expr_stmt(ast_qualified_call(library, name, (yyvsp[-1].expr_list)));
      }
#line 4869 "src/parser.tab.c"
    break;

  case 70: /* call_statement: lvalue DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 1352 "src/parser.y"
                                                       {
        /* Bare chained-method-call statement with an lvalue receiver ending in a
         * plain IDENT method (e.g. a[0].show()). */
        (yyval.stmt) = ast_expr_stmt(expr_at(ast_method_call((yyvsp[-5].expr), (yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column));
      }
#line 4879 "src/parser.tab.c"
    break;

  case 71: /* call_statement: lvalue DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 1357 "src/parser.y"
                                                                 {
        /* Bare chained-method-call statement where the lexer folded the trailing
         * `field.method(` into one QUALIFIED_IDENT (e.g. holder.widget.present()). */
        char *field = NULL;
        char *method = NULL;
        split_qualified_ident((yyvsp[-3].text), &field, &method);
        AstExpr *recv = expr_at(ast_field((yyvsp[-5].expr), field), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
        (yyval.stmt) = ast_expr_stmt(expr_at(ast_method_call(recv, method, (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column));
      }
#line 4893 "src/parser.tab.c"
    break;

  case 72: /* call_statement: ERROR_VALUE DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 1366 "src/parser.y"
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
#line 4908 "src/parser.tab.c"
    break;

  case 73: /* with_lock_statement: WITH IDENT LPAREN expression RPAREN NEWLINE statement_list END WITH NEWLINE  */
#line 1379 "src/parser.y"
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
#line 4931 "src/parser.tab.c"
    break;

  case 74: /* for_end: END FOR NEWLINE  */
#line 1408 "src/parser.y"
                                 { (yyval.text) = NULL; }
#line 4937 "src/parser.tab.c"
    break;

  case 75: /* for_end: NEXT NEWLINE  */
#line 1409 "src/parser.y"
                                 { (yyval.text) = NULL; }
#line 4943 "src/parser.tab.c"
    break;

  case 76: /* for_end: NEXT variable_name NEWLINE  */
#line 1410 "src/parser.y"
                                 { (yyval.text) = (yyvsp[-1].text); }
#line 4949 "src/parser.tab.c"
    break;

  case 77: /* for_each_statement: FOR IDENT IN expression NEWLINE statement_list for_end  */
#line 1414 "src/parser.y"
                                                             {
        if (!for_end_matches(ctx, (yyvsp[-5].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-5].text), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 4959 "src/parser.tab.c"
    break;

  case 78: /* for_each_statement: FOR EACH IDENT IN expression NEWLINE statement_list for_end  */
#line 1419 "src/parser.y"
                                                                  {
        if (!for_end_matches(ctx, (yyvsp[-5].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-5].text), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 4969 "src/parser.tab.c"
    break;

  case 79: /* for_each_statement: FOR IDENT COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1436 "src/parser.y"
                                                                         {
        if (!for_each_index_distinct(ctx, (yyvsp[-7].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 4981 "src/parser.tab.c"
    break;

  case 80: /* for_each_statement: FOR EACH IDENT COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1443 "src/parser.y"
                                                                              {
        if (!for_each_index_distinct(ctx, (yyvsp[-7].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 4993 "src/parser.tab.c"
    break;

  case 81: /* for_each_statement: FOR IDENT COLON type_lock IN expression NEWLINE statement_list for_end  */
#line 1454 "src/parser.y"
                                                                             {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-7].text), (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                  (yylsp[-5]).last_line, (yylsp[-5]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-7].text), (yyvsp[-5].type_lock), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5007 "src/parser.tab.c"
    break;

  case 82: /* for_each_statement: FOR EACH IDENT COLON type_lock IN expression NEWLINE statement_list for_end  */
#line 1463 "src/parser.y"
                                                                                  {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-7].text), (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                  (yylsp[-5]).last_line, (yylsp[-5]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-7].text), (yyvsp[-5].type_lock), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5021 "src/parser.tab.c"
    break;

  case 83: /* for_each_statement: FOR IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1472 "src/parser.y"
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
#line 5037 "src/parser.tab.c"
    break;

  case 84: /* for_each_statement: FOR EACH IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1483 "src/parser.y"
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
#line 5053 "src/parser.tab.c"
    break;

  case 85: /* for_each_statement: FOR IDENT OP_EQ expression TO expression NEWLINE statement_list for_end  */
#line 1497 "src/parser.y"
                                                                              {
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        (yyval.stmt) = ast_for_range((yyvsp[-7].text), (yyvsp[-5].expr), (yyvsp[-3].expr), NULL, (yyvsp[-1].stmt_list));
      }
#line 5063 "src/parser.tab.c"
    break;

  case 86: /* for_each_statement: FOR IDENT OP_EQ expression TO expression STEP expression NEWLINE statement_list for_end  */
#line 1502 "src/parser.y"
                                                                                              {
        if (!for_end_matches(ctx, (yyvsp[-9].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-9].text), (yylsp[-9]).first_line);
        (yyval.stmt) = ast_for_range((yyvsp[-9].text), (yyvsp[-7].expr), (yyvsp[-5].expr), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5073 "src/parser.tab.c"
    break;

  case 87: /* do_loop_statement: DO NEWLINE statement_list UNTIL expression NEWLINE  */
#line 1524 "src/parser.y"
                                                         {
        (yyval.stmt) = ast_do_loop((yyvsp[-3].stmt_list), (yyvsp[-1].expr));
      }
#line 5081 "src/parser.tab.c"
    break;

  case 88: /* while_statement: WHILE expression NEWLINE statement_list END WHILE NEWLINE  */
#line 1530 "src/parser.y"
                                                                {
        (yyval.stmt) = ast_while((yyvsp[-5].expr), (yyvsp[-3].stmt_list));
      }
#line 5089 "src/parser.tab.c"
    break;

  case 89: /* consider_statement: CONSIDER expression NEWLINE consider_branch_list consider_else_opt END_CONSIDER NEWLINE  */
#line 1536 "src/parser.y"
                                                                                              {
        (yyval.stmt) = ast_consider((yyvsp[-5].expr), (yyvsp[-3].consider_branch_list), (yyvsp[-2].stmt_list));
      }
#line 5097 "src/parser.tab.c"
    break;

  case 90: /* consider_branch_list: CONSIDER_IF expression THEN NEWLINE consider_statement_list  */
#line 1542 "src/parser.y"
                                                                  {
        (yyval.consider_branch_list) = ast_consider_branch_list_append(ast_consider_branch_list_empty(), (yyvsp[-3].expr), (yyvsp[0].stmt_list));
      }
#line 5105 "src/parser.tab.c"
    break;

  case 91: /* consider_branch_list: consider_branch_list CONSIDER_IF expression THEN NEWLINE consider_statement_list  */
#line 1545 "src/parser.y"
                                                                                       {
        (yyval.consider_branch_list) = ast_consider_branch_list_append((yyvsp[-5].consider_branch_list), (yyvsp[-3].expr), (yyvsp[0].stmt_list));
      }
#line 5113 "src/parser.tab.c"
    break;

  case 92: /* consider_else_opt: %empty  */
#line 1551 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 5119 "src/parser.tab.c"
    break;

  case 93: /* consider_else_opt: CONSIDER_ELSE NEWLINE consider_statement_list  */
#line 1552 "src/parser.y"
                                                    { (yyval.stmt_list) = (yyvsp[0].stmt_list); }
#line 5125 "src/parser.tab.c"
    break;

  case 94: /* consider_statement_list: %empty  */
#line 1556 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 5131 "src/parser.tab.c"
    break;

  case 95: /* consider_statement_list: consider_statement_list NEWLINE  */
#line 1557 "src/parser.y"
                                      { (yyval.stmt_list) = (yyvsp[-1].stmt_list); }
#line 5137 "src/parser.tab.c"
    break;

  case 96: /* consider_statement_list: consider_statement_list consider_body_statement  */
#line 1558 "src/parser.y"
                                                      { (yyval.stmt_list) = ast_stmt_list_append((yyvsp[-1].stmt_list), (yyvsp[0].stmt)); }
#line 5143 "src/parser.tab.c"
    break;

  case 97: /* consider_body_statement: assignment NEWLINE  */
#line 1562 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5149 "src/parser.tab.c"
    break;

  case 98: /* consider_body_statement: print_statement NEWLINE  */
#line 1563 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5155 "src/parser.tab.c"
    break;

  case 99: /* consider_body_statement: call_statement NEWLINE  */
#line 1564 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5161 "src/parser.tab.c"
    break;

  case 100: /* consider_body_statement: with_lock_statement  */
#line 1565 "src/parser.y"
                          { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5167 "src/parser.tab.c"
    break;

  case 101: /* consider_body_statement: window_block  */
#line 1566 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5173 "src/parser.tab.c"
    break;

  case 102: /* consider_body_statement: for_each_statement  */
#line 1567 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5179 "src/parser.tab.c"
    break;

  case 103: /* consider_body_statement: while_statement  */
#line 1568 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5185 "src/parser.tab.c"
    break;

  case 104: /* consider_body_statement: do_loop_statement  */
#line 1569 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5191 "src/parser.tab.c"
    break;

  case 105: /* consider_body_statement: consider_statement  */
#line 1570 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5197 "src/parser.tab.c"
    break;

  case 106: /* consider_body_statement: function_statement  */
#line 1571 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5203 "src/parser.tab.c"
    break;

  case 107: /* consider_body_statement: modifier_statement  */
#line 1572 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5209 "src/parser.tab.c"
    break;

  case 108: /* consider_body_statement: program_statement  */
#line 1573 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5215 "src/parser.tab.c"
    break;

  case 109: /* consider_body_statement: library_statement  */
#line 1574 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5221 "src/parser.tab.c"
    break;

  case 110: /* consider_body_statement: use_statement NEWLINE  */
#line 1575 "src/parser.y"
                            { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5227 "src/parser.tab.c"
    break;

  case 111: /* consider_body_statement: watch_statement  */
#line 1576 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5233 "src/parser.tab.c"
    break;

  case 112: /* consider_body_statement: unwatch_statement NEWLINE  */
#line 1577 "src/parser.y"
                                { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5239 "src/parser.tab.c"
    break;

  case 113: /* consider_body_statement: wait_statement NEWLINE  */
#line 1578 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5245 "src/parser.tab.c"
    break;

  case 114: /* consider_body_statement: without_watchers_statement  */
#line 1579 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5251 "src/parser.tab.c"
    break;

  case 115: /* consider_body_statement: on_error_statement NEWLINE  */
#line 1580 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5257 "src/parser.tab.c"
    break;

  case 116: /* consider_body_statement: error_statement NEWLINE  */
#line 1581 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5263 "src/parser.tab.c"
    break;

  case 117: /* consider_body_statement: return_statement NEWLINE  */
#line 1582 "src/parser.y"
                               { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5269 "src/parser.tab.c"
    break;

  case 118: /* consider_body_statement: label_statement NEWLINE  */
#line 1583 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5275 "src/parser.tab.c"
    break;

  case 119: /* consider_body_statement: goto_statement NEWLINE  */
#line 1584 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5281 "src/parser.tab.c"
    break;

  case 120: /* consider_body_statement: gosub_statement NEWLINE  */
#line 1585 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5287 "src/parser.tab.c"
    break;

  case 121: /* consider_body_statement: break_statement NEWLINE  */
#line 1586 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5293 "src/parser.tab.c"
    break;

  case 122: /* consider_body_statement: continue_statement NEWLINE  */
#line 1587 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5299 "src/parser.tab.c"
    break;

  case 123: /* consider_body_statement: if_statement  */
#line 1588 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5305 "src/parser.tab.c"
    break;

  case 124: /* consider_body_statement: DIM  */
#line 1594 "src/parser.y"
          {
        (yyval.stmt) = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column,
                            (yylsp[0]).last_line, (yylsp[0]).last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
#line 5318 "src/parser.tab.c"
    break;

  case 125: /* function_statement: FUNCTION IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1605 "src/parser.y"
                                                                                                  {
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5327 "src/parser.tab.c"
    break;

  case 126: /* function_statement: FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1609 "src/parser.y"
                                                                                                            {
        /* Dotted name: define-and-attach sugar. ast_function splits obj.method. */
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5337 "src/parser.tab.c"
    break;

  case 127: /* function_statement: FUNCTION IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1617 "src/parser.y"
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
#line 5352 "src/parser.tab.c"
    break;

  case 128: /* function_statement: FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1627 "src/parser.y"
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
#line 5367 "src/parser.tab.c"
    break;

  case 129: /* modifier_statement: MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE  */
#line 1640 "src/parser.y"
                                                                                                   {
        (yyval.stmt) = ast_modifier((yyvsp[-7].modifier_signature).name, (yyvsp[-7].modifier_signature).params, (yyvsp[-5].text), 0, (yyvsp[-3].stmt_list));
      }
#line 5375 "src/parser.tab.c"
    break;

  case 130: /* modifier_statement: EXPORT MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE  */
#line 1643 "src/parser.y"
                                                                                                          {
        (yyval.stmt) = ast_modifier((yyvsp[-7].modifier_signature).name, (yyvsp[-7].modifier_signature).params, (yyvsp[-5].text), 1, (yyvsp[-3].stmt_list));
      }
#line 5383 "src/parser.tab.c"
    break;

  case 131: /* program_statement: PROGRAM IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END PROGRAM NEWLINE  */
#line 1649 "src/parser.y"
                                                                                                {
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_program((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5392 "src/parser.tab.c"
    break;

  case 132: /* library_statement: LIBRARY IDENT NEWLINE statement_list END LIBRARY NEWLINE  */
#line 1656 "src/parser.y"
                                                               {
        (yyval.stmt) = ast_library((yyvsp[-5].text), (yyvsp[-3].stmt_list));
      }
#line 5400 "src/parser.tab.c"
    break;

  case 133: /* use_statement: USE IDENT  */
#line 1662 "src/parser.y"
                { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5406 "src/parser.tab.c"
    break;

  case 134: /* use_statement: LOAD IDENT  */
#line 1663 "src/parser.y"
                 { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5412 "src/parser.tab.c"
    break;

  case 135: /* use_statement: USE STRING  */
#line 1664 "src/parser.y"
                 { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5418 "src/parser.tab.c"
    break;

  case 136: /* use_statement: LOAD STRING  */
#line 1665 "src/parser.y"
                  { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5424 "src/parser.tab.c"
    break;

  case 137: /* use_statement: LOAD IDENT AS IDENT  */
#line 1666 "src/parser.y"
                          { (yyval.stmt) = ast_use((yyvsp[-2].text), NULL, (yyvsp[0].text)); }
#line 5430 "src/parser.tab.c"
    break;

  case 138: /* use_statement: USE IDENT IDENT STRING  */
#line 1667 "src/parser.y"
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
#line 5451 "src/parser.tab.c"
    break;

  case 139: /* use_statement: LOAD IDENT IDENT STRING  */
#line 1683 "src/parser.y"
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
#line 5472 "src/parser.tab.c"
    break;

  case 140: /* use_statement: LOAD IDENT IDENT STRING AS IDENT  */
#line 1699 "src/parser.y"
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
#line 5495 "src/parser.tab.c"
    break;

  case 141: /* modifier_signature: modifier_name  */
#line 1720 "src/parser.y"
                    { (yyval.modifier_signature) = ast_modifier_signature((yyvsp[0].text), ast_name_list_empty()); }
#line 5501 "src/parser.tab.c"
    break;

  case 142: /* modifier_signature: modifier_name LPAREN parameter_list_opt RPAREN  */
#line 1721 "src/parser.y"
                                                     { (yyval.modifier_signature) = ast_modifier_signature((yyvsp[-3].text), (yyvsp[-1].name_list)); }
#line 5507 "src/parser.tab.c"
    break;

  case 143: /* modifier_context: IDENT  */
#line 1725 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 5513 "src/parser.tab.c"
    break;

  case 144: /* watch_statement: WATCH LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE  */
#line 1729 "src/parser.y"
                                                                                     {
        (yyval.stmt) = ast_watch(NULL, (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5521 "src/parser.tab.c"
    break;

  case 145: /* watch_statement: WATCH watch_target_list NEWLINE statement_list END WATCH NEWLINE  */
#line 1732 "src/parser.y"
                                                                       {
        (yyval.stmt) = ast_watch(NULL, (yyvsp[-5].name_list), (yyvsp[-3].stmt_list));
      }
#line 5529 "src/parser.tab.c"
    break;

  case 146: /* watch_statement: WATCH IDENT LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE  */
#line 1740 "src/parser.y"
                                                                                           {
        (yyval.stmt) = ast_watch((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5537 "src/parser.tab.c"
    break;

  case 147: /* unwatch_statement: UNWATCH expression  */
#line 1746 "src/parser.y"
                         { (yyval.stmt) = ast_unwatch((yyvsp[0].expr)); }
#line 5543 "src/parser.tab.c"
    break;

  case 148: /* wait_statement: WAIT UNTIL expression  */
#line 1753 "src/parser.y"
                            { (yyval.stmt) = ast_wait((yyvsp[0].expr), NULL); }
#line 5549 "src/parser.tab.c"
    break;

  case 149: /* wait_statement: WAIT UNTIL expression FOR expression  */
#line 1754 "src/parser.y"
                                           { (yyval.stmt) = ast_wait((yyvsp[-2].expr), (yyvsp[0].expr)); }
#line 5555 "src/parser.tab.c"
    break;

  case 150: /* watch_target_list: watch_target_path  */
#line 1758 "src/parser.y"
                        { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 5561 "src/parser.tab.c"
    break;

  case 151: /* watch_target_list: watch_target_list COMMA watch_target_path  */
#line 1759 "src/parser.y"
                                                { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 5567 "src/parser.tab.c"
    break;

  case 152: /* @2: %empty  */
#line 1779 "src/parser.y"
      { (yyval.stmt) = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column); }
#line 5574 "src/parser.tab.c"
    break;

  case 153: /* server_statement: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE @2 server_item_list END IDENT NEWLINE  */
#line 1781 "src/parser.y"
                                         {
        ctx->bad_block_word[0] = '\0';
        (yyval.stmt) = ast_server((yyvsp[-10].text), (yyvsp[-9].text), (yyvsp[-7].record_field_list), (yyvsp[-3].server_item_list), (yyvsp[-1].text));
      }
#line 5583 "src/parser.tab.c"
    break;

  case 154: /* @3: %empty  */
#line 1786 "src/parser.y"
      { (yyval.stmt) = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, (yyvsp[-4].text), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 5590 "src/parser.tab.c"
    break;

  case 155: /* server_statement: IDENT IDENT LPAREN RPAREN NEWLINE @3 server_item_list END IDENT NEWLINE  */
#line 1788 "src/parser.y"
                                         {
        ctx->bad_block_word[0] = '\0';
        (yyval.stmt) = ast_server((yyvsp[-9].text), (yyvsp[-8].text), ast_record_field_list_empty(), (yyvsp[-3].server_item_list), (yyvsp[-1].text));
      }
#line 5599 "src/parser.tab.c"
    break;

  case 156: /* shape_block: SHAPE_OPEN IDENT NEWLINE shape_body END IDENT NEWLINE  */
#line 1809 "src/parser.y"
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
#line 5615 "src/parser.tab.c"
    break;

  case 157: /* shape_body: %empty  */
#line 1823 "src/parser.y"
             { (yyval.shape_body) = ast_shape_body_empty(); }
#line 5621 "src/parser.tab.c"
    break;

  case 158: /* shape_body: shape_body NEWLINE  */
#line 1824 "src/parser.y"
                         { (yyval.shape_body) = (yyvsp[-1].shape_body); }
#line 5627 "src/parser.tab.c"
    break;

  case 159: /* shape_body: shape_body shape_field  */
#line 1825 "src/parser.y"
                             { (yyval.shape_body) = ast_shape_body_add_field((yyvsp[-1].shape_body), (yyvsp[0].shape_field)); }
#line 5633 "src/parser.tab.c"
    break;

  case 160: /* shape_body: shape_body function_statement  */
#line 1826 "src/parser.y"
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
#line 5648 "src/parser.tab.c"
    break;

  case 161: /* shape_field: dot_field_name COLON type_lock NEWLINE  */
#line 1839 "src/parser.y"
                                             {
        if (!type_lock_check_as(ctx, (yyvsp[-3].text), (yyvsp[-1].type_lock).name, (yyvsp[-1].type_lock).arg, (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                                (yylsp[-1]).last_line, (yylsp[-1]).last_column, 1)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-3].text), (yyvsp[-1].type_lock), NULL, AST_FIELD_POLICY_COPY, NULL, (yylsp[-3]).first_line, (yylsp[-3]).first_column };
      }
#line 5658 "src/parser.tab.c"
    break;

  case 162: /* shape_field: dot_field_name COLON type_lock OP_EQ expression NEWLINE  */
#line 1844 "src/parser.y"
                                                              {
        if (!type_lock_check_as(ctx, (yyvsp[-5].text), (yyvsp[-3].type_lock).name, (yyvsp[-3].type_lock).arg, (yylsp[-3]).first_line, (yylsp[-3]).first_column,
                                (yylsp[-3]).last_line, (yylsp[-3]).last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, (yyvsp[-5].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-5].text), (yyvsp[-3].type_lock), (yyvsp[-1].expr), AST_FIELD_POLICY_COPY, NULL, (yylsp[-5]).first_line, (yylsp[-5]).first_column };
      }
#line 5670 "src/parser.tab.c"
    break;

  case 163: /* shape_field: dot_field_name OP_EQ expression NEWLINE  */
#line 1851 "src/parser.y"
                                              {
        if (!shape_default_check(ctx, (yyvsp[-3].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-3].text), ast_type_lock(NULL, NULL, 0, 0), (yyvsp[-1].expr), AST_FIELD_POLICY_COPY, NULL,
                              (yylsp[-3]).first_line, (yylsp[-3]).first_column };
      }
#line 5681 "src/parser.tab.c"
    break;

  case 164: /* shape_field: dot_field_name LPAREN field_policy RPAREN COLON type_lock NEWLINE  */
#line 1857 "src/parser.y"
                                                                        {
        if (!type_lock_check_as(ctx, (yyvsp[-6].text), (yyvsp[-1].type_lock).name, (yyvsp[-1].type_lock).arg, (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                                (yylsp[-1]).last_line, (yylsp[-1]).last_column, 1)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-6].text), (yyvsp[-1].type_lock), NULL, (yyvsp[-4].field_policy).policy, (yyvsp[-4].field_policy).reset_expr, (yylsp[-6]).first_line, (yylsp[-6]).first_column };
      }
#line 5691 "src/parser.tab.c"
    break;

  case 165: /* shape_field: dot_field_name LPAREN field_policy RPAREN COLON type_lock OP_EQ expression NEWLINE  */
#line 1862 "src/parser.y"
                                                                                         {
        if (!type_lock_check_as(ctx, (yyvsp[-8].text), (yyvsp[-3].type_lock).name, (yyvsp[-3].type_lock).arg, (yylsp[-3]).first_line, (yylsp[-3]).first_column,
                                (yylsp[-3]).last_line, (yylsp[-3]).last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, (yyvsp[-8].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-8].text), (yyvsp[-3].type_lock), (yyvsp[-1].expr), (yyvsp[-6].field_policy).policy, (yyvsp[-6].field_policy).reset_expr, (yylsp[-8]).first_line, (yylsp[-8]).first_column };
      }
#line 5703 "src/parser.tab.c"
    break;

  case 166: /* shape_field: dot_field_name LPAREN field_policy RPAREN OP_EQ expression NEWLINE  */
#line 1869 "src/parser.y"
                                                                         {
        if (!shape_default_check(ctx, (yyvsp[-6].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-6].text), ast_type_lock(NULL, NULL, 0, 0), (yyvsp[-1].expr), (yyvsp[-4].field_policy).policy, (yyvsp[-4].field_policy).reset_expr,
                              (yylsp[-6]).first_line, (yylsp[-6]).first_column };
      }
#line 5714 "src/parser.tab.c"
    break;

  case 167: /* gsql_block: DATABASE_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE  */
#line 1882 "src/parser.y"
                                                                  {
        (yyval.stmt) = ast_database((yyvsp[-4].text), (yyvsp[-2].record_field_list), (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 5722 "src/parser.tab.c"
    break;

  case 168: /* gsql_block: DATABASE_OPEN IDENT LPAREN RPAREN NEWLINE  */
#line 1885 "src/parser.y"
                                                {
        (yyval.stmt) = ast_database((yyvsp[-3].text), ast_record_field_list_empty(), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 5730 "src/parser.tab.c"
    break;

  case 169: /* gsql_block: SQL_OPEN IDENT ON IDENT NEWLINE SQL_TEXT END IDENT NEWLINE  */
#line 1888 "src/parser.y"
                                                                 {
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_sql((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].text), (yylsp[-3]).first_line, (yylsp[-3]).first_column, (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5739 "src/parser.tab.c"
    break;

  case 170: /* gsql_block: SQL_OPEN IDENT ON IDENT DOT IDENT NEWLINE SQL_TEXT END IDENT NEWLINE  */
#line 1894 "src/parser.y"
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
#line 5756 "src/parser.tab.c"
    break;

  case 171: /* window_block: WINDOW_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 1909 "src/parser.y"
                                                                                                   {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-8].text), (yyvsp[-6].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), NULL, NULL, NULL, (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 5765 "src/parser.tab.c"
    break;

  case 172: /* window_block: WINDOW_OPEN IDENT LPAREN RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 1913 "src/parser.y"
                                                                                 {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-7].text), ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text), NULL, NULL, NULL,
                        (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5775 "src/parser.tab.c"
    break;

  case 173: /* window_block: WINDOW_OPEN IDENT LPAREN record_field_list RPAREN TO IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 1923 "src/parser.y"
                                                                                                                  {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-11].text), (yyvsp[-9].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text),
                        (yylsp[-12]).first_line, (yylsp[-12]).first_column);
      }
#line 5785 "src/parser.tab.c"
    break;

  case 174: /* window_item_list: %empty  */
#line 1931 "src/parser.y"
             { (yyval.window_item_list) = ast_window_item_list_empty(); }
#line 5791 "src/parser.tab.c"
    break;

  case 175: /* window_item_list: window_item_list NEWLINE  */
#line 1932 "src/parser.y"
                               { (yyval.window_item_list) = (yyvsp[-1].window_item_list); }
#line 5797 "src/parser.tab.c"
    break;

  case 176: /* window_item_list: window_item_list window_item  */
#line 1933 "src/parser.y"
                                   { (yyval.window_item_list) = ast_window_item_list_append((yyvsp[-1].window_item_list), (yyvsp[0].window_item)); }
#line 5803 "src/parser.tab.c"
    break;

  case 177: /* window_item: IDENT LPAREN RPAREN NEWLINE  */
#line 1938 "src/parser.y"
                                  {
        (yyval.window_item) = ast_window_leaf((yyvsp[-3].text), NULL, ast_record_field_list_empty(),
                             (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 5812 "src/parser.tab.c"
    break;

  case 178: /* window_item: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE  */
#line 1943 "src/parser.y"
                                                          {
        (yyval.window_item) = ast_window_leaf((yyvsp[-5].text), (yyvsp[-4].text), (yyvsp[-2].record_field_list), (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 5820 "src/parser.tab.c"
    break;

  case 179: /* window_item: IDENT IDENT LPAREN RPAREN NEWLINE  */
#line 1947 "src/parser.y"
                                        {
        (yyval.window_item) = ast_window_leaf((yyvsp[-4].text), (yyvsp[-3].text), ast_record_field_list_empty(),
                             (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 5829 "src/parser.tab.c"
    break;

  case 180: /* window_item: IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 1952 "src/parser.y"
                                                       {
        (yyval.window_item) = ast_window_container((yyvsp[-5].text), NULL, ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                  (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 5838 "src/parser.tab.c"
    break;

  case 181: /* window_item: IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 1957 "src/parser.y"
                                                                                       {
        (yyval.window_item) = ast_window_container((yyvsp[-8].text), NULL, (yyvsp[-6].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5846 "src/parser.tab.c"
    break;

  case 182: /* window_item: IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 1971 "src/parser.y"
                                                             {
        (yyval.window_item) = ast_window_named_form((yyvsp[-6].text), (yyvsp[-5].text), NULL, NULL, NULL, (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 5855 "src/parser.tab.c"
    break;

  case 183: /* window_item: IDENT IDENT STRING NEWLINE window_item_list END IDENT NEWLINE  */
#line 1986 "src/parser.y"
                                                                    {
        (yyval.window_item) = ast_window_named_container((yyvsp[-7].text), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                        (yylsp[-7]).first_line, (yylsp[-7]).first_column);
      }
#line 5864 "src/parser.tab.c"
    break;

  case 184: /* window_item: IDENT STRING NEWLINE window_item_list END IDENT NEWLINE  */
#line 1991 "src/parser.y"
                                                              {
        (yyval.window_item) = ast_window_container((yyvsp[-6].text), (yyvsp[-5].text), ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                  (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 5873 "src/parser.tab.c"
    break;

  case 185: /* window_item: IDENT TO IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 2002 "src/parser.y"
                                                                      {
        (yyval.window_item) = ast_window_form((yyvsp[-8].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                             (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5882 "src/parser.tab.c"
    break;

  case 186: /* window_item: IDENT IDENT TO IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 2017 "src/parser.y"
                                                                            {
        (yyval.window_item) = ast_window_named_form((yyvsp[-9].text), (yyvsp[-8].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 5891 "src/parser.tab.c"
    break;

  case 187: /* window_item: ON IDENT DOT IDENT NEWLINE statement_list END ON NEWLINE  */
#line 2022 "src/parser.y"
                                                               {
        (yyval.window_item) = ast_window_handler((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].stmt_list), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5899 "src/parser.tab.c"
    break;

  case 188: /* server_item_list: %empty  */
#line 2028 "src/parser.y"
             { (yyval.server_item_list) = ast_server_item_list_empty(); }
#line 5905 "src/parser.tab.c"
    break;

  case 189: /* server_item_list: server_item_list NEWLINE  */
#line 2029 "src/parser.y"
                               { (yyval.server_item_list) = (yyvsp[-1].server_item_list); }
#line 5911 "src/parser.tab.c"
    break;

  case 190: /* server_item_list: server_item_list server_item  */
#line 2030 "src/parser.y"
                                   { (yyval.server_item_list) = ast_server_item_list_append((yyvsp[-1].server_item_list), (yyvsp[0].server_item)); }
#line 5917 "src/parser.tab.c"
    break;

  case 191: /* server_item: IDENT server_string_list NEWLINE  */
#line 2034 "src/parser.y"
                                       {
        (yyval.server_item) = ast_server_directive((yyvsp[-2].text), (yyvsp[-1].name_list), (yylsp[-2]).first_line, (yylsp[-2]).first_column);
      }
#line 5925 "src/parser.tab.c"
    break;

  case 192: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN NEWLINE statement_list END IDENT NEWLINE  */
#line 2037 "src/parser.y"
                                                                                             {
        (yyval.server_item) = ast_server_handler((yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list), (yyvsp[-1].text), (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 5933 "src/parser.tab.c"
    break;

  case 193: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END IDENT NEWLINE  */
#line 2044 "src/parser.y"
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
#line 5948 "src/parser.tab.c"
    break;

  case 194: /* server_item: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE server_item_list END IDENT NEWLINE  */
#line 2054 "src/parser.y"
                                                                                             {
        (yyval.server_item) = ast_server_site((yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-6].record_field_list), (yyvsp[-3].server_item_list), (yyvsp[-1].text), (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 5956 "src/parser.tab.c"
    break;

  case 195: /* server_item: IDENT IDENT LPAREN RPAREN NEWLINE server_item_list END IDENT NEWLINE  */
#line 2057 "src/parser.y"
                                                                           {
        (yyval.server_item) = ast_server_site((yyvsp[-8].text), (yyvsp[-7].text), ast_record_field_list_empty(), (yyvsp[-3].server_item_list), (yyvsp[-1].text), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5964 "src/parser.tab.c"
    break;

  case 196: /* server_item: ON IDENT NEWLINE statement_list END ON NEWLINE  */
#line 2060 "src/parser.y"
                                                     {
        (yyval.server_item) = ast_server_hook((yyvsp[-5].text), (yyvsp[-3].stmt_list), (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 5972 "src/parser.tab.c"
    break;

  case 197: /* server_string_list: STRING  */
#line 2066 "src/parser.y"
             { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 5978 "src/parser.tab.c"
    break;

  case 198: /* server_string_list: server_string_list COMMA STRING  */
#line 2067 "src/parser.y"
                                      { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 5984 "src/parser.tab.c"
    break;

  case 199: /* watch_target_path: variable_name  */
#line 2071 "src/parser.y"
                    { (yyval.text) = (yyvsp[0].text); }
#line 5990 "src/parser.tab.c"
    break;

  case 200: /* watch_target_path: watch_target_path DOT IDENT  */
#line 2072 "src/parser.y"
                                  { (yyval.text) = join_watch_path((yyvsp[-2].text), (yyvsp[0].text)); }
#line 5996 "src/parser.tab.c"
    break;

  case 201: /* without_watchers_statement: WITHOUT WATCHERS NEWLINE statement_list END WITHOUT NEWLINE  */
#line 2076 "src/parser.y"
                                                                  {
        (yyval.stmt) = ast_without_watchers((yyvsp[-3].stmt_list));
      }
#line 6004 "src/parser.tab.c"
    break;

  case 202: /* on_error_statement: ON ERROR_VALUE GOTO IDENT  */
#line 2082 "src/parser.y"
                                { (yyval.stmt) = ast_on_error_goto((yyvsp[0].text)); }
#line 6010 "src/parser.tab.c"
    break;

  case 203: /* on_error_statement: ON ERROR_VALUE GOTO NEXT  */
#line 2083 "src/parser.y"
                               { (yyval.stmt) = ast_on_error_goto_next(); }
#line 6016 "src/parser.tab.c"
    break;

  case 204: /* on_error_statement: ON ERROR_VALUE STOP  */
#line 2084 "src/parser.y"
                          { (yyval.stmt) = ast_on_error_stop(); }
#line 6022 "src/parser.tab.c"
    break;

  case 205: /* on_error_statement: ON IDENT GOTO NEXT  */
#line 2085 "src/parser.y"
                         {
        if (!warn_channel_ok(ctx, (yyvsp[-2].text), (yylsp[-2]).first_line, (yylsp[-2]).first_column)) { GB_REFUSE; }
        free((yyvsp[-2].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_NEXT);
      }
#line 6032 "src/parser.tab.c"
    break;

  case 206: /* on_error_statement: ON IDENT GOTO IDENT  */
#line 2090 "src/parser.y"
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
#line 6052 "src/parser.tab.c"
    break;

  case 207: /* on_error_statement: ON IDENT STOP  */
#line 2105 "src/parser.y"
                    {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_STOP);
      }
#line 6062 "src/parser.tab.c"
    break;

  case 208: /* on_error_statement: ON IDENT PRINT  */
#line 2110 "src/parser.y"
                     {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_PRINT);
      }
#line 6072 "src/parser.tab.c"
    break;

  case 209: /* on_error_statement: ON IDENT IDENT  */
#line 2115 "src/parser.y"
                     {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        int mode = warn_mode_word(ctx, (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column);
        if (mode < 0) { free((yyvsp[-1].text)); free((yyvsp[0].text)); (yyvsp[-1].text) = NULL; (yyvsp[0].text) = NULL; GB_REFUSE; }
        free((yyvsp[-1].text)); free((yyvsp[0].text));
        (yyval.stmt) = ast_on_warning(mode);
      }
#line 6084 "src/parser.tab.c"
    break;

  case 210: /* error_statement: ERROR_VALUE expression  */
#line 2125 "src/parser.y"
                             { (yyval.stmt) = ast_error((yyvsp[0].expr)); }
#line 6090 "src/parser.tab.c"
    break;

  case 211: /* return_statement: RETURN  */
#line 2129 "src/parser.y"
             { (yyval.stmt) = ast_return(NULL); }
#line 6096 "src/parser.tab.c"
    break;

  case 212: /* return_statement: RETURN expression  */
#line 2130 "src/parser.y"
                        { (yyval.stmt) = ast_return((yyvsp[0].expr)); }
#line 6102 "src/parser.tab.c"
    break;

  case 213: /* label_statement: variable_name COLON  */
#line 2134 "src/parser.y"
                          { (yyval.stmt) = ast_label((yyvsp[-1].text)); }
#line 6108 "src/parser.tab.c"
    break;

  case 214: /* goto_statement: GOTO variable_name  */
#line 2141 "src/parser.y"
                         { (yyval.stmt) = ast_goto((yyvsp[0].text)); }
#line 6114 "src/parser.tab.c"
    break;

  case 215: /* gosub_statement: GOSUB variable_name  */
#line 2145 "src/parser.y"
                          { (yyval.stmt) = ast_gosub((yyvsp[0].text)); }
#line 6120 "src/parser.tab.c"
    break;

  case 216: /* break_statement: BREAK  */
#line 2154 "src/parser.y"
            { (yyval.stmt) = ast_break(NULL); }
#line 6126 "src/parser.tab.c"
    break;

  case 217: /* break_statement: BREAK IDENT  */
#line 2155 "src/parser.y"
                  { (yyval.stmt) = ast_break((yyvsp[0].text)); }
#line 6132 "src/parser.tab.c"
    break;

  case 218: /* continue_statement: CONTINUE  */
#line 2159 "src/parser.y"
               { (yyval.stmt) = ast_continue(NULL); }
#line 6138 "src/parser.tab.c"
    break;

  case 219: /* continue_statement: CONTINUE IDENT  */
#line 2160 "src/parser.y"
                     { (yyval.stmt) = ast_continue((yyvsp[0].text)); }
#line 6144 "src/parser.tab.c"
    break;

  case 220: /* if_statement: IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2164 "src/parser.y"
                                                              {
        (yyval.stmt) = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        (yyval.stmt)->as.if_stmt.else_body = (yyvsp[0].stmt_list);
      }
#line 6153 "src/parser.tab.c"
    break;

  case 221: /* if_statement: IF expression THEN inline_statement NEWLINE if_inline_tail  */
#line 2168 "src/parser.y"
                                                                 {
        (yyval.stmt) = ast_if((yyvsp[-4].expr), ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-2].stmt)));
        (yyval.stmt)->as.if_stmt.else_body = (yyvsp[0].stmt_list);
      }
#line 6162 "src/parser.tab.c"
    break;

  case 222: /* if_block_tail: END IF NEWLINE  */
#line 2175 "src/parser.y"
                     {
        (yyval.stmt_list) = ast_stmt_list_empty();
      }
#line 6170 "src/parser.tab.c"
    break;

  case 223: /* if_block_tail: ELSE inline_statement NEWLINE  */
#line 2178 "src/parser.y"
                                    {
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-1].stmt));
      }
#line 6178 "src/parser.tab.c"
    break;

  case 224: /* if_block_tail: ELSE NEWLINE statement_list END IF NEWLINE  */
#line 2181 "src/parser.y"
                                                 {
        (yyval.stmt_list) = (yyvsp[-3].stmt_list);
      }
#line 6186 "src/parser.tab.c"
    break;

  case 225: /* if_block_tail: ELSE IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2190 "src/parser.y"
                                                                   {
        AstStmt *inner = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6198 "src/parser.tab.c"
    break;

  case 226: /* if_inline_tail: %empty  */
#line 2200 "src/parser.y"
                                   {
        (yyval.stmt_list) = ast_stmt_list_empty();
      }
#line 6206 "src/parser.tab.c"
    break;

  case 227: /* if_inline_tail: ELSE inline_statement NEWLINE  */
#line 2203 "src/parser.y"
                                    {
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-1].stmt));
      }
#line 6214 "src/parser.tab.c"
    break;

  case 228: /* if_inline_tail: ELSE NEWLINE statement_list END IF NEWLINE  */
#line 2206 "src/parser.y"
                                                 {
        (yyval.stmt_list) = (yyvsp[-3].stmt_list);
      }
#line 6222 "src/parser.tab.c"
    break;

  case 229: /* if_inline_tail: ELSE IF expression THEN inline_statement NEWLINE if_inline_tail  */
#line 2212 "src/parser.y"
                                                                      {
        AstStmt *inner = ast_if((yyvsp[-4].expr), ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-2].stmt)));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6234 "src/parser.tab.c"
    break;

  case 230: /* if_inline_tail: ELSE IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2219 "src/parser.y"
                                                                   {
        AstStmt *inner = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6246 "src/parser.tab.c"
    break;

  case 231: /* inline_statement: assignment  */
#line 2229 "src/parser.y"
                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6252 "src/parser.tab.c"
    break;

  case 232: /* inline_statement: print_statement  */
#line 2230 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6258 "src/parser.tab.c"
    break;

  case 233: /* inline_statement: call_statement  */
#line 2231 "src/parser.y"
                     { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6264 "src/parser.tab.c"
    break;

  case 234: /* inline_statement: use_statement  */
#line 2232 "src/parser.y"
                    { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6270 "src/parser.tab.c"
    break;

  case 235: /* inline_statement: on_error_statement  */
#line 2233 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6276 "src/parser.tab.c"
    break;

  case 236: /* inline_statement: error_statement  */
#line 2234 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6282 "src/parser.tab.c"
    break;

  case 237: /* inline_statement: return_statement  */
#line 2235 "src/parser.y"
                       { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6288 "src/parser.tab.c"
    break;

  case 238: /* inline_statement: goto_statement  */
#line 2236 "src/parser.y"
                     { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6294 "src/parser.tab.c"
    break;

  case 239: /* inline_statement: gosub_statement  */
#line 2237 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6300 "src/parser.tab.c"
    break;

  case 240: /* inline_statement: break_statement  */
#line 2238 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6306 "src/parser.tab.c"
    break;

  case 241: /* inline_statement: continue_statement  */
#line 2239 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6312 "src/parser.tab.c"
    break;

  case 242: /* expression: conditional_expression  */
#line 2247 "src/parser.y"
                             { (yyval.expr) = (yyvsp[0].expr); }
#line 6318 "src/parser.tab.c"
    break;

  case 243: /* expression: TRY expression  */
#line 2248 "src/parser.y"
                     { (yyval.expr) = expr_at(ast_unary(copy_const("try"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6324 "src/parser.tab.c"
    break;

  case 244: /* conditional_expression: or_expression  */
#line 2252 "src/parser.y"
                    { (yyval.expr) = (yyvsp[0].expr); }
#line 6330 "src/parser.tab.c"
    break;

  case 245: /* conditional_expression: or_expression IF or_expression ELSE conditional_expression  */
#line 2253 "src/parser.y"
                                                                 {
        (yyval.expr) = expr_at(ast_conditional((yyvsp[-2].expr), (yyvsp[-4].expr), (yyvsp[0].expr)), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 6338 "src/parser.tab.c"
    break;

  case 246: /* or_expression: and_expression  */
#line 2259 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6344 "src/parser.tab.c"
    break;

  case 247: /* or_expression: or_expression OR and_expression  */
#line 2260 "src/parser.y"
                                      { (yyval.expr) = expr_at(ast_binary(copy_const("or"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6350 "src/parser.tab.c"
    break;

  case 248: /* and_expression: not_expression  */
#line 2264 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6356 "src/parser.tab.c"
    break;

  case 249: /* and_expression: and_expression AND not_expression  */
#line 2265 "src/parser.y"
                                        { (yyval.expr) = expr_at(ast_binary(copy_const("and"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6362 "src/parser.tab.c"
    break;

  case 250: /* not_expression: comparison_expression  */
#line 2287 "src/parser.y"
                            { (yyval.expr) = (yyvsp[0].expr); }
#line 6368 "src/parser.tab.c"
    break;

  case 251: /* not_expression: NOT not_expression  */
#line 2288 "src/parser.y"
                         { (yyval.expr) = expr_at(ast_unary(copy_const("not"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6374 "src/parser.tab.c"
    break;

  case 252: /* comparison_expression: set_expression  */
#line 2292 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6380 "src/parser.tab.c"
    break;

  case 253: /* comparison_expression: set_expression comparison_operator set_expression  */
#line 2293 "src/parser.y"
                                                        { (yyval.expr) = expr_at(ast_binary((yyvsp[-1].text), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6386 "src/parser.tab.c"
    break;

  case 254: /* comparison_expression: set_expression comparison_lens comparison_operator set_expression  */
#line 2294 "src/parser.y"
                                                                        {
        (yyval.expr) = expr_at(ast_binary((yyvsp[-1].text), (yyvsp[-2].modifier), (yyvsp[-3].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column);
      }
#line 6394 "src/parser.tab.c"
    break;

  case 255: /* set_expression: additive_expression  */
#line 2300 "src/parser.y"
                          { (yyval.expr) = (yyvsp[0].expr); }
#line 6400 "src/parser.tab.c"
    break;

  case 256: /* set_expression: set_expression EXCLUDING additive_expression  */
#line 2301 "src/parser.y"
                                                   { (yyval.expr) = expr_at(ast_binary(copy_const("excluding"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6406 "src/parser.tab.c"
    break;

  case 257: /* set_expression: set_expression INTERSECTING additive_expression  */
#line 2302 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_binary(copy_const("intersecting"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6412 "src/parser.tab.c"
    break;

  case 258: /* additive_expression: multiplicative_expression  */
#line 2306 "src/parser.y"
                                { (yyval.expr) = (yyvsp[0].expr); }
#line 6418 "src/parser.tab.c"
    break;

  case 259: /* additive_expression: additive_expression PLUS multiplicative_expression  */
#line 2307 "src/parser.y"
                                                         { (yyval.expr) = expr_at(ast_binary(copy_const("+"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6424 "src/parser.tab.c"
    break;

  case 260: /* additive_expression: additive_expression MINUS multiplicative_expression  */
#line 2308 "src/parser.y"
                                                          { (yyval.expr) = expr_at(ast_binary(copy_const("-"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6430 "src/parser.tab.c"
    break;

  case 261: /* multiplicative_expression: unary_expression  */
#line 2312 "src/parser.y"
                       { (yyval.expr) = (yyvsp[0].expr); }
#line 6436 "src/parser.tab.c"
    break;

  case 262: /* multiplicative_expression: multiplicative_expression STAR unary_expression  */
#line 2313 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_binary(copy_const("*"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6442 "src/parser.tab.c"
    break;

  case 263: /* multiplicative_expression: multiplicative_expression SLASH unary_expression  */
#line 2314 "src/parser.y"
                                                       { (yyval.expr) = expr_at(ast_binary(copy_const("/"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6448 "src/parser.tab.c"
    break;

  case 264: /* unary_expression: postfix_expression  */
#line 2318 "src/parser.y"
                         { (yyval.expr) = (yyvsp[0].expr); }
#line 6454 "src/parser.tab.c"
    break;

  case 265: /* unary_expression: MINUS unary_expression  */
#line 2319 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_unary(copy_const("-"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6460 "src/parser.tab.c"
    break;

  case 266: /* unary_expression: MODIFIER_PREFIX unary_expression  */
#line 2326 "src/parser.y"
                                       {
        (yyval.expr) = expr_at(ast_modifier_apply(parse_modifier_use((yyvsp[-1].text)), (yyvsp[0].expr)),
                     (yylsp[-1]).first_line, (yylsp[-1]).first_column);
      }
#line 6469 "src/parser.tab.c"
    break;

  case 267: /* unary_expression: NEW postfix_expression  */
#line 2330 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_new((yyvsp[0].expr), NULL), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6475 "src/parser.tab.c"
    break;

  case 268: /* unary_expression: NEW postfix_expression WITH record_literal  */
#line 2331 "src/parser.y"
                                                 { (yyval.expr) = expr_at(ast_new((yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-3]).first_line, (yylsp[-3]).first_column); }
#line 6481 "src/parser.tab.c"
    break;

  case 269: /* unary_expression: SPAWN IDENT LPAREN argument_list_opt RPAREN  */
#line 2332 "src/parser.y"
                                                  { (yyval.expr) = expr_at(ast_spawn((yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 6487 "src/parser.tab.c"
    break;

  case 270: /* postfix_expression: primary  */
#line 2336 "src/parser.y"
              { (yyval.expr) = (yyvsp[0].expr); }
#line 6493 "src/parser.tab.c"
    break;

  case 271: /* postfix_expression: postfix_expression LBRACKET expression RBRACKET  */
#line 2337 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_index((yyvsp[-3].expr), (yyvsp[-1].expr)), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6499 "src/parser.tab.c"
    break;

  case 272: /* postfix_expression: postfix_expression LBRACKET expression COMMA argument_list RBRACKET  */
#line 2341 "src/parser.y"
                                                                          {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[-3].expr));
        for (size_t i = 0; i < (yyvsp[-1].expr_list).count; i++) {
            items = ast_expr_list_append(items, (yyvsp[-1].expr_list).items[i]);
        }
        free((yyvsp[-1].expr_list).items);
        (yyval.expr) = expr_at(ast_index_list((yyvsp[-5].expr), items), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6512 "src/parser.tab.c"
    break;

  case 273: /* postfix_expression: postfix_expression DOT dot_field_name  */
#line 2349 "src/parser.y"
                                            { (yyval.expr) = expr_at(ast_field((yyvsp[-2].expr), (yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6518 "src/parser.tab.c"
    break;

  case 274: /* postfix_expression: postfix_expression PATH_LBRACE projection_names RBRACE  */
#line 2354 "src/parser.y"
                                                             {
        (yyval.expr) = expr_at(ast_project((yyvsp[-3].expr), (yyvsp[-1].name_list)), (yylsp[-2]).first_line, (yylsp[-2]).first_column);
      }
#line 6526 "src/parser.tab.c"
    break;

  case 275: /* postfix_expression: postfix_expression DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 2357 "src/parser.y"
                                                                   {
        /* Method call on an expression receiver where the method name is a bare
         * IDENT (the receiver ends in ) or ], e.g. make().show(), a[0].show()). */
        (yyval.expr) = expr_at(ast_method_call((yyvsp[-5].expr), (yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6536 "src/parser.tab.c"
    break;

  case 276: /* postfix_expression: postfix_expression DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2362 "src/parser.y"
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
#line 6552 "src/parser.tab.c"
    break;

  case 277: /* comparison_operator: OP_EQ  */
#line 2376 "src/parser.y"
            { (yyval.text) = copy_const("="); }
#line 6558 "src/parser.tab.c"
    break;

  case 278: /* comparison_operator: OP_NE  */
#line 2377 "src/parser.y"
            { (yyval.text) = copy_const("!="); }
#line 6564 "src/parser.tab.c"
    break;

  case 279: /* comparison_operator: OP_GT  */
#line 2378 "src/parser.y"
            { (yyval.text) = copy_const(">"); }
#line 6570 "src/parser.tab.c"
    break;

  case 280: /* comparison_operator: OP_LT  */
#line 2379 "src/parser.y"
            { (yyval.text) = copy_const("<"); }
#line 6576 "src/parser.tab.c"
    break;

  case 281: /* comparison_operator: OP_GE  */
#line 2380 "src/parser.y"
            { (yyval.text) = copy_const(">="); }
#line 6582 "src/parser.tab.c"
    break;

  case 282: /* comparison_operator: OP_LE  */
#line 2381 "src/parser.y"
            { (yyval.text) = copy_const("<="); }
#line 6588 "src/parser.tab.c"
    break;

  case 283: /* comparison_operator: OP_NGT  */
#line 2382 "src/parser.y"
             { (yyval.text) = copy_const("!>"); }
#line 6594 "src/parser.tab.c"
    break;

  case 284: /* comparison_operator: OP_NLT  */
#line 2383 "src/parser.y"
             { (yyval.text) = copy_const("!<"); }
#line 6600 "src/parser.tab.c"
    break;

  case 285: /* comparison_operator: OP_NGE  */
#line 2384 "src/parser.y"
             { (yyval.text) = copy_const("!>="); }
#line 6606 "src/parser.tab.c"
    break;

  case 286: /* comparison_operator: OP_NLE  */
#line 2385 "src/parser.y"
             { (yyval.text) = copy_const("!<="); }
#line 6612 "src/parser.tab.c"
    break;

  case 287: /* primary: MODIFIER_VALUE  */
#line 2389 "src/parser.y"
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
#line 6635 "src/parser.tab.c"
    break;

  case 288: /* primary: DOT dot_field_name  */
#line 2410 "src/parser.y"
                         { (yyval.expr) = expr_at(ast_column((yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6641 "src/parser.tab.c"
    break;

  case 289: /* primary: NUMBER  */
#line 2411 "src/parser.y"
             { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6647 "src/parser.tab.c"
    break;

  case 290: /* primary: WATCHERS LPAREN RPAREN  */
#line 2412 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_call(copy_const("watchers"), ast_expr_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6653 "src/parser.tab.c"
    break;

  case 291: /* primary: duration_terms  */
#line 2413 "src/parser.y"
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
#line 6682 "src/parser.tab.c"
    break;

  case 292: /* primary: STRING  */
#line 2437 "src/parser.y"
             { (yyval.expr) = expr_at(ast_string((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6688 "src/parser.tab.c"
    break;

  case 293: /* primary: variable_name ident_suffix  */
#line 2438 "src/parser.y"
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
#line 6710 "src/parser.tab.c"
    break;

  case 294: /* primary: QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2455 "src/parser.y"
                                                      {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident((yyvsp[-3].text), &library, &name);
        (yyval.expr) = expr_at(ast_qualified_call(library, name, (yyvsp[-1].expr_list)), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 6721 "src/parser.tab.c"
    break;

  case 295: /* primary: ERROR_VALUE  */
#line 2461 "src/parser.y"
                  { (yyval.expr) = expr_at(ast_ident(copy_const("error")), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6727 "src/parser.tab.c"
    break;

  case 296: /* primary: TRUE  */
#line 2462 "src/parser.y"
           { (yyval.expr) = expr_at(ast_bool(1), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6733 "src/parser.tab.c"
    break;

  case 297: /* primary: FALSE  */
#line 2463 "src/parser.y"
            { (yyval.expr) = expr_at(ast_bool(0), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6739 "src/parser.tab.c"
    break;

  case 298: /* primary: NOTHING  */
#line 2464 "src/parser.y"
              { (yyval.expr) = expr_at(ast_null(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6745 "src/parser.tab.c"
    break;

  case 299: /* primary: UNKNOWN_VALUE  */
#line 2465 "src/parser.y"
                    { (yyval.expr) = expr_at(ast_unknown(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6751 "src/parser.tab.c"
    break;

  case 300: /* primary: LPAREN expression RPAREN  */
#line 2466 "src/parser.y"
                               { (yyval.expr) = (yyvsp[-1].expr); (yyval.expr)->parenthesized = 1; }
#line 6757 "src/parser.tab.c"
    break;

  case 301: /* primary: LBRACKET optional_newlines RBRACKET  */
#line 2467 "src/parser.y"
                                          { (yyval.expr) = expr_at(ast_array(ast_expr_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6763 "src/parser.tab.c"
    break;

  case 302: /* primary: LBRACKET optional_newlines array_argument_list optional_newlines RBRACKET  */
#line 2468 "src/parser.y"
                                                                                { (yyval.expr) = expr_at(ast_array((yyvsp[-2].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 6769 "src/parser.tab.c"
    break;

  case 303: /* primary: record_literal  */
#line 2469 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6775 "src/parser.tab.c"
    break;

  case 304: /* record_literal: LBRACE optional_newlines RBRACE  */
#line 2473 "src/parser.y"
                                      { (yyval.expr) = expr_at(ast_record(ast_record_field_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6781 "src/parser.tab.c"
    break;

  case 305: /* record_literal: LBRACE optional_newlines record_field_list optional_newlines RBRACE  */
#line 2474 "src/parser.y"
                                                                          { (yyval.expr) = expr_at(ast_record((yyvsp[-2].record_field_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 6787 "src/parser.tab.c"
    break;

  case 306: /* ident_suffix: %empty  */
#line 2478 "src/parser.y"
                          {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_NONE;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = ast_expr_list_empty();
      }
#line 6797 "src/parser.tab.c"
    break;

  case 307: /* ident_suffix: LPAREN argument_list_opt RPAREN  */
#line 2483 "src/parser.y"
                                      {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_CALL;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 6807 "src/parser.tab.c"
    break;

  case 308: /* ident_suffix: DOT dot_field_name ident_dot_suffix  */
#line 2488 "src/parser.y"
                                          {
        /* dot_field_name, not IDENT: a keyword is a legal FIELD name after a
         * dot, because nothing but a name can appear there. */
        (yyval.ident_suffix) = (yyvsp[0].ident_suffix);
        (yyval.ident_suffix).name = (yyvsp[-1].text);
      }
#line 6818 "src/parser.tab.c"
    break;

  case 309: /* ident_suffix: DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2494 "src/parser.y"
                                                          {
        /* var.field.method(args): the lexer folds the trailing `field.method(` into
         * one QUALIFIED_IDENT, so after `var DOT` we see it directly. This is the
         * first-dot case that the postfix `DOT QUALIFIED_IDENT` rule cannot reach
         * (the variable_name/ident_suffix path claims the first dot). */
        (yyval.ident_suffix).kind = IDENT_SUFFIX_METHOD;
        (yyval.ident_suffix).name = (yyvsp[-3].text);
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 6832 "src/parser.tab.c"
    break;

  case 310: /* ident_dot_suffix: %empty  */
#line 2506 "src/parser.y"
             {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_FIELD;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = ast_expr_list_empty();
      }
#line 6842 "src/parser.tab.c"
    break;

  case 311: /* ident_dot_suffix: LPAREN argument_list_opt RPAREN  */
#line 2511 "src/parser.y"
                                      {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_QUALIFIED_CALL;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 6852 "src/parser.tab.c"
    break;

  case 312: /* duration_terms: NUMBER IDENT  */
#line 2519 "src/parser.y"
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
#line 6868 "src/parser.tab.c"
    break;

  case 313: /* duration_terms: duration_terms NUMBER IDENT  */
#line 2530 "src/parser.y"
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
#line 6883 "src/parser.tab.c"
    break;

  case 314: /* argument_list_opt: %empty  */
#line 2543 "src/parser.y"
             { (yyval.expr_list) = ast_expr_list_empty(); }
#line 6889 "src/parser.tab.c"
    break;

  case 315: /* argument_list_opt: argument_list  */
#line 2544 "src/parser.y"
                    { (yyval.expr_list) = (yyvsp[0].expr_list); }
#line 6895 "src/parser.tab.c"
    break;

  case 316: /* argument_list: expression  */
#line 2548 "src/parser.y"
                 { (yyval.expr_list) = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[0].expr)); }
#line 6901 "src/parser.tab.c"
    break;

  case 317: /* argument_list: argument_list COMMA expression  */
#line 2549 "src/parser.y"
                                     { (yyval.expr_list) = ast_expr_list_append((yyvsp[-2].expr_list), (yyvsp[0].expr)); }
#line 6907 "src/parser.tab.c"
    break;

  case 318: /* array_argument_list: expression  */
#line 2553 "src/parser.y"
                 { (yyval.expr_list) = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[0].expr)); }
#line 6913 "src/parser.tab.c"
    break;

  case 319: /* array_argument_list: array_argument_list COMMA optional_newlines expression  */
#line 2554 "src/parser.y"
                                                             { (yyval.expr_list) = ast_expr_list_append((yyvsp[-3].expr_list), (yyvsp[0].expr)); }
#line 6919 "src/parser.tab.c"
    break;

  case 320: /* parameter_list_opt: %empty  */
#line 2558 "src/parser.y"
             { (yyval.name_list) = ast_name_list_empty(); }
#line 6925 "src/parser.tab.c"
    break;

  case 321: /* parameter_list_opt: parameter_list  */
#line 2559 "src/parser.y"
                     { (yyval.name_list) = (yyvsp[0].name_list); }
#line 6931 "src/parser.tab.c"
    break;

  case 322: /* parameter_default: NUMBER  */
#line 2573 "src/parser.y"
             { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6937 "src/parser.tab.c"
    break;

  case 323: /* parameter_default: MINUS NUMBER  */
#line 2577 "src/parser.y"
                   { (yyval.expr) = expr_at(ast_number(-(yyvsp[0].numlit).value,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : -(yyvsp[0].numlit).exact,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : (yyvsp[0].numlit).is_exact,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : (yyvsp[0].numlit).scale),
                                  (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6947 "src/parser.tab.c"
    break;

  case 324: /* parameter_default: PLUS NUMBER  */
#line 2582 "src/parser.y"
                  { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6953 "src/parser.tab.c"
    break;

  case 325: /* parameter_default: STRING  */
#line 2583 "src/parser.y"
             { (yyval.expr) = expr_at(ast_string((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6959 "src/parser.tab.c"
    break;

  case 326: /* parameter_default: TRUE  */
#line 2584 "src/parser.y"
           { (yyval.expr) = expr_at(ast_bool(1), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6965 "src/parser.tab.c"
    break;

  case 327: /* parameter_default: FALSE  */
#line 2585 "src/parser.y"
            { (yyval.expr) = expr_at(ast_bool(0), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6971 "src/parser.tab.c"
    break;

  case 328: /* parameter_default: NOTHING  */
#line 2586 "src/parser.y"
              { (yyval.expr) = expr_at(ast_null(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6977 "src/parser.tab.c"
    break;

  case 329: /* parameter_default: UNKNOWN_VALUE  */
#line 2587 "src/parser.y"
                    { (yyval.expr) = expr_at(ast_unknown(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6983 "src/parser.tab.c"
    break;

  case 330: /* parameter_list: IDENT  */
#line 2591 "src/parser.y"
            { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 6989 "src/parser.tab.c"
    break;

  case 331: /* parameter_list: IDENT OP_EQ parameter_default  */
#line 2592 "src/parser.y"
                                    {
        (yyval.name_list) = ast_name_list_append_default(ast_name_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr));
      }
#line 6997 "src/parser.tab.c"
    break;

  case 332: /* parameter_list: parameter_list COMMA IDENT  */
#line 2595 "src/parser.y"
                                 { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 7003 "src/parser.tab.c"
    break;

  case 333: /* parameter_list: IDENT COLON type_lock  */
#line 2599 "src/parser.y"
                            {
        if (!type_lock_check(ctx, (yyvsp[-2].text), (yyvsp[0].type_lock).name, (yyvsp[0].type_lock).arg, (yylsp[0]).first_line, (yylsp[0]).first_column,
                             (yylsp[0]).last_line, (yylsp[0]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append(ast_name_list_empty(), (yyvsp[-2].text)), (yyvsp[0].type_lock));
      }
#line 7015 "src/parser.tab.c"
    break;

  case 334: /* parameter_list: IDENT COLON type_lock OP_EQ parameter_default  */
#line 2606 "src/parser.y"
                                                    {
        if (!type_lock_check(ctx, (yyvsp[-4].text), (yyvsp[-2].type_lock).name, (yyvsp[-2].type_lock).arg, (yylsp[-2]).first_line, (yylsp[-2]).first_column,
                             (yylsp[-2]).last_line, (yylsp[-2]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append_default(ast_name_list_empty(), (yyvsp[-4].text), (yyvsp[0].expr)), (yyvsp[-2].type_lock));
      }
#line 7027 "src/parser.tab.c"
    break;

  case 335: /* parameter_list: parameter_list COMMA IDENT COLON type_lock  */
#line 2613 "src/parser.y"
                                                 {
        if (!type_lock_check(ctx, (yyvsp[-2].text), (yyvsp[0].type_lock).name, (yyvsp[0].type_lock).arg, (yylsp[0]).first_line, (yylsp[0]).first_column,
                             (yylsp[0]).last_line, (yylsp[0]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append((yyvsp[-4].name_list), (yyvsp[-2].text)), (yyvsp[0].type_lock));
      }
#line 7039 "src/parser.tab.c"
    break;

  case 336: /* parameter_list: parameter_list COMMA IDENT COLON type_lock OP_EQ parameter_default  */
#line 2620 "src/parser.y"
                                                                         {
        if (!type_lock_check(ctx, (yyvsp[-4].text), (yyvsp[-2].type_lock).name, (yyvsp[-2].type_lock).arg, (yylsp[-2]).first_line, (yylsp[-2]).first_column,
                             (yylsp[-2]).last_line, (yylsp[-2]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append_default((yyvsp[-6].name_list), (yyvsp[-4].text), (yyvsp[0].expr)), (yyvsp[-2].type_lock));
      }
#line 7051 "src/parser.tab.c"
    break;

  case 337: /* parameter_list: parameter_list COMMA IDENT OP_EQ parameter_default  */
#line 2627 "src/parser.y"
                                                         {
        (yyval.name_list) = ast_name_list_append_default((yyvsp[-4].name_list), (yyvsp[-2].text), (yyvsp[0].expr));
      }
#line 7059 "src/parser.tab.c"
    break;

  case 338: /* field_name: dot_field_name  */
#line 2642 "src/parser.y"
                     { (yyval.text) = (yyvsp[0].text); }
#line 7065 "src/parser.tab.c"
    break;

  case 339: /* field_name: STRING  */
#line 2649 "src/parser.y"
             { (yyval.text) = (yyvsp[0].text); }
#line 7071 "src/parser.tab.c"
    break;

  case 340: /* projection_names: dot_field_name  */
#line 2658 "src/parser.y"
                     { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 7077 "src/parser.tab.c"
    break;

  case 341: /* projection_names: projection_names COMMA dot_field_name  */
#line 2659 "src/parser.y"
                                            { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 7083 "src/parser.tab.c"
    break;

  case 342: /* dot_field_name: IDENT  */
#line 2663 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 7089 "src/parser.tab.c"
    break;

  case 343: /* dot_field_name: AS  */
#line 2664 "src/parser.y"
                     { (yyval.text) = kw_name("as"); }
#line 7095 "src/parser.tab.c"
    break;

  case 344: /* dot_field_name: NEXT  */
#line 2665 "src/parser.y"
                     { (yyval.text) = kw_name("next"); }
#line 7101 "src/parser.tab.c"
    break;

  case 345: /* dot_field_name: STOP  */
#line 2666 "src/parser.y"
                     { (yyval.text) = kw_name("stop"); }
#line 7107 "src/parser.tab.c"
    break;

  case 346: /* dot_field_name: ERROR_VALUE  */
#line 2667 "src/parser.y"
                     { (yyval.text) = kw_name("error"); }
#line 7113 "src/parser.tab.c"
    break;

  case 347: /* dot_field_name: END  */
#line 2668 "src/parser.y"
                     { (yyval.text) = kw_name("end"); }
#line 7119 "src/parser.tab.c"
    break;

  case 348: /* dot_field_name: TO  */
#line 2669 "src/parser.y"
                     { (yyval.text) = kw_name("to"); }
#line 7125 "src/parser.tab.c"
    break;

  case 349: /* dot_field_name: IN  */
#line 2670 "src/parser.y"
                     { (yyval.text) = kw_name("in"); }
#line 7131 "src/parser.tab.c"
    break;

  case 350: /* dot_field_name: ON  */
#line 2671 "src/parser.y"
                     { (yyval.text) = kw_name("on"); }
#line 7137 "src/parser.tab.c"
    break;

  case 351: /* dot_field_name: NEW  */
#line 2672 "src/parser.y"
                     { (yyval.text) = kw_name("new"); }
#line 7143 "src/parser.tab.c"
    break;

  case 352: /* dot_field_name: EACH  */
#line 2673 "src/parser.y"
                     { (yyval.text) = kw_name("each"); }
#line 7149 "src/parser.tab.c"
    break;

  case 353: /* dot_field_name: WITH  */
#line 2674 "src/parser.y"
                     { (yyval.text) = kw_name("with"); }
#line 7155 "src/parser.tab.c"
    break;

  case 354: /* dot_field_name: WITHOUT  */
#line 2675 "src/parser.y"
                     { (yyval.text) = kw_name("without"); }
#line 7161 "src/parser.tab.c"
    break;

  case 355: /* dot_field_name: THEN  */
#line 2676 "src/parser.y"
                     { (yyval.text) = kw_name("then"); }
#line 7167 "src/parser.tab.c"
    break;

  case 356: /* dot_field_name: ELSE  */
#line 2677 "src/parser.y"
                     { (yyval.text) = kw_name("else"); }
#line 7173 "src/parser.tab.c"
    break;

  case 357: /* dot_field_name: FOR  */
#line 2678 "src/parser.y"
                     { (yyval.text) = kw_name("for"); }
#line 7179 "src/parser.tab.c"
    break;

  case 358: /* dot_field_name: IF  */
#line 2679 "src/parser.y"
                     { (yyval.text) = kw_name("if"); }
#line 7185 "src/parser.tab.c"
    break;

  case 359: /* dot_field_name: WHILE  */
#line 2680 "src/parser.y"
                     { (yyval.text) = kw_name("while"); }
#line 7191 "src/parser.tab.c"
    break;

  case 360: /* dot_field_name: DO  */
#line 2681 "src/parser.y"
                     { (yyval.text) = kw_name("do"); }
#line 7197 "src/parser.tab.c"
    break;

  case 361: /* dot_field_name: UNTIL  */
#line 2682 "src/parser.y"
                     { (yyval.text) = kw_name("until"); }
#line 7203 "src/parser.tab.c"
    break;

  case 362: /* dot_field_name: PRINT  */
#line 2683 "src/parser.y"
                     { (yyval.text) = kw_name("print"); }
#line 7209 "src/parser.tab.c"
    break;

  case 363: /* dot_field_name: RETURN  */
#line 2684 "src/parser.y"
                     { (yyval.text) = kw_name("return"); }
#line 7215 "src/parser.tab.c"
    break;

  case 364: /* dot_field_name: LOAD  */
#line 2685 "src/parser.y"
                     { (yyval.text) = kw_name("load"); }
#line 7221 "src/parser.tab.c"
    break;

  case 365: /* dot_field_name: USE  */
#line 2686 "src/parser.y"
                     { (yyval.text) = kw_name("use"); }
#line 7227 "src/parser.tab.c"
    break;

  case 366: /* dot_field_name: NOT  */
#line 2687 "src/parser.y"
                     { (yyval.text) = kw_name("not"); }
#line 7233 "src/parser.tab.c"
    break;

  case 367: /* dot_field_name: TRY  */
#line 2688 "src/parser.y"
                     { (yyval.text) = kw_name("try"); }
#line 7239 "src/parser.tab.c"
    break;

  case 368: /* dot_field_name: AND  */
#line 2689 "src/parser.y"
                     { (yyval.text) = kw_name("and"); }
#line 7245 "src/parser.tab.c"
    break;

  case 369: /* dot_field_name: OR  */
#line 2690 "src/parser.y"
                     { (yyval.text) = kw_name("or"); }
#line 7251 "src/parser.tab.c"
    break;

  case 370: /* dot_field_name: TRUE  */
#line 2691 "src/parser.y"
                     { (yyval.text) = kw_name("true"); }
#line 7257 "src/parser.tab.c"
    break;

  case 371: /* dot_field_name: FALSE  */
#line 2692 "src/parser.y"
                     { (yyval.text) = kw_name("false"); }
#line 7263 "src/parser.tab.c"
    break;

  case 372: /* dot_field_name: NOTHING  */
#line 2693 "src/parser.y"
                     { (yyval.text) = kw_name("nothing"); }
#line 7269 "src/parser.tab.c"
    break;

  case 373: /* dot_field_name: BREAK  */
#line 2694 "src/parser.y"
                     { (yyval.text) = kw_name("break"); }
#line 7275 "src/parser.tab.c"
    break;

  case 374: /* dot_field_name: CONTINUE  */
#line 2695 "src/parser.y"
                     { (yyval.text) = kw_name("continue"); }
#line 7281 "src/parser.tab.c"
    break;

  case 375: /* dot_field_name: GOTO  */
#line 2696 "src/parser.y"
                     { (yyval.text) = kw_name("goto"); }
#line 7287 "src/parser.tab.c"
    break;

  case 376: /* dot_field_name: GOSUB  */
#line 2697 "src/parser.y"
                     { (yyval.text) = kw_name("gosub"); }
#line 7293 "src/parser.tab.c"
    break;

  case 377: /* dot_field_name: SPAWN  */
#line 2698 "src/parser.y"
                     { (yyval.text) = kw_name("spawn"); }
#line 7299 "src/parser.tab.c"
    break;

  case 378: /* dot_field_name: EXPORT  */
#line 2699 "src/parser.y"
                     { (yyval.text) = kw_name("export"); }
#line 7305 "src/parser.tab.c"
    break;

  case 379: /* dot_field_name: LIBRARY  */
#line 2700 "src/parser.y"
                     { (yyval.text) = kw_name("library"); }
#line 7311 "src/parser.tab.c"
    break;

  case 380: /* dot_field_name: FUNCTION  */
#line 2701 "src/parser.y"
                     { (yyval.text) = kw_name("function"); }
#line 7317 "src/parser.tab.c"
    break;

  case 381: /* dot_field_name: MODIFIER  */
#line 2702 "src/parser.y"
                     { (yyval.text) = kw_name("modifier"); }
#line 7323 "src/parser.tab.c"
    break;

  case 382: /* dot_field_name: PROGRAM  */
#line 2703 "src/parser.y"
                     { (yyval.text) = kw_name("program"); }
#line 7329 "src/parser.tab.c"
    break;

  case 383: /* dot_field_name: WATCH  */
#line 2704 "src/parser.y"
                     { (yyval.text) = kw_name("watch"); }
#line 7335 "src/parser.tab.c"
    break;

  case 384: /* dot_field_name: WATCHERS  */
#line 2705 "src/parser.y"
                     { (yyval.text) = kw_name("watchers"); }
#line 7341 "src/parser.tab.c"
    break;

  case 385: /* dot_field_name: CONSIDER  */
#line 2706 "src/parser.y"
                     { (yyval.text) = kw_name("consider"); }
#line 7347 "src/parser.tab.c"
    break;

  case 386: /* dot_field_name: STEP  */
#line 2707 "src/parser.y"
                     { (yyval.text) = kw_name("step"); }
#line 7353 "src/parser.tab.c"
    break;

  case 387: /* dot_field_name: UNWATCH  */
#line 2708 "src/parser.y"
                     { (yyval.text) = kw_name("unwatch"); }
#line 7359 "src/parser.tab.c"
    break;

  case 388: /* dot_field_name: UNKNOWN_VALUE  */
#line 2709 "src/parser.y"
                     { (yyval.text) = kw_name("unknown"); }
#line 7365 "src/parser.tab.c"
    break;

  case 389: /* dot_field_name: DIM  */
#line 2710 "src/parser.y"
                     { (yyval.text) = kw_name("dim"); }
#line 7371 "src/parser.tab.c"
    break;

  case 390: /* record_field_list: field_name OP_EQ expression  */
#line 2714 "src/parser.y"
                                  { (yyval.record_field_list) = ast_record_field_list_append(ast_record_field_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7377 "src/parser.tab.c"
    break;

  case 391: /* record_field_list: field_name COLON expression  */
#line 2715 "src/parser.y"
                                  { (yyval.record_field_list) = ast_record_field_list_append(ast_record_field_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7383 "src/parser.tab.c"
    break;

  case 392: /* record_field_list: IDENT LPAREN field_policy RPAREN COLON expression  */
#line 2716 "src/parser.y"
                                                        { (yyval.record_field_list) = ast_record_field_list_append_policy(ast_record_field_list_empty(), (yyvsp[-5].text), (yyvsp[0].expr), (yyvsp[-3].field_policy).policy, (yyvsp[-3].field_policy).reset_expr); }
#line 7389 "src/parser.tab.c"
    break;

  case 393: /* record_field_list: record_field_list COMMA optional_newlines field_name OP_EQ expression  */
#line 2717 "src/parser.y"
                                                                            { (yyval.record_field_list) = ast_record_field_list_append((yyvsp[-5].record_field_list), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7395 "src/parser.tab.c"
    break;

  case 394: /* record_field_list: record_field_list COMMA optional_newlines field_name COLON expression  */
#line 2718 "src/parser.y"
                                                                            { (yyval.record_field_list) = ast_record_field_list_append((yyvsp[-5].record_field_list), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7401 "src/parser.tab.c"
    break;

  case 395: /* record_field_list: record_field_list COMMA optional_newlines IDENT LPAREN field_policy RPAREN COLON expression  */
#line 2719 "src/parser.y"
                                                                                                  { (yyval.record_field_list) = ast_record_field_list_append_policy((yyvsp[-8].record_field_list), (yyvsp[-5].text), (yyvsp[0].expr), (yyvsp[-3].field_policy).policy, (yyvsp[-3].field_policy).reset_expr); }
#line 7407 "src/parser.tab.c"
    break;

  case 396: /* field_policy: IDENT  */
#line 2727 "src/parser.y"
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
#line 7439 "src/parser.tab.c"
    break;

  case 397: /* field_policy: IDENT expression  */
#line 2754 "src/parser.y"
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
#line 7460 "src/parser.tab.c"
    break;


#line 7464 "src/parser.tab.c"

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

#line 2777 "src/parser.y"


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
