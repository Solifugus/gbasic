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

/* A fraction no smaller unit can hold. The wording follows the scale's own
 * refusals, since a reader meeting one has met the other. */
static void duration_frac_error(gb_parse_ctx *ctx, char *unit, int line, int column,
                                int end_line, int end_column) {
    char message[256];
    if (unit_is(unit, "year") || unit_is(unit, "years")) {
        /* NOT "needs a whole number": 0.5 years IS accepted, as 6 months. What
         * cannot be held is a fraction that is not whole months. */
        snprintf(message, sizeof(message),
                 "part of a year has to come out in whole months -- 0.5 years is 6 months -- "
                 "and this one does not; write the months you mean");
    } else if (unit_is(unit, "month") || unit_is(unit, "months")) {
        snprintf(message, sizeof(message),
                 "a duration cannot hold part of a month, because a month's length is not "
                 "fixed; write the days or hours you mean");
    } else {
        snprintf(message, sizeof(message),
                 "that would be part of a second, and a duration holds whole seconds; "
                 "round it first, such as (1 second) * round(n)");
    }
    free(unit);
    report_syntax_error(ctx, line, column, end_line, end_column, message);
}

/* An unknown unit is REPORTED BACK rather than printed. It used to
 * `fprintf` an unlocated line to stderr, answer `0 seconds` and carry on with
 * EXIT 0 -- the exact signature run_silent_traps.sh was built for: a bare
 * line, a plausible value and a successful exit. It bypassed the diagnostics
 * sink too, so `--json-diagnostics` emitted a non-JSON line into a JSON
 * stream, which is the defect run_parse_exit.sh exists for. `1 fortnight` was
 * a duration of zero that nothing downstream could detect. It is a LOCATED
 * parse error now, so nothing runs. */
/* A FRACTION IS CARRIED, NOT CUT. `5.5 hours` was `(int)amount` -- truncation
 * toward zero, in silence -- answering 5 hours while `5.5 * (1 hours)` answers
 * 5 hours 30 minutes. `0.5 minutes` was worse: the whole value became ZERO, so
 * `sleep(0.5 minutes)` did not wait, and `0.5 weeks` and `0.5 years` likewise.
 * The two cases the SCALE refuses outright -- a non-integer number of months
 * and a result between two whole seconds -- the literal answered with a
 * plausible number instead. That is the signature the comment above describes
 * for the unknown unit, one line up: a plausible value and a successful exit
 * (G67, from the book session, 2026-12-19).
 *
 * The rule is the scale's, because the scale's is right: carry the fraction
 * into the smaller unit where that is exact, and refuse where no smaller unit
 * can hold it. Only the FRACTION is carried -- `90 minutes` stays 90 minutes,
 * so nothing that reads the literal's own fields changes. The tolerance is the
 * scale's too: relative, so a double's last digit cannot refuse an exact one. */
static int duration_frac_whole(double x, long long *out) {
    double r = (double)llround(x);
    if (fabs(x - r) > 1e-9 * fmax(1.0, fabs(x))) {
        return 0;
    }
    *out = llround(x);
    return 1;
}

static AstDuration duration_add_unit(AstDuration duration, double amount, char *unit,
                                     char **bad_unit, char **bad_frac) {
    int value = (int)amount;
    double frac = amount - (double)value;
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
    /* Seconds per one of each unit that is a fixed length. A month is not, and
     * a year is twelve months, so those two carry in MONTHS. */
    double frac_seconds = 0.0;
    int carries_seconds = 0;
    if (unit_is(unit, "year") || unit_is(unit, "years")) {
        duration.years += value;
        if (frac != 0.0) {
            long long m;
            if (!duration_frac_whole(frac * 12.0, &m)) {
                if (bad_frac && !*bad_frac) { *bad_frac = unit; return duration; }
            } else {
                duration.months += (int)m;
            }
        }
    } else if (unit_is(unit, "month") || unit_is(unit, "months")) {
        duration.months += value;
        /* No smaller unit holds part of a month: its length is not fixed. The
         * scale refuses this and so does the literal. */
        if (frac != 0.0 && bad_frac && !*bad_frac) { *bad_frac = unit; return duration; }
    } else if (unit_is(unit, "week") || unit_is(unit, "weeks")) {
        duration.weeks += value;
        frac_seconds = frac * 7.0 * 24.0 * 3600.0; carries_seconds = 1;
    } else if (unit_is(unit, "day") || unit_is(unit, "days")) {
        duration.days += value;
        frac_seconds = frac * 24.0 * 3600.0; carries_seconds = 1;
    } else if (unit_is(unit, "hour") || unit_is(unit, "hours")) {
        duration.hours += value;
        frac_seconds = frac * 3600.0; carries_seconds = 1;
    } else if (unit_is(unit, "minute") || unit_is(unit, "minutes")) {
        duration.minutes += value;
        frac_seconds = frac * 60.0; carries_seconds = 1;
    } else if (unit_is(unit, "second") || unit_is(unit, "seconds")) {
        duration.seconds += value;
        frac_seconds = frac; carries_seconds = 1;
    } else {
        if (bad_unit && !*bad_unit) {
            *bad_unit = unit;   /* ownership moves to the caller, which frees it */
            return duration;
        }
    }
    if (carries_seconds && frac != 0.0) {
        long long sec;
        if (!duration_frac_whole(frac_seconds, &sec)) {
            /* Between two whole seconds, which is the resolution. */
            if (bad_frac && !*bad_frac) { *bad_frac = unit; return duration; }
        } else {
            /* BROKEN DOWN, not poured into seconds. A duration keeps the shape
             * it was written in -- `1 hour 30 minutes` prints as itself and
             * `90 minutes` as itself -- so adding 1800 to `seconds` gave a
             * value EQUAL to the scale's and printed `5 hours 1800 seconds`
             * where the scale prints `5 hours 30 minutes`. Equal is not the
             * same as the same. */
            duration.days    += (int)(sec / 86400); sec %= 86400;
            duration.hours   += (int)(sec / 3600);  sec %= 3600;
            duration.minutes += (int)(sec / 60);    sec %= 60;
            duration.seconds += (int)sec;
        }
    }
    free(unit);
    return duration;
}



#line 816 "src/parser.tab.c"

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
  YYSYMBOL_window_subject = 143,           /* window_subject  */
  YYSYMBOL_window_item_list = 144,         /* window_item_list  */
  YYSYMBOL_window_item = 145,              /* window_item  */
  YYSYMBOL_server_item_list = 146,         /* server_item_list  */
  YYSYMBOL_server_item = 147,              /* server_item  */
  YYSYMBOL_server_string_list = 148,       /* server_string_list  */
  YYSYMBOL_watch_target_path = 149,        /* watch_target_path  */
  YYSYMBOL_without_watchers_statement = 150, /* without_watchers_statement  */
  YYSYMBOL_on_error_statement = 151,       /* on_error_statement  */
  YYSYMBOL_error_statement = 152,          /* error_statement  */
  YYSYMBOL_return_statement = 153,         /* return_statement  */
  YYSYMBOL_label_statement = 154,          /* label_statement  */
  YYSYMBOL_goto_statement = 155,           /* goto_statement  */
  YYSYMBOL_gosub_statement = 156,          /* gosub_statement  */
  YYSYMBOL_break_statement = 157,          /* break_statement  */
  YYSYMBOL_continue_statement = 158,       /* continue_statement  */
  YYSYMBOL_if_statement = 159,             /* if_statement  */
  YYSYMBOL_if_block_tail = 160,            /* if_block_tail  */
  YYSYMBOL_if_inline_tail = 161,           /* if_inline_tail  */
  YYSYMBOL_inline_statement = 162,         /* inline_statement  */
  YYSYMBOL_expression = 163,               /* expression  */
  YYSYMBOL_conditional_expression = 164,   /* conditional_expression  */
  YYSYMBOL_or_expression = 165,            /* or_expression  */
  YYSYMBOL_and_expression = 166,           /* and_expression  */
  YYSYMBOL_not_expression = 167,           /* not_expression  */
  YYSYMBOL_comparison_expression = 168,    /* comparison_expression  */
  YYSYMBOL_set_expression = 169,           /* set_expression  */
  YYSYMBOL_additive_expression = 170,      /* additive_expression  */
  YYSYMBOL_multiplicative_expression = 171, /* multiplicative_expression  */
  YYSYMBOL_unary_expression = 172,         /* unary_expression  */
  YYSYMBOL_postfix_expression = 173,       /* postfix_expression  */
  YYSYMBOL_comparison_operator = 174,      /* comparison_operator  */
  YYSYMBOL_primary = 175,                  /* primary  */
  YYSYMBOL_record_literal = 176,           /* record_literal  */
  YYSYMBOL_ident_suffix = 177,             /* ident_suffix  */
  YYSYMBOL_ident_dot_suffix = 178,         /* ident_dot_suffix  */
  YYSYMBOL_duration_terms = 179,           /* duration_terms  */
  YYSYMBOL_argument_list_opt = 180,        /* argument_list_opt  */
  YYSYMBOL_argument_list = 181,            /* argument_list  */
  YYSYMBOL_array_argument_list = 182,      /* array_argument_list  */
  YYSYMBOL_parameter_list_opt = 183,       /* parameter_list_opt  */
  YYSYMBOL_parameter_default = 184,        /* parameter_default  */
  YYSYMBOL_parameter_list = 185,           /* parameter_list  */
  YYSYMBOL_field_name = 186,               /* field_name  */
  YYSYMBOL_projection_names = 187,         /* projection_names  */
  YYSYMBOL_dot_field_name = 188,           /* dot_field_name  */
  YYSYMBOL_record_field_list = 189,        /* record_field_list  */
  YYSYMBOL_field_policy = 190,             /* field_policy  */
  YYSYMBOL_optional_newlines = 191         /* optional_newlines  */
};
typedef enum yysymbol_kind_t yysymbol_kind_t;



/* Unqualified %code blocks.  */
#line 838 "src/parser.y"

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

#line 1354 "src/parser.tab.c"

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
#define YYLAST   4236

/* YYNTOKENS -- Number of terminals.  */
#define YYNTOKENS  99
/* YYNNTS -- Number of nonterminals.  */
#define YYNNTS  93
/* YYNRULES -- Number of rules.  */
#define YYNRULES  405
/* YYNSTATES -- Number of states.  */
#define YYNSTATES  991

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
       0,  1237,  1237,  1241,  1242,  1243,  1247,  1248,  1249,  1250,
    1251,  1252,  1253,  1254,  1255,  1256,  1257,  1258,  1259,  1260,
    1261,  1262,  1263,  1264,  1265,  1266,  1267,  1268,  1269,  1270,
    1271,  1272,  1273,  1274,  1275,  1276,  1282,  1293,  1303,  1304,
    1320,  1330,  1344,  1345,  1348,  1360,  1361,  1362,  1363,  1367,
    1368,  1372,  1380,  1384,  1385,  1386,  1397,  1397,  1405,  1409,
    1410,  1414,  1415,  1416,  1417,  1421,  1427,  1431,  1434,  1435,
    1441,  1446,  1455,  1468,  1497,  1498,  1499,  1503,  1508,  1525,
    1532,  1543,  1552,  1561,  1572,  1586,  1591,  1613,  1619,  1625,
    1631,  1634,  1640,  1641,  1645,  1646,  1647,  1651,  1652,  1653,
    1654,  1655,  1656,  1657,  1658,  1659,  1660,  1661,  1662,  1663,
    1664,  1665,  1666,  1667,  1668,  1669,  1670,  1671,  1672,  1673,
    1674,  1675,  1676,  1677,  1683,  1694,  1698,  1706,  1716,  1729,
    1732,  1738,  1745,  1751,  1752,  1753,  1754,  1755,  1756,  1772,
    1788,  1809,  1810,  1814,  1818,  1821,  1829,  1835,  1842,  1843,
    1847,  1848,  1868,  1867,  1875,  1874,  1898,  1912,  1913,  1914,
    1915,  1928,  1933,  1940,  1946,  1951,  1958,  1971,  1974,  1977,
    1983,  1998,  2002,  2012,  2026,  2027,  2043,  2044,  2045,  2050,
    2061,  2065,  2070,  2075,  2089,  2104,  2115,  2121,  2132,  2147,
    2160,  2166,  2172,  2173,  2174,  2178,  2181,  2188,  2202,  2211,
    2225,  2228,  2231,  2237,  2238,  2242,  2243,  2247,  2253,  2254,
    2255,  2256,  2261,  2276,  2281,  2286,  2296,  2300,  2301,  2305,
    2312,  2316,  2325,  2326,  2330,  2331,  2335,  2339,  2346,  2349,
    2352,  2361,  2371,  2374,  2377,  2383,  2390,  2400,  2401,  2402,
    2403,  2404,  2405,  2406,  2407,  2408,  2409,  2410,  2418,  2419,
    2423,  2424,  2430,  2431,  2435,  2436,  2458,  2459,  2463,  2464,
    2465,  2471,  2472,  2473,  2477,  2478,  2479,  2483,  2484,  2485,
    2489,  2490,  2497,  2501,  2502,  2503,  2507,  2508,  2512,  2520,
    2525,  2528,  2533,  2547,  2548,  2549,  2550,  2551,  2552,  2553,
    2554,  2555,  2556,  2560,  2581,  2582,  2583,  2584,  2608,  2609,
    2626,  2632,  2633,  2634,  2635,  2636,  2637,  2638,  2639,  2640,
    2644,  2645,  2649,  2654,  2659,  2665,  2677,  2682,  2690,  2707,
    2726,  2727,  2731,  2732,  2736,  2737,  2741,  2742,  2756,  2760,
    2765,  2766,  2767,  2768,  2769,  2770,  2774,  2775,  2778,  2782,
    2789,  2796,  2803,  2810,  2825,  2832,  2841,  2842,  2846,  2847,
    2848,  2849,  2850,  2851,  2852,  2853,  2854,  2855,  2856,  2857,
    2858,  2859,  2860,  2861,  2862,  2863,  2864,  2865,  2866,  2867,
    2868,  2869,  2870,  2871,  2872,  2873,  2874,  2875,  2876,  2877,
    2878,  2879,  2880,  2881,  2882,  2883,  2884,  2885,  2886,  2887,
    2888,  2889,  2890,  2891,  2892,  2893,  2897,  2898,  2899,  2900,
    2901,  2902,  2910,  2937,  2956,  2957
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
  "shape_field", "gsql_block", "window_block", "window_subject",
  "window_item_list", "window_item", "server_item_list", "server_item",
  "server_string_list", "watch_target_path", "without_watchers_statement",
  "on_error_statement", "error_statement", "return_statement",
  "label_statement", "goto_statement", "gosub_statement",
  "break_statement", "continue_statement", "if_statement", "if_block_tail",
  "if_inline_tail", "inline_statement", "expression",
  "conditional_expression", "or_expression", "and_expression",
  "not_expression", "comparison_expression", "set_expression",
  "additive_expression", "multiplicative_expression", "unary_expression",
  "postfix_expression", "comparison_operator", "primary", "record_literal",
  "ident_suffix", "ident_dot_suffix", "duration_terms",
  "argument_list_opt", "argument_list", "array_argument_list",
  "parameter_list_opt", "parameter_default", "parameter_list",
  "field_name", "projection_names", "dot_field_name", "record_field_list",
  "field_policy", "optional_newlines", YY_NULLPTR
};

static const char *
yysymbol_name (yysymbol_kind_t yysymbol)
{
  return yytname[yysymbol];
}
#endif

#define YYPACT_NINF (-755)

#define yypact_value_is_default(Yyn) \
  ((Yyn) == YYPACT_NINF)

#define YYTABLE_NINF (-1)

#define yytable_value_is_error(Yyn) \
  0

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
static const yytype_int16 yypact[] =
{
    -755,   102,  1588,  -755,    50,     2,   108,   191,   224,   260,
    -755,   970,  -755,   834,   970,   288,    77,   154,   970,   970,
     296,   331,   397,   970,   209,   209,   390,   970,   307,   281,
      85,  -755,  1009,    41,   407,   413,   273,   313,   325,  -755,
    -755,   329,   136,   379,   388,   392,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  -755,   403,  -755,   409,   411,  -755,
    -755,  -755,  -755,  -755,   414,   417,   431,   435,   443,   454,
     457,   458,  -755,   429,   970,   970,   470,   471,   496,   465,
     489,  -755,  -755,   474,  1111,  -755,  -755,  -755,  -755,  -755,
    1072,   970,  1174,   561,   481,  -755,  1111,   970,  -755,  -755,
    4097,    17,   544,  -755,    64,   536,  -755,  -755,   589,   292,
     350,  -755,   284,  -755,  -755,   569,   508,  -755,  -755,   488,
     334,   571,  -755,   484,   487,  -755,  -755,   499,   500,  -755,
    -755,  -755,   502,   209,  -755,   242,   491,  -755,   970,   504,
     266,   299,  4165,  -755,  -755,  -755,  -755,  -755,   324,  -755,
     548,   510,   505,   225,  -755,   602,  -755,    41,  -755,  -755,
    -755,  -755,  -755,  -755,   970,   970,  -755,  3825,   970,   267,
     603,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  3417,  -755,   521,   525,   531,  3485,
    3553,   615,  -755,  -755,   970,  -755,  -755,  -755,   178,   534,
     537,  -755,   540,   736,  1243,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,   970,  3893,  -755,  3297,  1072,  1072,
    1072,  1111,  1111,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,   643,  1111,  1111,  1111,  1111,  1111,   970,
    4097,  3961,   617,   970,   970,   970,   970,   619,   603,   152,
    1451,  -755,   601,   626,   626,   209,   232,   209,  -755,   627,
     590,  -755,  -755,  -755,    88,  -755,    89,  -755,   552,   626,
    -755,   630,   626,  -755,   634,   636,   638,   605,  -755,   366,
     639,   563,   564,  -755,  -755,   970,   970,   568,   584,   573,
    -755,   577,    27,  -755,   277,  -755,   970,  -755,   578,   297,
     579,   303,   326,  1383,   570,   585,   970,  -755,  -755,  -755,
    -755,  -755,   582,  -755,   586,   594,   591,   597,   598,  -755,
    -755,   592,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,   593,    71,   536,  -755,   292,   292,  1111,   492,
     350,   350,  -755,  -755,   381,   427,  -755,   600,   607,  -755,
    -755,  -755,   608,   595,   651,   649,    72,   970,   693,   603,
     970,  1656,   970,   421,   166,   611,   610,   616,   306,   614,
     491,  1724,  -755,   970,  1792,  -755,  -755,  -755,  -755,   970,
     618,  -755,   631,   622,  1860,   689,  -755,  -755,   630,  -755,
     970,   620,   970,   970,  -755,  -755,   520,   970,   706,  -755,
     970,   970,   632,  -755,  -755,  -755,     4,  -755,   635,   698,
     709,   724,   397,  -755,  -755,  -755,   234,  -755,  -755,   644,
    -755,   311,   393,  -755,   970,   970,  -755,  1520,   603,   704,
    1072,   492,  -755,   970,  -755,  4097,   970,   970,   640,  -755,
     970,   970,   970,   728,   641,   686,   139,   648,   688,   722,
     970,   654,   720,   530,   603,   438,   746,   446,   657,  -755,
     695,  -755,   694,   666,  -755,  -755,   661,   690,   752,   663,
     399,  -755,   672,   673,   674,   675,  -755,   970,   676,  -755,
    -755,  -755,  -755,  1313,    67,   761,  -755,  -755,   738,   677,
     681,   970,   706,   603,  -755,   897,  -755,  -755,   691,   692,
    1162,   757,  -755,  3277,  -755,  -755,   400,  -755,   696,   697,
    -755,  1928,   148,   687,   700,   739,  -755,   970,   970,   781,
    -755,   702,   708,   762,  -755,   710,  -755,  -755,  -755,  -755,
    -755,  -755,   785,   786,  -755,   718,   603,  -755,   182,   603,
    -755,  -755,  1996,   711,   712,  -755,  2064,  -755,   713,  -755,
    -755,  -755,  -755,  -755,  -755,  -755,  -755,   707,    68,  -755,
     705,   186,   133,   799,   804,  -755,  -755,   805,    81,   807,
     798,  -755,   721,   727,    39,  -755,  -755,  -755,   970,  -755,
     723,   726,   970,  -755,   729,  -755,  -755,  -755,  2132,   776,
      55,  -755,   970,  -755,  -755,  -755,   970,  1928,   733,   734,
     774,  -755,  -755,   735,  3220,  -755,  -755,  -755,   530,   741,
    2200,   530,   603,   742,  2268,  2336,   775,  -755,  -755,   767,
    2404,  -755,  2472,   970,   538,   836,   840,  -755,  -755,   104,
     706,   970,   970,    48,   751,   843,  3621,  -755,   754,   753,
    -755,   356,   845,   756,   824,  -755,   244,   970,  -755,   830,
    2540,  -755,  -755,   831,  2608,  -755,   819,   765,  -755,   766,
     769,  1928,  1928,  1928,   770,  -755,  -755,  -755,   970,  3220,
    -755,  -755,  -755,   779,   782,   784,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  -755,  -755,   787,  -755,   788,   789,
    -755,  -755,   790,   791,   792,   793,   794,   796,   800,   809,
    -755,  -755,  -755,   808,  -755,   797,  -755,   826,   823,   813,
     815,   825,   832,  -755,   827,   829,   402,   816,   817,   908,
     839,  -755,  -755,   195,   912,  3689,  -755,  -755,   805,   833,
     316,   141,  -755,   914,  -755,   915,   842,  -755,   917,   970,
     603,   846,   847,   900,  3350,   910,   848,  -755,  -755,  -755,
    -755,  -755,  -755,  -755,  1928,  1928,   849,  3220,  -755,  -755,
    -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,  -755,
    -755,  -755,  2676,   851,   530,  2744,   852,   853,  -755,  -755,
     854,   855,  3757,   626,   934,  -755,  -755,  -755,   856,   858,
    4029,  -755,   805,   859,   344,   142,   168,   377,  -755,   860,
     948,   862,   177,  -755,  -755,   863,   865,   175,  -755,  -755,
     867,  -755,   869,   870,  -755,  1928,  1928,  -755,  -755,  -755,
     913,  -755,  -755,   918,  -755,  -755,  -755,  -755,   871,   346,
     880,  -755,  2812,  -755,   970,   357,   221,   385,  -755,    47,
     964,   966,  -755,  -755,   878,  -755,   977,  -755,  -755,   970,
    -755,  1520,  -755,  1520,   704,  -755,  -755,  -755,  1928,   888,
     890,  -755,   892,    46,   926,  -755,   895,   986,  -755,   988,
    -755,   899,   902,   228,   229,  -755,  2880,   903,   905,  -755,
    -755,  -755,  -755,  -755,  -755,   237,  -755,   906,   603,  -755,
     911,  -755,   921,   239,   805,  -755,  -755,   990,  1002,   947,
    -755,  -755,  1015,   246,  -755,    69,  2948,  -755,   345,  -755,
    1016,   387,   927,   928,   929,   930,  1021,  3016,   932,  -755,
    1023,  1024,   935,  -755,  -755,  -755,  -755,  -755,   936,  1028,
    -755,  3084,   940,   942,  -755,   352,  -755,   944,  3152,  1035,
    -755,  -755,  1040,  -755,  1041,   954,   957,   958,  -755,  -755,
    -755
};

/* YYDEFACT[STATE-NUM] -- Default reduction number in state STATE-NUM.
   Performed when YYTABLE does not specify something else to do.  Zero
   means the default is an error.  */
static const yytype_int16 yydefact[] =
{
       3,     0,     2,     1,    53,     0,     0,     0,     0,     0,
      36,     0,    54,     0,     0,     0,     0,     0,     0,     0,
     222,   224,     0,   217,     0,     0,     0,     0,     0,     0,
       0,    55,     0,     0,     0,     0,     0,     0,     0,     4,
       5,     0,     0,    49,     0,     0,     9,    13,    15,    14,
      16,    17,    18,    19,    20,     0,    22,     0,     0,    23,
      12,    11,    10,    26,     0,     0,     0,     0,     0,     0,
       0,     0,    35,     0,   320,   320,     0,     0,     0,     0,
     295,    53,   298,     0,     0,   293,   302,   303,   304,   305,
       0,     0,     0,     0,     0,   301,     0,     0,   404,   404,
       0,   312,     0,   248,   250,   252,   254,   256,   258,   261,
     264,   267,   270,   276,   309,   297,     0,    65,    68,     0,
       0,     0,     3,     0,     0,   223,   225,     0,     0,   218,
     220,   221,    53,     0,   205,     0,   150,   147,     0,     0,
       0,     0,     0,   216,    61,    63,    62,    64,   141,    59,
       0,     0,     0,   134,   136,   133,   135,     0,     6,    58,
      45,    46,    47,    48,     0,     0,    56,     0,     0,     0,
     219,     7,     8,    21,    24,    25,    27,    28,    29,    30,
      31,    32,    33,    34,     0,   322,     0,   321,     0,     0,
       0,     0,   157,   318,   320,   272,   257,   249,   273,     0,
       0,   271,     0,     0,     0,   348,   349,   395,   364,   361,
     362,   353,   368,   376,   377,   378,   394,   374,   375,   372,
     373,   359,   357,   383,   363,   354,   392,   366,   367,   355,
     358,   365,   391,   379,   380,   386,   369,   381,   382,   389,
     393,   360,   390,   356,   350,   351,   352,   387,   388,   385,
     370,   371,   384,   294,   320,     0,   299,     0,     0,     0,
       0,     0,     0,   283,   284,   285,   286,   287,   288,   289,
     290,   291,   292,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     3,     0,   326,   326,     0,     0,     0,     3,     0,
     148,     3,   215,   214,     0,   213,     0,   210,   348,   326,
      60,     0,   326,     3,     0,     0,     0,     0,    37,     0,
       0,   348,     0,    52,    38,     0,     0,    42,     0,   348,
     345,     0,     0,   344,     0,    67,     0,    69,     0,     0,
       0,     0,     0,     0,     0,     0,   320,   296,   306,   307,
     405,   324,   404,   310,   404,     0,     0,   316,    53,     3,
     237,    49,   238,   239,   240,   241,   242,   243,   244,   245,
     246,   247,     0,     0,   253,   255,   262,   263,     0,   259,
     265,   266,   268,   269,     0,     0,   346,   348,     0,   279,
     319,    66,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    92,   336,     0,   327,     0,     0,     0,
     151,     0,   206,     0,     0,   212,   211,   208,   209,   320,
       0,   143,     0,     0,     0,   139,   137,   138,     0,    50,
       0,     0,   320,   320,    41,    39,     0,     0,     0,   154,
       0,     0,     0,   404,   323,   176,     0,   168,     0,     0,
       0,   353,   386,   158,   160,   159,     0,   300,   274,     0,
     404,     0,     0,   313,   320,   320,   314,     0,     0,   232,
       0,   260,   277,     0,   280,     0,   320,   320,     0,     3,
       0,     0,     0,     0,     0,     0,     0,     0,    54,     0,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     3,
      54,   149,    54,     0,   142,     3,     0,    54,     0,     0,
       0,    57,     0,     0,     0,     0,    40,   402,     0,   192,
     396,   397,   152,     0,     0,     0,   176,   167,     0,     0,
       0,     0,     0,     0,   275,     0,   308,   311,     0,     0,
       0,    54,   226,     0,   227,   251,     0,   347,     0,     0,
       3,     0,     0,     0,     0,     0,     3,     0,     0,     0,
      87,     0,     0,     0,    94,     0,   328,   331,   332,   333,
     334,   335,     0,     0,   337,   339,     0,     3,   338,     0,
       3,     3,     0,     0,     0,    72,     0,     3,     0,   140,
       3,    51,    70,    71,    44,    43,   403,     0,     0,   192,
     348,     0,     0,     0,     0,   177,   178,     0,     0,     0,
       0,   156,     0,     0,     0,   325,   315,   317,     0,     3,
       0,     0,     0,     3,     0,   278,   281,   282,     0,    54,
      55,    77,     0,     3,     3,     3,     0,     0,     0,     0,
       0,    88,    94,     0,    93,    89,   330,   329,     0,     0,
       0,     0,     0,     0,     0,     0,    54,   145,   207,    54,
       0,   132,     0,     0,     0,     0,     0,   193,   194,     0,
       0,     0,     0,     0,     0,     0,     0,   176,     0,     0,
     174,     0,     0,     0,     0,   163,     0,     0,   161,     0,
       0,   229,   228,     0,     0,   233,    54,     0,    75,     0,
       0,     0,     0,     0,     0,    78,     3,     3,     0,    90,
      94,   124,    95,     0,     0,     0,   100,   102,   104,   103,
     105,    96,   106,   107,   108,   109,     0,   111,     0,     0,
     101,   114,     0,     0,     0,     0,     0,     0,     0,     0,
     123,   340,     3,    54,   343,   341,     3,    54,    54,     0,
       0,    54,    54,   398,     0,   203,     0,     0,     0,     0,
       0,   399,   400,     0,     0,     0,   176,   176,     0,     0,
       0,     0,   172,     0,   176,     0,     0,   169,     0,     0,
       0,     0,     0,    54,     0,    54,     0,    74,    76,     3,
      85,    79,    81,     3,     0,     0,     0,    91,    97,    98,
      99,   110,   112,   113,   115,   116,   117,   118,   119,   120,
     121,   122,     0,     0,     0,     0,     0,     0,   144,   129,
       0,     0,     0,   326,     0,   195,   155,     3,     0,     0,
       0,   176,     0,     0,     0,     0,     0,     0,   179,     0,
       0,     0,     0,   175,   171,     0,     0,     0,   162,     3,
       0,     3,     0,     0,    73,     0,     0,    80,    82,     3,
      54,   125,   342,    54,   126,   146,   131,   130,     0,     0,
       0,   204,     0,   153,     0,     0,     0,     0,   181,     0,
       0,     0,   176,   176,     0,     3,     0,   170,   166,     0,
     164,     0,   230,     0,   232,   234,    86,    83,     0,     0,
       0,   192,     0,     0,    54,   401,     0,     0,   176,     0,
     180,     0,     0,     0,     0,   182,     0,     0,     0,   231,
     236,   235,    84,   127,   128,     0,   192,     0,     0,     3,
       0,   176,     0,     0,     0,   184,   187,     0,     0,    54,
     173,   165,     0,     0,     3,     0,     0,   202,     0,   185,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     3,
      54,     0,     0,   176,   188,   183,   191,   201,     0,    54,
       3,     0,     0,     0,   189,     0,   200,     0,     0,    54,
     196,   186,     0,   198,    54,     0,     0,     0,   197,   190,
     199
};

/* YYPGOTO[NTERM-NUM].  */
static const yytype_int16 yypgoto[] =
{
    -755,  -755,  -113,  -755,  -231,  -282,   885,  -755,    -2,   949,
    -755,  -755,   907,  -229,  -214,  -629,  -635,  -623,  -615,  -608,
    -604,  -755,  -755,  -563,  -755,  -331,  -603,  -596,  -595,  -202,
     904,   637,  -588,  -587,  -586,  -116,  -755,  -755,  -755,  -755,
    -755,  -755,  -755,  -583,  -754,  -506,  -755,  -594,  -755,  -755,
     772,  -582,  -197,  -193,  -192,  -581,  -183,  -182,  -181,  -175,
    -574,  -389,   165,  -532,    19,   596,   806,   803,   -83,  -755,
    -230,   283,   271,   -71,   971,   810,  -755,   737,  -755,  -755,
    -755,   -36,  -306,  -755,  -293,  -617,  -755,   550,  -755,   -90,
    -186,  -497,   -72
};

/* YYDEFGOTO[NTERM-NUM].  */
static const yytype_int16 yydefgoto[] =
{
       0,     1,     2,    40,    41,   328,   168,    42,   101,   169,
     320,   148,   149,    44,    45,    46,   631,    47,    48,    49,
      50,   403,   492,   644,   721,    51,    52,    53,    54,    55,
     150,   422,    56,    57,    58,   135,    59,   599,   519,    60,
     343,   455,    61,    62,   681,   524,   606,   598,   668,   756,
     136,    63,    64,    65,    66,    67,    68,    69,    70,    71,
      72,   542,   544,   372,   185,   103,   104,   105,   106,   107,
     108,   109,   110,   111,   112,   274,   113,   114,   256,   466,
     115,   186,   187,   352,   405,   574,   406,   332,   385,   333,
     334,   518,   203
};

/* YYTABLE[YYPACT[STATE-NUM]] -- What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule whose
   number is the opposite.  If YYTABLE_NINF, syntax error.  */
static const yytype_int16 yytable[] =
{
      43,   407,   705,   339,   341,   669,   396,   196,   620,   290,
     253,   624,   454,   195,   837,   716,   420,   296,   354,   423,
     608,   717,   130,   131,   134,   201,   360,   204,   362,   718,
     102,   741,   117,   118,   744,   613,   719,   123,   124,   188,
     720,   723,   129,   363,   379,   144,   137,   525,   724,   725,
     927,   143,   253,   763,    73,   364,   727,   728,   729,    81,
     365,   730,   731,   735,   366,   367,   790,   791,   792,   145,
     740,   602,   664,   958,   368,   369,   370,   323,   877,   709,
     716,   120,   371,    12,   146,   602,   717,   258,    75,   140,
     909,   764,   415,   417,   718,   603,   665,   470,   526,   440,
     259,   719,     3,   254,   147,   720,   723,   259,   664,   682,
     197,   687,    76,   724,   725,   255,   202,   486,    31,   482,
     441,   727,   728,   729,   510,   121,   730,   731,   735,   604,
     666,   134,   759,   688,   765,   740,    74,   673,   674,   928,
     929,   910,   766,   604,   159,   602,   602,   797,   471,   698,
     141,   416,   418,   160,   161,   162,   163,   300,   344,   857,
     858,   605,   667,   959,   483,   357,   666,   546,   716,   840,
     880,   771,   602,   760,   717,   605,   675,   375,   401,   408,
     951,   602,   718,   318,   319,   411,   558,   324,   414,   719,
     386,   389,   632,   720,   723,    77,   881,   862,   667,   397,
     424,   724,   725,   604,   604,   886,   382,   383,   164,   727,
     728,   729,   575,    81,   730,   731,   735,   345,   355,   676,
     896,   897,   351,   740,   165,   602,   166,   677,    78,   314,
     604,   559,   602,   602,   167,   605,   605,    12,   493,   604,
     315,   664,   633,   602,   398,   399,   467,   889,   122,   907,
     664,   614,   852,   456,   651,   361,   937,   938,   671,   494,
     835,   836,   605,   922,    79,   942,   279,   950,   842,   890,
     302,   605,    31,   280,   956,   652,   281,   153,   154,   672,
     461,   830,   462,   604,   160,   161,   162,   163,    43,   831,
     604,   604,   119,   134,   649,   134,   303,   653,   384,   666,
     125,   604,   391,   392,   393,   394,   531,   925,   666,   360,
     459,   362,   360,   722,   362,   605,   779,   155,   156,   409,
     532,   304,   605,   605,   297,   876,   363,   533,   144,   363,
     305,   667,   943,   605,   297,   126,   298,   780,   364,   325,
     667,   364,   139,   365,   434,   435,   365,   366,   367,   602,
     366,   367,   145,   138,   306,   444,   602,   368,   369,   370,
     368,   369,   370,   307,   442,   371,   551,   146,   371,   443,
     745,   523,   279,   961,   275,   276,   913,   914,   722,   280,
     982,   285,   281,   503,   446,   547,   582,   147,   535,   443,
     448,   157,   586,   498,   132,   443,   512,   513,   297,    43,
     536,   127,   933,   839,   128,   350,   286,   604,   443,    43,
     309,   151,    43,   713,   604,   714,   484,   152,    12,   487,
     449,   489,    43,   158,   450,   948,   287,   288,   538,   539,
     715,   879,   501,   902,   277,   278,   443,   628,   443,   605,
     548,   549,   726,   637,   906,   490,   605,   732,   491,   443,
     774,   733,   734,    31,   775,   429,   516,   975,   430,   520,
     521,   736,   737,   738,   650,    43,   722,   654,   655,   739,
     472,   882,   170,   473,   660,   775,   133,   662,   713,   908,
     714,   963,   171,   775,   537,   775,   172,   350,   591,   625,
     770,   336,   336,   193,   824,   715,   825,   173,   847,   552,
     553,   554,   919,   174,   920,   175,   690,   726,   176,   563,
     694,   177,   732,   261,   262,   184,   733,   734,   474,   475,
     701,   702,   703,   514,   515,   178,   736,   737,   738,   179,
     870,   576,   577,   566,   739,   567,   596,   180,   361,   579,
     580,   361,   754,   755,   376,   377,   380,   381,   181,    43,
     612,   182,   183,   360,   615,   362,   189,   190,   191,   192,
     194,   568,   569,   570,   571,   199,   713,   200,   714,   257,
     363,   260,   282,   283,   284,   289,   638,   639,   291,   834,
      43,   292,   364,   715,    43,   293,   294,   365,   295,   299,
     311,   366,   367,   794,   795,   726,   312,   159,   301,   313,
     732,   368,   369,   370,   733,   734,   316,   327,   335,   371,
     261,   262,   572,   573,   736,   737,   738,   336,   337,   342,
     346,   390,   739,   395,   347,   402,    43,   348,   699,   812,
     404,   412,   413,   815,   421,    43,   869,   689,   419,   425,
     426,   693,    43,   427,   875,   431,   945,   428,    43,   432,
     433,   700,    43,    43,   436,   704,   437,   457,    43,   438,
      43,   263,   264,   265,   266,   267,   268,   269,   270,   271,
     272,   439,   445,   447,   460,    99,   855,   464,   443,   166,
     856,   463,   753,   465,    74,   468,   476,   469,    43,   479,
     761,   762,    43,   477,   480,   478,   481,   485,   495,    43,
      43,    43,   496,   497,   508,   504,   781,    43,   499,   506,
     517,   511,   528,   529,   872,   263,   264,   265,   266,   267,
     268,   269,   270,   271,   272,   505,   522,   796,   530,   527,
     543,   534,   555,   557,   550,   556,   891,   561,   893,    80,
      81,    82,   560,    83,    84,    85,   898,   562,   564,   565,
     578,   581,   583,   585,   584,   587,   589,   590,   588,   592,
     593,   594,   595,   597,    12,   607,   609,    86,    87,    88,
      89,   610,   916,    90,    91,   611,    92,    93,   616,   617,
     621,   634,   361,   626,   627,   640,   636,   643,   646,   647,
     648,   670,    43,    43,   635,    43,   641,    94,   846,    31,
     663,    95,   642,   678,   645,   657,   658,   661,   679,   680,
      43,   683,   684,    43,   686,   685,   946,   691,   697,    96,
     692,   708,    97,   695,    98,   349,    99,   706,   707,   710,
     350,   957,   749,   750,   100,   742,   746,    80,    81,    82,
     757,    83,    84,    85,   758,   767,   971,   768,   772,   776,
     777,   773,   778,    43,    43,   782,   784,   978,   786,   787,
     788,   813,    12,   789,   793,    86,    87,    88,    89,   814,
      43,    90,    91,   798,    92,    93,   799,   116,   800,   816,
     817,   801,   802,   803,   804,   805,   806,   807,   808,    43,
     809,    43,   820,   905,   810,    94,    43,    31,   821,    95,
      80,    81,    82,   811,    83,    84,    85,   818,   918,   819,
     826,   827,   828,   822,    43,   823,   832,    96,   841,   843,
      97,   845,    98,   850,    99,    12,   829,   838,    86,    87,
      88,    89,   100,   853,    90,    91,   844,    92,    93,   871,
     848,   849,   854,   859,    43,   861,   864,   865,   866,   867,
     873,   874,   884,   878,   883,    43,   885,   887,    94,   888,
      31,   892,    95,   894,   895,   901,   899,   903,   911,    43,
     912,   900,   915,    80,    81,    82,    43,    83,    84,    85,
      96,   917,   923,    97,   924,    98,   926,    99,   930,   931,
     932,   350,   934,   935,   952,   100,   936,   940,    12,   941,
     944,    86,    87,    88,    89,   947,   953,    90,    91,   954,
      92,    93,    80,    81,    82,   949,    83,    84,    85,   955,
     962,   964,   965,   966,   967,   968,   970,   972,   973,   974,
     976,    94,   977,    31,   980,    95,   981,    12,   983,   985,
      86,    87,    88,    89,   986,   987,    90,    91,   988,    92,
      93,   989,   990,    96,   326,   310,    97,   273,    98,   921,
      99,   317,   374,   198,   373,   509,   545,     0,   100,   410,
      94,     0,    31,   601,    95,    80,    81,    82,     0,    83,
      84,    85,   458,   378,     0,     0,     0,     0,     0,     0,
       0,     0,    96,     0,     0,    97,     0,    98,     0,    99,
      12,     0,     0,    86,    87,    88,    89,   142,     0,    90,
       0,     0,    92,    93,    80,    81,    82,     0,    83,    84,
      85,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    94,     0,    31,     0,    95,     0,    12,
       0,     0,    86,    87,    88,    89,     0,     0,     0,     0,
       0,    92,    93,     0,     0,    96,     0,     0,    97,     0,
      98,     0,    99,     0,     0,     0,   358,     0,     0,     5,
     100,     0,    94,     0,    31,     0,    95,    80,    81,    82,
       0,    83,     0,    85,     0,   618,     0,     0,     0,     0,
      12,     0,    13,     0,    96,     0,     0,    97,     0,    98,
      14,    99,    12,     0,     0,    86,    87,    88,    89,   100,
       0,     0,     0,    20,    21,     0,    23,    24,    25,     0,
       0,     0,     0,     0,    30,    31,     0,    32,     0,     0,
       0,    36,    37,     0,     0,    94,     0,    31,     0,    95,
       0,     0,     0,     0,     0,     0,     0,   329,   330,     0,
       0,     0,     0,     0,     0,     0,   619,     0,   206,   207,
      97,     0,    98,     0,    99,     0,   208,     0,   209,   210,
       0,   211,   100,   212,   213,   214,   215,   216,   217,   218,
     219,   220,   221,   222,   223,   224,   225,   226,   227,   228,
     229,   230,   231,   232,   233,   234,   235,   236,   237,   238,
     239,   240,     0,   241,   242,   243,   244,   245,   246,   247,
     248,   249,   250,   251,   252,     0,     0,   600,   330,     0,
       0,     0,     0,     0,     0,     0,     0,     0,   206,   207,
       0,     0,     0,     0,   353,     0,   208,   350,   209,   210,
       0,   211,     0,   212,   213,   214,   215,   216,   217,   218,
     219,   220,   221,   222,   223,   224,   225,   226,   227,   228,
     229,   230,   231,   232,   233,   234,   235,   236,   237,   238,
     239,   240,     0,   241,   242,   243,   244,   245,   246,   247,
     248,   249,   250,   251,   252,     0,     0,   205,     0,     0,
       0,     0,     0,     0,     0,     0,     0,     0,   206,   207,
       0,     0,     0,     0,     0,     0,   208,   350,   209,   210,
       0,   451,     0,   212,   213,   214,   215,   216,   217,   218,
     219,   220,   221,   222,   223,   224,   225,   226,   227,   228,
     229,   230,   231,   232,   233,   234,   452,   236,   237,   238,
     239,   240,     0,   241,   242,   243,   244,   245,   246,   247,
     248,   249,   250,   251,   252,     4,     0,     0,     5,     0,
       0,     6,     7,     8,     9,     0,     0,    10,     0,     0,
       0,     0,     0,     0,    11,     0,     0,   453,     0,    12,
       0,    13,     0,     0,     0,     0,     0,     0,     0,    14,
      15,     0,     0,    16,     0,     0,    17,   400,     0,     0,
      18,    19,    20,    21,    22,    23,    24,    25,    26,    27,
      28,    29,     0,    30,    31,     0,    32,    33,    34,    35,
      36,    37,    38,     0,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,    39,   540,     0,   541,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,    12,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   488,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   500,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     502,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   507,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   629,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,   630,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   656,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   659,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     696,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   743,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   747,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   748,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   751,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     752,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   783,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   785,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   860,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   863,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     904,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,     4,     0,     0,     5,     0,     0,
       6,     7,     8,     9,     0,     0,    10,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,   939,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,     0,    30,    31,     0,    32,    33,    34,    35,    36,
      37,    38,     4,     0,     0,     5,     0,     0,     6,     7,
       8,     9,     0,     0,    10,     0,     0,     0,     0,     0,
       0,    11,     0,     0,    39,     0,   960,     0,    13,     0,
       0,     0,     0,     0,     0,     0,    14,    15,     0,     0,
      16,     0,     0,    17,     0,     0,     0,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,     0,
      30,    31,     0,    32,    33,    34,    35,    36,    37,    38,
       4,     0,     0,     5,     0,     0,     6,     7,     8,     9,
       0,     0,    10,     0,     0,     0,     0,     0,     0,    11,
       0,     0,    39,     0,   969,     0,    13,     0,     0,     0,
       0,     0,     0,     0,    14,    15,     0,     0,    16,     0,
       0,    17,     0,     0,     0,    18,    19,    20,    21,    22,
      23,    24,    25,    26,    27,    28,    29,     0,    30,    31,
       0,    32,    33,    34,    35,    36,    37,    38,     4,     0,
       0,     5,     0,     0,     6,     7,     8,     9,     0,     0,
      10,     0,     0,     0,     0,     0,     0,    11,     0,     0,
      39,     0,   979,     0,    13,     0,     0,     0,     0,     0,
       0,     0,    14,    15,     0,     0,    16,     0,     0,    17,
       0,     0,     0,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,     0,    30,    31,     0,    32,
      33,    34,    35,    36,    37,    38,     4,     0,     0,     5,
       0,     0,     6,     7,     8,     9,     0,     0,    10,     0,
       0,     0,     0,     0,     0,    11,     0,     0,    39,     0,
     984,     0,    13,     0,     0,     0,     0,     0,     0,     0,
      14,    15,     0,     0,    16,     0,     0,    17,     0,     0,
       0,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,     0,    30,    31,     0,    32,    33,    34,
      35,    36,    37,    38,   358,     0,     0,     5,     0,     0,
       6,     0,     0,     0,     0,     0,   711,     0,     0,     0,
       0,     0,     0,    11,     0,     0,    39,     0,    12,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,    15,
       0,     0,    16,     0,     0,    17,     0,     0,     0,    18,
      19,    20,    21,    22,    23,    24,    25,    26,    27,    28,
      29,   358,    30,    31,     5,    32,    33,    34,    35,    36,
      37,    38,     0,     0,     0,     0,     0,     0,     0,     0,
     622,   358,     0,     0,     5,    12,     0,    13,     0,     0,
       0,     0,     0,     0,   712,    14,     0,     0,     0,     0,
       0,     0,     0,     0,     0,    12,     0,    13,    20,    21,
       0,    23,    24,    25,     0,    14,     0,     0,     0,    30,
      31,     0,    32,     0,     0,     0,    36,    37,    20,    21,
       0,    23,    24,    25,   358,     0,     0,     5,     0,    30,
      31,     0,    32,     0,     0,     0,    36,    37,     0,     0,
       0,   623,     0,     0,     0,     0,     0,     0,    12,     0,
      13,     0,     0,     0,     0,     0,     0,     0,    14,     0,
       0,   359,     0,     0,     0,     0,     0,     0,     0,     0,
       0,    20,    21,     0,    23,    24,    25,     0,     0,     0,
       0,     0,    30,    31,     0,    32,     0,     0,     0,    36,
      37,   329,   330,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   206,   207,     0,     0,     0,     0,     0,     0,
     208,     0,   209,   210,   851,   211,     0,   212,   213,   214,
     215,   216,   217,   218,   219,   220,   221,   222,   223,   224,
     225,   226,   227,   228,   229,   230,   231,   232,   233,   234,
     235,   236,   237,   238,   239,   240,     0,   241,   242,   243,
     244,   245,   246,   247,   248,   249,   250,   251,   252,   329,
     330,     0,     0,     0,     0,     0,     0,     0,     0,     0,
     206,   207,     0,     0,   331,     0,     0,     0,   208,     0,
     209,   210,     0,   211,     0,   212,   213,   214,   215,   216,
     217,   218,   219,   220,   221,   222,   223,   224,   225,   226,
     227,   228,   229,   230,   231,   232,   233,   234,   235,   236,
     237,   238,   239,   240,     0,   241,   242,   243,   244,   245,
     246,   247,   248,   249,   250,   251,   252,   329,   330,     0,
       0,     0,     0,     0,     0,     0,     0,     0,   206,   207,
       0,     0,   338,     0,     0,     0,   208,     0,   209,   210,
       0,   211,     0,   212,   213,   214,   215,   216,   217,   218,
     219,   220,   221,   222,   223,   224,   225,   226,   227,   228,
     229,   230,   231,   232,   233,   234,   235,   236,   237,   238,
     239,   240,     0,   241,   242,   243,   244,   245,   246,   247,
     248,   249,   250,   251,   252,   329,   330,     0,     0,     0,
       0,     0,     0,     0,     0,     0,   206,   207,     0,     0,
     340,     0,     0,     0,   208,     0,   209,   210,     0,   211,
       0,   212,   213,   214,   215,   216,   217,   218,   219,   220,
     221,   222,   223,   224,   225,   226,   227,   228,   229,   230,
     231,   232,   233,   234,   235,   236,   237,   238,   239,   240,
       0,   241,   242,   243,   244,   245,   246,   247,   248,   249,
     250,   251,   252,   329,   330,     0,     0,     0,     0,     0,
       0,     0,     0,     0,   206,   207,     0,     0,   769,     0,
       0,     0,   208,     0,   209,   210,     0,   211,     0,   212,
     213,   214,   215,   216,   217,   218,   219,   220,   221,   222,
     223,   224,   225,   226,   227,   228,   229,   230,   231,   232,
     233,   234,   235,   236,   237,   238,   239,   240,     0,   241,
     242,   243,   244,   245,   246,   247,   248,   249,   250,   251,
     252,   329,   330,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   206,   207,     0,     0,   833,     0,     0,     0,
     208,     0,   209,   210,     0,   211,     0,   212,   213,   214,
     215,   216,   217,   218,   219,   220,   221,   222,   223,   224,
     225,   226,   227,   228,   229,   230,   231,   232,   233,   234,
     235,   236,   237,   238,   239,   240,     0,   241,   242,   243,
     244,   245,   246,   247,   248,   249,   250,   251,   252,   321,
       0,     0,   322,     0,     0,     0,     0,     0,     0,     0,
     206,   207,     0,     0,   868,     0,     0,     0,   208,     0,
     209,   210,     0,   211,     0,   212,   213,   214,   215,   216,
     217,   218,   219,   220,   221,   222,   223,   224,   225,   226,
     227,   228,   229,   230,   231,   232,   233,   234,   235,   236,
     237,   238,   239,   240,     0,   241,   242,   243,   244,   245,
     246,   247,   248,   249,   250,   251,   252,   205,     0,     0,
     356,     0,     0,     0,     0,     0,     0,     0,   206,   207,
       0,     0,     0,     0,     0,     0,   208,     0,   209,   210,
       0,   211,     0,   212,   213,   214,   215,   216,   217,   218,
     219,   220,   221,   222,   223,   224,   225,   226,   227,   228,
     229,   230,   231,   232,   233,   234,   235,   236,   237,   238,
     239,   240,     0,   241,   242,   243,   244,   245,   246,   247,
     248,   249,   250,   251,   252,   387,     0,     0,   388,     0,
       0,     0,     0,     0,     0,     0,   206,   207,     0,     0,
       0,     0,     0,     0,   208,     0,   209,   210,     0,   211,
       0,   212,   213,   214,   215,   216,   217,   218,   219,   220,
     221,   222,   223,   224,   225,   226,   227,   228,   229,   230,
     231,   232,   233,   234,   235,   236,   237,   238,   239,   240,
       0,   241,   242,   243,   244,   245,   246,   247,   248,   249,
     250,   251,   252,   329,   330,     0,     0,     0,     0,     0,
       0,     0,     0,     0,   206,   207,     0,     0,     0,     0,
       0,     0,   208,     0,   209,   210,     0,   211,     0,   212,
     213,   214,   215,   216,   217,   218,   219,   220,   221,   222,
     223,   224,   225,   226,   227,   228,   229,   230,   231,   232,
     233,   234,   235,   236,   237,   238,   239,   240,     0,   241,
     242,   243,   244,   245,   246,   247,   248,   249,   250,   251,
     252,   205,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,   206,   207,     0,     0,     0,     0,     0,     0,
     208,     0,   209,   210,     0,   211,     0,   212,   213,   214,
     215,   216,   217,   218,   219,   220,   221,   222,   223,   224,
     225,   226,   227,   228,   229,   230,   231,   232,   233,   234,
     235,   236,   237,   238,   239,   240,     0,   241,   242,   243,
     244,   245,   246,   247,   248,   249,   250,   251,   252,   308,
       0,     0,     0,     0,     0,     0,     0,     0,     0,     0,
     206,   207,     0,     0,     0,     0,     0,     0,   208,     0,
     209,   210,     0,   211,     0,   212,   213,   214,   215,   216,
     217,   218,   219,   220,   221,   222,   223,   224,   225,   226,
     227,   228,   229,   230,   231,   232,   233,   234,   235,   236,
     237,   238,   239,   240,     0,   241,   242,   243,   244,   245,
     246,   247,   248,   249,   250,   251,   252
};

static const yytype_int16 yycheck[] =
{
       2,   294,   637,   189,   190,   599,   288,    90,   540,   122,
     100,   543,   343,    84,   768,   644,   309,   133,   204,   312,
     526,   644,    24,    25,    26,    96,   257,    99,   257,   644,
      11,   648,    13,    14,   651,   532,   644,    18,    19,    75,
     644,   644,    23,   257,   274,     4,    27,    43,   644,   644,
       4,    32,   142,     5,     4,   257,   644,   644,   644,     4,
     257,   644,   644,   644,   257,   257,   701,   702,   703,    28,
     644,     4,     4,     4,   257,   257,   257,   167,   832,   642,
     709,     4,   257,    28,    43,     4,   709,    23,    86,     4,
      43,    43,     4,     4,   709,    28,    28,    26,    94,    72,
      36,   709,     0,    86,    63,   709,   709,    36,     4,    28,
      91,    72,     4,   709,   709,    98,    97,   399,    63,    47,
      93,   709,   709,   709,   430,    48,   709,   709,   709,    62,
      62,   133,    28,    94,    86,   709,    86,     4,     5,    93,
      94,    94,    94,    62,     8,     4,     4,   710,   378,    94,
      65,    63,    63,    17,    18,    19,    20,   138,   194,   794,
     795,    94,    94,    94,    92,   255,    62,   473,   797,    28,
      28,   677,     4,   670,   797,    94,    43,   260,   291,   295,
     934,     4,   797,   164,   165,   298,    47,   168,   301,   797,
     280,   281,    44,   797,   797,     4,    28,   814,    94,    47,
     313,   797,   797,    62,    62,    28,   277,   278,    72,   797,
     797,   797,   494,     4,   797,   797,   797,    39,   254,    86,
     855,   856,   203,   797,    88,     4,    90,    94,     4,     4,
      62,    92,     4,     4,    98,    94,    94,    28,    72,    62,
      15,     4,    94,     4,    92,    93,   359,    72,    94,    28,
       4,   533,   784,   343,    72,   257,    28,    28,    72,    93,
     766,   767,    94,   898,     4,    28,    88,    28,   774,    94,
       4,    94,    63,    95,    28,    93,    98,     4,     5,    93,
     352,    86,   354,    62,    17,    18,    19,    20,   290,    94,
      62,    62,     4,   295,   576,   297,    30,   579,   279,    62,
       4,    62,   283,   284,   285,   286,    72,   901,    62,   540,
     346,   540,   543,   644,   543,    94,    72,     4,     5,    87,
      86,    55,    94,    94,    92,   831,   540,    93,     4,   543,
      64,    94,   926,    94,    92,     4,    94,    93,   540,    72,
      94,   543,    61,   540,   325,   326,   543,   540,   540,     4,
     543,   543,    28,    46,    55,   336,     4,   540,   540,   540,
     543,   543,   543,    64,    87,   540,   479,    43,   543,    92,
     652,   443,    88,    28,    82,    83,   882,   883,   709,    95,
      28,    47,    98,   419,    87,   475,   499,    63,   460,    92,
      87,    66,   505,    87,     4,    92,   432,   433,    92,   401,
      89,     4,   908,    87,     7,    94,    72,    62,    92,   411,
      86,     4,   414,   644,    62,   644,   397,     4,    28,   400,
      94,   402,   424,    94,    98,   931,    92,    93,   464,   465,
     644,    87,   413,    87,    84,    85,    92,   550,    92,    94,
     476,   477,   644,   556,    87,    24,    94,   644,    27,    92,
      94,   644,   644,    63,    98,    89,   437,   963,    92,   440,
     441,   644,   644,   644,   577,   467,   797,   580,   581,   644,
      89,    94,    93,    92,   587,    98,    86,   590,   709,    94,
     709,    94,    94,    98,    91,    98,    94,    94,    89,    89,
     676,    92,    92,     4,    92,   709,    94,    94,   780,   480,
     481,   482,   891,    94,   893,    94,   619,   709,    94,   490,
     623,    94,   709,    21,    22,    86,   709,   709,    91,    92,
     633,   634,   635,     3,     4,    94,   709,   709,   709,    94,
     823,    93,    94,     3,   709,     5,   517,    94,   540,    93,
      94,   543,     4,     5,   261,   262,   275,   276,    94,   551,
     531,    94,    94,   784,   535,   784,    86,    86,    62,    94,
      86,    31,    32,    33,    34,     4,   797,    86,   797,    25,
     784,    35,     3,    65,    86,     4,   557,   558,    94,   765,
     582,    94,   784,   797,   586,    86,    86,   784,    86,    98,
      42,   784,   784,   706,   707,   797,    86,     8,    94,    94,
     797,   784,   784,   784,   797,   797,     4,     4,    87,   784,
      21,    22,    82,    83,   797,   797,   797,    92,    87,     4,
      86,     4,   797,     4,    87,    24,   628,    87,   630,   742,
       4,     4,    42,   746,     4,   637,   822,   618,    86,     5,
       4,   622,   644,     5,   830,     6,   928,    42,   650,    86,
      86,   632,   654,   655,    86,   636,    72,    87,   660,    86,
     662,    72,    73,    74,    75,    76,    77,    78,    79,    80,
      81,    94,    94,    94,    92,    90,   789,    86,    92,    90,
     793,    87,   663,    86,    86,    93,    86,    94,   690,    94,
     671,   672,   694,    86,    43,    87,    47,     4,    87,   701,
     702,   703,    92,    87,    15,    87,   687,   709,    94,    87,
       4,    91,    14,     4,   827,    72,    73,    74,    75,    76,
      77,    78,    79,    80,    81,    94,    94,   708,     4,    94,
      26,    87,     4,    47,    94,    94,   849,    49,   851,     3,
       4,     5,    94,     7,     8,     9,   859,    25,    94,    29,
       4,    94,    57,    87,    60,    94,     4,    94,    68,    87,
      87,    87,    87,    87,    28,     4,    28,    31,    32,    33,
      34,    94,   885,    37,    38,    94,    40,    41,    87,    87,
      23,    94,   784,    87,    87,     4,    47,    25,     3,     3,
      72,    86,   794,   795,    94,   797,    94,    61,   779,    63,
      93,    65,    94,     4,    94,    94,    94,    94,     4,     4,
     812,     4,    14,   815,    87,    94,   929,    94,    42,    83,
      94,    47,    86,    94,    88,    89,    90,    94,    94,    94,
      94,   944,    57,    66,    98,    94,    94,     3,     4,     5,
       4,     7,     8,     9,     4,    94,   959,     4,    94,     4,
      94,    98,    28,   855,   856,    25,    25,   970,    39,    94,
      94,    53,    28,    94,    94,    31,    32,    33,    34,    72,
     872,    37,    38,    94,    40,    41,    94,    43,    94,    53,
      57,    94,    94,    94,    94,    94,    94,    94,    94,   891,
      94,   893,    67,   874,    94,    61,   898,    63,    66,    65,
       3,     4,     5,    94,     7,     8,     9,    94,   889,    94,
      94,    94,     4,    86,   916,    86,     4,    83,     4,     4,
      86,     4,    88,    23,    90,    28,    87,    94,    31,    32,
      33,    34,    98,    23,    37,    38,    94,    40,    41,     5,
      94,    94,    94,    94,   946,    94,    94,    94,    94,    94,
      94,    93,     4,    94,    94,   957,    94,    94,    61,    94,
      63,    94,    65,    94,    94,    94,    53,    87,     4,   971,
       4,    53,    94,     3,     4,     5,   978,     7,     8,     9,
      83,     4,    94,    86,    94,    88,    94,    90,    62,    94,
       4,    94,     4,    94,     4,    98,    94,    94,    28,    94,
      94,    31,    32,    33,    34,    94,     4,    37,    38,    62,
      40,    41,     3,     4,     5,    94,     7,     8,     9,     4,
       4,    94,    94,    94,    94,     4,    94,     4,     4,    94,
      94,    61,     4,    63,    94,    65,    94,    28,    94,     4,
      31,    32,    33,    34,     4,     4,    37,    38,    94,    40,
      41,    94,    94,    83,   169,   148,    86,   108,    88,   894,
      90,   157,   259,    92,   258,   428,   470,    -1,    98,   297,
      61,    -1,    63,   523,    65,     3,     4,     5,    -1,     7,
       8,     9,   345,   273,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    83,    -1,    -1,    86,    -1,    88,    -1,    90,
      28,    -1,    -1,    31,    32,    33,    34,    98,    -1,    37,
      -1,    -1,    40,    41,     3,     4,     5,    -1,     7,     8,
       9,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    61,    -1,    63,    -1,    65,    -1,    28,
      -1,    -1,    31,    32,    33,    34,    -1,    -1,    -1,    -1,
      -1,    40,    41,    -1,    -1,    83,    -1,    -1,    86,    -1,
      88,    -1,    90,    -1,    -1,    -1,     4,    -1,    -1,     7,
      98,    -1,    61,    -1,    63,    -1,    65,     3,     4,     5,
      -1,     7,    -1,     9,    -1,    23,    -1,    -1,    -1,    -1,
      28,    -1,    30,    -1,    83,    -1,    -1,    86,    -1,    88,
      38,    90,    28,    -1,    -1,    31,    32,    33,    34,    98,
      -1,    -1,    -1,    51,    52,    -1,    54,    55,    56,    -1,
      -1,    -1,    -1,    -1,    62,    63,    -1,    65,    -1,    -1,
      -1,    69,    70,    -1,    -1,    61,    -1,    63,    -1,    65,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,     4,     5,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    94,    -1,    15,    16,
      86,    -1,    88,    -1,    90,    -1,    23,    -1,    25,    26,
      -1,    28,    98,    30,    31,    32,    33,    34,    35,    36,
      37,    38,    39,    40,    41,    42,    43,    44,    45,    46,
      47,    48,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    -1,    60,    61,    62,    63,    64,    65,    66,
      67,    68,    69,    70,    71,    -1,    -1,     4,     5,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,
      -1,    -1,    -1,    -1,    91,    -1,    23,    94,    25,    26,
      -1,    28,    -1,    30,    31,    32,    33,    34,    35,    36,
      37,    38,    39,    40,    41,    42,    43,    44,    45,    46,
      47,    48,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    -1,    60,    61,    62,    63,    64,    65,    66,
      67,    68,    69,    70,    71,    -1,    -1,     4,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,
      -1,    -1,    -1,    -1,    -1,    -1,    23,    94,    25,    26,
      -1,    28,    -1,    30,    31,    32,    33,    34,    35,    36,
      37,    38,    39,    40,    41,    42,    43,    44,    45,    46,
      47,    48,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    -1,    60,    61,    62,    63,    64,    65,    66,
      67,    68,    69,    70,    71,     4,    -1,    -1,     7,    -1,
      -1,    10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,
      -1,    30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,
      39,    -1,    -1,    42,    -1,    -1,    45,    46,    -1,    -1,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      59,    60,    -1,    62,    63,    -1,    65,    66,    67,    68,
      69,    70,    71,    -1,     4,    -1,    -1,     7,    -1,    -1,
      10,    11,    12,    13,    -1,    -1,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    94,    26,    -1,    28,    -1,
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
      10,    -1,    -1,    -1,    -1,    -1,    16,    -1,    -1,    -1,
      -1,    -1,    -1,    23,    -1,    -1,    94,    -1,    28,    -1,
      30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    39,
      -1,    -1,    42,    -1,    -1,    45,    -1,    -1,    -1,    49,
      50,    51,    52,    53,    54,    55,    56,    57,    58,    59,
      60,     4,    62,    63,     7,    65,    66,    67,    68,    69,
      70,    71,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      23,     4,    -1,    -1,     7,    28,    -1,    30,    -1,    -1,
      -1,    -1,    -1,    -1,    94,    38,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    28,    -1,    30,    51,    52,
      -1,    54,    55,    56,    -1,    38,    -1,    -1,    -1,    62,
      63,    -1,    65,    -1,    -1,    -1,    69,    70,    51,    52,
      -1,    54,    55,    56,     4,    -1,    -1,     7,    -1,    62,
      63,    -1,    65,    -1,    -1,    -1,    69,    70,    -1,    -1,
      -1,    94,    -1,    -1,    -1,    -1,    -1,    -1,    28,    -1,
      30,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    38,    -1,
      -1,    94,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    51,    52,    -1,    54,    55,    56,    -1,    -1,    -1,
      -1,    -1,    62,    63,    -1,    65,    -1,    -1,    -1,    69,
      70,     4,     5,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    15,    16,    -1,    -1,    -1,    -1,    -1,    -1,
      23,    -1,    25,    26,    94,    28,    -1,    30,    31,    32,
      33,    34,    35,    36,    37,    38,    39,    40,    41,    42,
      43,    44,    45,    46,    47,    48,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    -1,    60,    61,    62,
      63,    64,    65,    66,    67,    68,    69,    70,    71,     4,
       5,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      15,    16,    -1,    -1,    87,    -1,    -1,    -1,    23,    -1,
      25,    26,    -1,    28,    -1,    30,    31,    32,    33,    34,
      35,    36,    37,    38,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    -1,    60,    61,    62,    63,    64,
      65,    66,    67,    68,    69,    70,    71,     4,     5,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,
      -1,    -1,    87,    -1,    -1,    -1,    23,    -1,    25,    26,
      -1,    28,    -1,    30,    31,    32,    33,    34,    35,    36,
      37,    38,    39,    40,    41,    42,    43,    44,    45,    46,
      47,    48,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    -1,    60,    61,    62,    63,    64,    65,    66,
      67,    68,    69,    70,    71,     4,     5,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,
      87,    -1,    -1,    -1,    23,    -1,    25,    26,    -1,    28,
      -1,    30,    31,    32,    33,    34,    35,    36,    37,    38,
      39,    40,    41,    42,    43,    44,    45,    46,    47,    48,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      -1,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,     4,     5,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    15,    16,    -1,    -1,    87,    -1,
      -1,    -1,    23,    -1,    25,    26,    -1,    28,    -1,    30,
      31,    32,    33,    34,    35,    36,    37,    38,    39,    40,
      41,    42,    43,    44,    45,    46,    47,    48,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    -1,    60,
      61,    62,    63,    64,    65,    66,    67,    68,    69,    70,
      71,     4,     5,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    15,    16,    -1,    -1,    87,    -1,    -1,    -1,
      23,    -1,    25,    26,    -1,    28,    -1,    30,    31,    32,
      33,    34,    35,    36,    37,    38,    39,    40,    41,    42,
      43,    44,    45,    46,    47,    48,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    -1,    60,    61,    62,
      63,    64,    65,    66,    67,    68,    69,    70,    71,     4,
      -1,    -1,     7,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      15,    16,    -1,    -1,    87,    -1,    -1,    -1,    23,    -1,
      25,    26,    -1,    28,    -1,    30,    31,    32,    33,    34,
      35,    36,    37,    38,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    -1,    60,    61,    62,    63,    64,
      65,    66,    67,    68,    69,    70,    71,     4,    -1,    -1,
       7,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    15,    16,
      -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,    25,    26,
      -1,    28,    -1,    30,    31,    32,    33,    34,    35,    36,
      37,    38,    39,    40,    41,    42,    43,    44,    45,    46,
      47,    48,    49,    50,    51,    52,    53,    54,    55,    56,
      57,    58,    -1,    60,    61,    62,    63,    64,    65,    66,
      67,    68,    69,    70,    71,     4,    -1,    -1,     7,    -1,
      -1,    -1,    -1,    -1,    -1,    -1,    15,    16,    -1,    -1,
      -1,    -1,    -1,    -1,    23,    -1,    25,    26,    -1,    28,
      -1,    30,    31,    32,    33,    34,    35,    36,    37,    38,
      39,    40,    41,    42,    43,    44,    45,    46,    47,    48,
      49,    50,    51,    52,    53,    54,    55,    56,    57,    58,
      -1,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,     4,     5,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    15,    16,    -1,    -1,    -1,    -1,
      -1,    -1,    23,    -1,    25,    26,    -1,    28,    -1,    30,
      31,    32,    33,    34,    35,    36,    37,    38,    39,    40,
      41,    42,    43,    44,    45,    46,    47,    48,    49,    50,
      51,    52,    53,    54,    55,    56,    57,    58,    -1,    60,
      61,    62,    63,    64,    65,    66,    67,    68,    69,    70,
      71,     4,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      -1,    -1,    15,    16,    -1,    -1,    -1,    -1,    -1,    -1,
      23,    -1,    25,    26,    -1,    28,    -1,    30,    31,    32,
      33,    34,    35,    36,    37,    38,    39,    40,    41,    42,
      43,    44,    45,    46,    47,    48,    49,    50,    51,    52,
      53,    54,    55,    56,    57,    58,    -1,    60,    61,    62,
      63,    64,    65,    66,    67,    68,    69,    70,    71,     4,
      -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      15,    16,    -1,    -1,    -1,    -1,    -1,    -1,    23,    -1,
      25,    26,    -1,    28,    -1,    30,    31,    32,    33,    34,
      35,    36,    37,    38,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    53,    54,
      55,    56,    57,    58,    -1,    60,    61,    62,    63,    64,
      65,    66,    67,    68,    69,    70,    71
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
     138,   141,   142,   150,   151,   152,   153,   154,   155,   156,
     157,   158,   159,     4,    86,    86,     4,     4,     4,     4,
       3,     4,     5,     7,     8,     9,    31,    32,    33,    34,
      37,    38,    40,    41,    61,    65,    83,    86,    88,    90,
      98,   107,   163,   164,   165,   166,   167,   168,   169,   170,
     171,   172,   173,   175,   176,   179,    43,   163,   163,     4,
       4,    48,    94,   163,   163,     4,     4,     4,     7,   163,
     107,   107,     4,    86,   107,   134,   149,   163,    46,    61,
       4,    65,    98,   163,     4,    28,    43,    63,   110,   111,
     129,     4,     4,     4,     5,     4,     5,    66,    94,     8,
      17,    18,    19,    20,    72,    88,    90,    98,   105,   108,
      93,    94,    94,    94,    94,    94,    94,    94,    94,    94,
      94,    94,    94,    94,    86,   163,   180,   181,   180,    86,
      86,    62,    94,     4,    86,   172,   167,   163,   173,     4,
      86,   172,   163,   191,   191,     4,    15,    16,    23,    25,
      26,    28,    30,    31,    32,    33,    34,    35,    36,    37,
      38,    39,    40,    41,    42,    43,    44,    45,    46,    47,
      48,    49,    50,    51,    52,    53,    54,    55,    56,    57,
      58,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,   188,    86,    98,   177,    25,    23,    36,
      35,    21,    22,    72,    73,    74,    75,    76,    77,    78,
      79,    80,    81,   108,   174,    82,    83,    84,    85,    88,
      95,    98,     3,    65,    86,    47,    72,    92,    93,     4,
     101,    94,    94,    86,    86,    86,   134,    92,    94,    98,
     163,    94,     4,    30,    55,    64,    55,    64,     4,    86,
     111,    42,    86,    94,     4,    15,     4,   129,   163,   163,
     109,     4,     7,   188,   163,    72,   105,     4,   104,     4,
       5,    87,   186,   188,   189,    87,    92,    87,    87,   189,
      87,   189,     4,   139,   180,    39,    86,    87,    87,    89,
      94,   163,   182,    91,   189,   180,     7,   188,     4,    94,
     103,   107,   112,   113,   128,   151,   152,   153,   155,   156,
     157,   158,   162,   165,   166,   167,   170,   170,   174,   169,
     171,   171,   172,   172,   163,   187,   188,     4,     7,   188,
       4,   163,   163,   163,   163,     4,   104,    47,    92,    93,
      46,   101,    24,   120,     4,   183,   185,   183,   134,    87,
     149,   101,     4,    42,   101,     4,    63,     4,    63,    86,
     183,     4,   130,   183,   101,     5,     4,     5,    42,    89,
      92,     6,    86,    86,   163,   163,    86,    72,    86,    94,
      72,    93,    87,    92,   163,    94,    87,    94,    87,    94,
      98,    28,    53,    94,   124,   140,   188,    87,   176,   180,
      92,   191,   191,    87,    86,    86,   178,   101,    93,    94,
      26,   169,    89,    92,    91,    92,    86,    86,    87,    94,
      43,    47,    47,    92,   163,     4,   104,   163,    28,   163,
      24,    27,   121,    72,    93,    87,    92,    87,    87,    94,
      28,   163,    28,   180,    87,    94,    87,    28,    15,   130,
     181,    91,   180,   180,     3,     4,   163,     4,   190,   137,
     163,   163,    94,   191,   144,    43,    94,    94,    14,     4,
       4,    72,    86,    93,    87,   191,    89,    91,   180,   180,
      26,    28,   160,    26,   161,   164,   181,   188,   180,   180,
      94,   101,   163,   163,   163,     4,    94,    47,    47,    92,
      94,    49,    25,   163,    94,    29,     3,     5,    31,    32,
      33,    34,    82,    83,   184,   104,    93,    94,     4,    93,
      94,    94,   101,    57,    60,    87,   101,    94,    68,     4,
      94,    89,    87,    87,    87,    87,   163,    87,   146,   136,
       4,   186,     4,    28,    62,    94,   145,     4,   144,    28,
      94,    94,   163,   190,   104,   163,    87,    87,    23,    94,
     162,    23,    23,    94,   162,    89,    87,    87,   101,    28,
      63,   115,    44,    94,    94,    94,    47,   101,   163,   163,
       4,    94,    94,    25,   122,    94,     3,     3,    72,   104,
     101,    72,    93,   104,   101,   101,    28,    94,    94,    28,
     101,    94,   101,    93,     4,    28,    62,    94,   147,   146,
      86,    72,    93,     4,     5,    43,    86,    94,     4,     4,
       4,   143,    28,     4,    14,    94,    87,    72,    94,   163,
     101,    94,    94,   163,   101,    94,    28,    42,    94,   107,
     163,   101,   101,   101,   163,   115,    94,    94,    47,   122,
      94,    16,    94,   103,   112,   113,   114,   116,   117,   118,
     119,   123,   124,   125,   126,   127,   128,   131,   132,   133,
     142,   150,   151,   152,   153,   154,   155,   156,   157,   158,
     159,   184,    94,    28,   184,   104,    94,    28,    28,    57,
      66,    28,    28,   163,     4,     5,   148,     4,     4,    28,
     190,   163,   163,     5,    43,    86,    94,    94,     4,    87,
     189,   144,    94,    98,    94,    98,     4,    94,    28,    72,
      93,   163,    25,    28,    25,    28,    39,    94,    94,    94,
     115,   115,   115,    94,   101,   101,   163,   122,    94,    94,
      94,    94,    94,    94,    94,    94,    94,    94,    94,    94,
      94,    94,   101,    53,    72,   101,    53,    57,    94,    94,
      67,    66,    86,    86,    92,    94,    94,    94,     4,    87,
      86,    94,     4,    87,   189,   144,   144,   143,    94,    87,
      28,     4,   144,     4,    94,     4,   163,   104,    94,    94,
      23,    94,   162,    23,    94,   101,   101,   115,   115,    94,
      28,    94,   184,    28,    94,    94,    94,    94,    87,   189,
     183,     5,   101,    94,    93,   189,   144,   143,    94,    87,
      28,    28,    94,    94,     4,    94,    28,    94,    94,    72,
      94,   101,    94,   101,    94,    94,   115,   115,   101,    53,
      53,    94,    87,    87,    28,   163,    87,    28,    94,    43,
      94,     4,     4,   144,   144,    94,   101,     4,   163,   160,
     160,   161,   115,    94,    94,   146,    94,     4,    93,    94,
      62,    94,     4,   144,     4,    94,    94,    28,    28,    28,
      94,    94,    28,   146,    94,   104,   101,    94,   144,    94,
      28,   143,     4,     4,    62,     4,    28,   101,     4,    94,
      28,    28,     4,    94,    94,    94,    94,    94,     4,    28,
      94,   101,     4,     4,    94,   144,    94,     4,   101,    28,
      94,    94,    28,    94,    28,     4,     4,     4,    94,    94,
      94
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
     141,   142,   142,   142,   143,   143,   144,   144,   144,   145,
     145,   145,   145,   145,   145,   145,   145,   145,   145,   145,
     145,   145,   146,   146,   146,   147,   147,   147,   147,   147,
     147,   147,   147,   148,   148,   149,   149,   150,   151,   151,
     151,   151,   151,   151,   151,   151,   152,   153,   153,   154,
     155,   156,   157,   157,   158,   158,   159,   159,   160,   160,
     160,   160,   161,   161,   161,   161,   161,   162,   162,   162,
     162,   162,   162,   162,   162,   162,   162,   162,   163,   163,
     164,   164,   165,   165,   166,   166,   167,   167,   168,   168,
     168,   169,   169,   169,   170,   170,   170,   171,   171,   171,
     172,   172,   172,   172,   172,   172,   173,   173,   173,   173,
     173,   173,   173,   174,   174,   174,   174,   174,   174,   174,
     174,   174,   174,   175,   175,   175,   175,   175,   175,   175,
     175,   175,   175,   175,   175,   175,   175,   175,   175,   175,
     176,   176,   177,   177,   177,   177,   178,   178,   179,   179,
     180,   180,   181,   181,   182,   182,   183,   183,   184,   184,
     184,   184,   184,   184,   184,   184,   185,   185,   185,   185,
     185,   185,   185,   185,   186,   186,   187,   187,   188,   188,
     188,   188,   188,   188,   188,   188,   188,   188,   188,   188,
     188,   188,   188,   188,   188,   188,   188,   188,   188,   188,
     188,   188,   188,   188,   188,   188,   188,   188,   188,   188,
     188,   188,   188,   188,   188,   188,   188,   188,   188,   188,
     188,   188,   188,   188,   188,   188,   189,   189,   189,   189,
     189,   189,   190,   190,   191,   191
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
      11,    10,     9,    13,     1,     3,     0,     2,     2,     4,
       6,     5,     6,     9,     7,     8,    11,     7,     9,    10,
      13,     9,     0,     2,     2,     3,    10,    12,    11,    13,
      10,     9,     7,     1,     3,     1,     3,     7,     4,     4,
       3,     4,     4,     3,     3,     3,     2,     1,     2,     2,
       2,     2,     1,     2,     1,     2,     6,     6,     3,     3,
       6,     7,     0,     3,     6,     7,     7,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     2,
       1,     5,     1,     3,     1,     3,     1,     2,     1,     3,
       4,     1,     3,     3,     1,     3,     3,     1,     3,     3,
       1,     2,     2,     2,     4,     5,     1,     4,     6,     3,
       4,     6,     6,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     2,     1,     3,     1,     1,     2,
       4,     1,     1,     1,     1,     1,     3,     3,     5,     1,
       3,     5,     0,     3,     3,     5,     0,     3,     2,     3,
       0,     1,     1,     3,     1,     4,     0,     1,     1,     2,
       2,     1,     1,     1,     1,     1,     1,     3,     3,     3,
       5,     5,     7,     5,     1,     1,     1,     3,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     1,     1,     1,     1,     3,     3,     6,     6,
       6,     9,     1,     2,     0,     2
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
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3726 "src/parser.tab.c"
        break;

    case YYSYMBOL_STRING: /* STRING  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3732 "src/parser.tab.c"
        break;

    case YYSYMBOL_LENS_CONTENT: /* LENS_CONTENT  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3738 "src/parser.tab.c"
        break;

    case YYSYMBOL_QUALIFIED_IDENT: /* QUALIFIED_IDENT  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3744 "src/parser.tab.c"
        break;

    case YYSYMBOL_MODIFIER_PREFIX: /* MODIFIER_PREFIX  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3750 "src/parser.tab.c"
        break;

    case YYSYMBOL_MODIFIER_VALUE: /* MODIFIER_VALUE  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3756 "src/parser.tab.c"
        break;

    case YYSYMBOL_SQL_TEXT: /* SQL_TEXT  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3762 "src/parser.tab.c"
        break;

    case YYSYMBOL_program: /* program  */
#line 1232 "src/parser.y"
            { (void) ((*yyvaluep).stmt_list); }
#line 3768 "src/parser.tab.c"
        break;

    case YYSYMBOL_statement_list: /* statement_list  */
#line 1165 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3774 "src/parser.tab.c"
        break;

    case YYSYMBOL_statement: /* statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3780 "src/parser.tab.c"
        break;

    case YYSYMBOL_assignment: /* assignment  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3786 "src/parser.tab.c"
        break;

    case YYSYMBOL_type_lock: /* type_lock  */
#line 1220 "src/parser.y"
            { ast_type_lock_free(((*yyvaluep).type_lock)); }
#line 3792 "src/parser.tab.c"
        break;

    case YYSYMBOL_lvalue: /* lvalue  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 3798 "src/parser.tab.c"
        break;

    case YYSYMBOL_variable_name: /* variable_name  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3804 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_lens: /* comparison_lens  */
#line 1214 "src/parser.y"
            { ast_free_modifier_use(((*yyvaluep).modifier)); }
#line 3810 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_name: /* modifier_name  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3816 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_word: /* modifier_word  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3822 "src/parser.tab.c"
        break;

    case YYSYMBOL_print_statement: /* print_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3828 "src/parser.tab.c"
        break;

    case YYSYMBOL_call_statement: /* call_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3834 "src/parser.tab.c"
        break;

    case YYSYMBOL_with_lock_statement: /* with_lock_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3840 "src/parser.tab.c"
        break;

    case YYSYMBOL_for_end: /* for_end  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3846 "src/parser.tab.c"
        break;

    case YYSYMBOL_for_each_statement: /* for_each_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3852 "src/parser.tab.c"
        break;

    case YYSYMBOL_do_loop_statement: /* do_loop_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3858 "src/parser.tab.c"
        break;

    case YYSYMBOL_while_statement: /* while_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3864 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_statement: /* consider_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3870 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_branch_list: /* consider_branch_list  */
#line 1212 "src/parser.y"
            { ast_free_consider_branch_list(((*yyvaluep).consider_branch_list)); }
#line 3876 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_else_opt: /* consider_else_opt  */
#line 1165 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3882 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_statement_list: /* consider_statement_list  */
#line 1165 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 3888 "src/parser.tab.c"
        break;

    case YYSYMBOL_consider_body_statement: /* consider_body_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3894 "src/parser.tab.c"
        break;

    case YYSYMBOL_function_statement: /* function_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3900 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_statement: /* modifier_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3906 "src/parser.tab.c"
        break;

    case YYSYMBOL_program_statement: /* program_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3912 "src/parser.tab.c"
        break;

    case YYSYMBOL_library_statement: /* library_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3918 "src/parser.tab.c"
        break;

    case YYSYMBOL_use_statement: /* use_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3924 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_signature: /* modifier_signature  */
#line 1215 "src/parser.y"
            { ast_free_modifier_signature(((*yyvaluep).modifier_signature)); }
#line 3930 "src/parser.tab.c"
        break;

    case YYSYMBOL_modifier_context: /* modifier_context  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 3936 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_statement: /* watch_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3942 "src/parser.tab.c"
        break;

    case YYSYMBOL_unwatch_statement: /* unwatch_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3948 "src/parser.tab.c"
        break;

    case YYSYMBOL_wait_statement: /* wait_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3954 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_target_list: /* watch_target_list  */
#line 1213 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 3960 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_statement: /* server_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3966 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_block: /* shape_block  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3972 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_body: /* shape_body  */
#line 1222 "src/parser.y"
            { ast_free_shape_body(((*yyvaluep).shape_body)); }
#line 3978 "src/parser.tab.c"
        break;

    case YYSYMBOL_shape_field: /* shape_field  */
#line 1221 "src/parser.y"
            { ast_free_shape_field(((*yyvaluep).shape_field)); }
#line 3984 "src/parser.tab.c"
        break;

    case YYSYMBOL_gsql_block: /* gsql_block  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3990 "src/parser.tab.c"
        break;

    case YYSYMBOL_window_block: /* window_block  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 3996 "src/parser.tab.c"
        break;

    case YYSYMBOL_window_subject: /* window_subject  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4002 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_item_list: /* server_item_list  */
#line 1219 "src/parser.y"
            { ast_free_server_item_list(((*yyvaluep).server_item_list)); }
#line 4008 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_item: /* server_item  */
#line 1218 "src/parser.y"
            { AstServerItemList one = ast_server_item_list_append(ast_server_item_list_empty(), ((*yyvaluep).server_item)); ast_free_server_item_list(one); }
#line 4014 "src/parser.tab.c"
        break;

    case YYSYMBOL_server_string_list: /* server_string_list  */
#line 1213 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4020 "src/parser.tab.c"
        break;

    case YYSYMBOL_watch_target_path: /* watch_target_path  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4026 "src/parser.tab.c"
        break;

    case YYSYMBOL_without_watchers_statement: /* without_watchers_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4032 "src/parser.tab.c"
        break;

    case YYSYMBOL_on_error_statement: /* on_error_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4038 "src/parser.tab.c"
        break;

    case YYSYMBOL_error_statement: /* error_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4044 "src/parser.tab.c"
        break;

    case YYSYMBOL_return_statement: /* return_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4050 "src/parser.tab.c"
        break;

    case YYSYMBOL_label_statement: /* label_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4056 "src/parser.tab.c"
        break;

    case YYSYMBOL_goto_statement: /* goto_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4062 "src/parser.tab.c"
        break;

    case YYSYMBOL_gosub_statement: /* gosub_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4068 "src/parser.tab.c"
        break;

    case YYSYMBOL_break_statement: /* break_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4074 "src/parser.tab.c"
        break;

    case YYSYMBOL_continue_statement: /* continue_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4080 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_statement: /* if_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4086 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_block_tail: /* if_block_tail  */
#line 1165 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 4092 "src/parser.tab.c"
        break;

    case YYSYMBOL_if_inline_tail: /* if_inline_tail  */
#line 1165 "src/parser.y"
            { ast_free_program(((*yyvaluep).stmt_list)); }
#line 4098 "src/parser.tab.c"
        break;

    case YYSYMBOL_inline_statement: /* inline_statement  */
#line 1209 "src/parser.y"
            { ast_free_stmt(((*yyvaluep).stmt)); }
#line 4104 "src/parser.tab.c"
        break;

    case YYSYMBOL_expression: /* expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4110 "src/parser.tab.c"
        break;

    case YYSYMBOL_conditional_expression: /* conditional_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4116 "src/parser.tab.c"
        break;

    case YYSYMBOL_or_expression: /* or_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4122 "src/parser.tab.c"
        break;

    case YYSYMBOL_and_expression: /* and_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4128 "src/parser.tab.c"
        break;

    case YYSYMBOL_not_expression: /* not_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4134 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_expression: /* comparison_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4140 "src/parser.tab.c"
        break;

    case YYSYMBOL_set_expression: /* set_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4146 "src/parser.tab.c"
        break;

    case YYSYMBOL_additive_expression: /* additive_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4152 "src/parser.tab.c"
        break;

    case YYSYMBOL_multiplicative_expression: /* multiplicative_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4158 "src/parser.tab.c"
        break;

    case YYSYMBOL_unary_expression: /* unary_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4164 "src/parser.tab.c"
        break;

    case YYSYMBOL_postfix_expression: /* postfix_expression  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4170 "src/parser.tab.c"
        break;

    case YYSYMBOL_comparison_operator: /* comparison_operator  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4176 "src/parser.tab.c"
        break;

    case YYSYMBOL_primary: /* primary  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4182 "src/parser.tab.c"
        break;

    case YYSYMBOL_record_literal: /* record_literal  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4188 "src/parser.tab.c"
        break;

    case YYSYMBOL_ident_suffix: /* ident_suffix  */
#line 1216 "src/parser.y"
            { free(((*yyvaluep).ident_suffix).name); ast_free_expr_list(((*yyvaluep).ident_suffix).args); }
#line 4194 "src/parser.tab.c"
        break;

    case YYSYMBOL_ident_dot_suffix: /* ident_dot_suffix  */
#line 1216 "src/parser.y"
            { free(((*yyvaluep).ident_suffix).name); ast_free_expr_list(((*yyvaluep).ident_suffix).args); }
#line 4200 "src/parser.tab.c"
        break;

    case YYSYMBOL_argument_list_opt: /* argument_list_opt  */
#line 1210 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4206 "src/parser.tab.c"
        break;

    case YYSYMBOL_argument_list: /* argument_list  */
#line 1210 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4212 "src/parser.tab.c"
        break;

    case YYSYMBOL_array_argument_list: /* array_argument_list  */
#line 1210 "src/parser.y"
            { ast_free_expr_list(((*yyvaluep).expr_list)); }
#line 4218 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_list_opt: /* parameter_list_opt  */
#line 1213 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4224 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_default: /* parameter_default  */
#line 1208 "src/parser.y"
            { ast_free_expr(((*yyvaluep).expr)); }
#line 4230 "src/parser.tab.c"
        break;

    case YYSYMBOL_parameter_list: /* parameter_list  */
#line 1213 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4236 "src/parser.tab.c"
        break;

    case YYSYMBOL_field_name: /* field_name  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4242 "src/parser.tab.c"
        break;

    case YYSYMBOL_projection_names: /* projection_names  */
#line 1213 "src/parser.y"
            { ast_free_name_list(((*yyvaluep).name_list)); }
#line 4248 "src/parser.tab.c"
        break;

    case YYSYMBOL_dot_field_name: /* dot_field_name  */
#line 1207 "src/parser.y"
            { free(((*yyvaluep).text)); }
#line 4254 "src/parser.tab.c"
        break;

    case YYSYMBOL_record_field_list: /* record_field_list  */
#line 1211 "src/parser.y"
            { ast_free_record_field_list(((*yyvaluep).record_field_list)); }
#line 4260 "src/parser.tab.c"
        break;

    case YYSYMBOL_field_policy: /* field_policy  */
#line 1217 "src/parser.y"
            { ast_free_expr(((*yyvaluep).field_policy).reset_expr); }
#line 4266 "src/parser.tab.c"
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
#line 833 "src/parser.y"
{ (void)yynerrs; }

#line 4366 "src/parser.tab.c"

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
#line 1237 "src/parser.y"
                     { ctx->parsed_program = (yyvsp[0].stmt_list); (yyval.stmt_list) = (yyvsp[0].stmt_list); }
#line 4579 "src/parser.tab.c"
    break;

  case 3: /* statement_list: %empty  */
#line 1241 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 4585 "src/parser.tab.c"
    break;

  case 4: /* statement_list: statement_list NEWLINE  */
#line 1242 "src/parser.y"
                             { (yyval.stmt_list) = (yyvsp[-1].stmt_list); }
#line 4591 "src/parser.tab.c"
    break;

  case 5: /* statement_list: statement_list statement  */
#line 1243 "src/parser.y"
                               { (yyval.stmt_list) = ast_stmt_list_append((yyvsp[-1].stmt_list), (yyvsp[0].stmt)); }
#line 4597 "src/parser.tab.c"
    break;

  case 6: /* statement: assignment NEWLINE  */
#line 1247 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4603 "src/parser.tab.c"
    break;

  case 7: /* statement: print_statement NEWLINE  */
#line 1248 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4609 "src/parser.tab.c"
    break;

  case 8: /* statement: call_statement NEWLINE  */
#line 1249 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4615 "src/parser.tab.c"
    break;

  case 9: /* statement: with_lock_statement  */
#line 1250 "src/parser.y"
                          { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4621 "src/parser.tab.c"
    break;

  case 10: /* statement: window_block  */
#line 1251 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4627 "src/parser.tab.c"
    break;

  case 11: /* statement: gsql_block  */
#line 1252 "src/parser.y"
                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4633 "src/parser.tab.c"
    break;

  case 12: /* statement: shape_block  */
#line 1253 "src/parser.y"
                  { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4639 "src/parser.tab.c"
    break;

  case 13: /* statement: for_each_statement  */
#line 1254 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4645 "src/parser.tab.c"
    break;

  case 14: /* statement: while_statement  */
#line 1255 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4651 "src/parser.tab.c"
    break;

  case 15: /* statement: do_loop_statement  */
#line 1256 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4657 "src/parser.tab.c"
    break;

  case 16: /* statement: consider_statement  */
#line 1257 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4663 "src/parser.tab.c"
    break;

  case 17: /* statement: function_statement  */
#line 1258 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4669 "src/parser.tab.c"
    break;

  case 18: /* statement: modifier_statement  */
#line 1259 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4675 "src/parser.tab.c"
    break;

  case 19: /* statement: program_statement  */
#line 1260 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4681 "src/parser.tab.c"
    break;

  case 20: /* statement: library_statement  */
#line 1261 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4687 "src/parser.tab.c"
    break;

  case 21: /* statement: use_statement NEWLINE  */
#line 1262 "src/parser.y"
                            { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4693 "src/parser.tab.c"
    break;

  case 22: /* statement: watch_statement  */
#line 1263 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4699 "src/parser.tab.c"
    break;

  case 23: /* statement: server_statement  */
#line 1264 "src/parser.y"
                       { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4705 "src/parser.tab.c"
    break;

  case 24: /* statement: unwatch_statement NEWLINE  */
#line 1265 "src/parser.y"
                                { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4711 "src/parser.tab.c"
    break;

  case 25: /* statement: wait_statement NEWLINE  */
#line 1266 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4717 "src/parser.tab.c"
    break;

  case 26: /* statement: without_watchers_statement  */
#line 1267 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4723 "src/parser.tab.c"
    break;

  case 27: /* statement: on_error_statement NEWLINE  */
#line 1268 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4729 "src/parser.tab.c"
    break;

  case 28: /* statement: error_statement NEWLINE  */
#line 1269 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4735 "src/parser.tab.c"
    break;

  case 29: /* statement: return_statement NEWLINE  */
#line 1270 "src/parser.y"
                               { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4741 "src/parser.tab.c"
    break;

  case 30: /* statement: label_statement NEWLINE  */
#line 1271 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4747 "src/parser.tab.c"
    break;

  case 31: /* statement: goto_statement NEWLINE  */
#line 1272 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4753 "src/parser.tab.c"
    break;

  case 32: /* statement: gosub_statement NEWLINE  */
#line 1273 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4759 "src/parser.tab.c"
    break;

  case 33: /* statement: break_statement NEWLINE  */
#line 1274 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4765 "src/parser.tab.c"
    break;

  case 34: /* statement: continue_statement NEWLINE  */
#line 1275 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 4771 "src/parser.tab.c"
    break;

  case 35: /* statement: if_statement  */
#line 1276 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 4777 "src/parser.tab.c"
    break;

  case 36: /* statement: DIM  */
#line 1282 "src/parser.y"
          {
        (yyval.stmt) = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column,
                            (yylsp[0]).last_line, (yylsp[0]).last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
#line 4790 "src/parser.tab.c"
    break;

  case 37: /* assignment: lvalue OP_EQ expression  */
#line 1293 "src/parser.y"
                              {
        if ((yyvsp[-2].expr)->kind == AST_EXPR_IDENT) {
            bound_note(ctx, (yyvsp[-2].expr)->as.ident, (yylsp[-2]).first_line);
        }
        (yyval.stmt) = ast_assign((yyvsp[-2].expr), ast_modifier_none(), (yyvsp[0].expr));
      }
#line 4801 "src/parser.tab.c"
    break;

  case 38: /* assignment: lvalue compound_op expression  */
#line 1303 "src/parser.y"
                                    { (yyval.stmt) = ast_assign_op((yyvsp[-2].expr), ast_modifier_none(), (yyvsp[0].expr), (yyvsp[-1].op_char)); }
#line 4807 "src/parser.tab.c"
    break;

  case 39: /* assignment: lvalue comparison_lens compound_op expression  */
#line 1304 "src/parser.y"
                                                    {
        if (!is_modifier_target_expr((yyvsp[-3].expr))) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        (yyval.stmt) = ast_assign_op((yyvsp[-3].expr), (yyvsp[-2].modifier), (yyvsp[0].expr), (yyvsp[-1].op_char));
      }
#line 4821 "src/parser.tab.c"
    break;

  case 40: /* assignment: variable_name COLON type_lock OP_EQ expression  */
#line 1320 "src/parser.y"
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
#line 4836 "src/parser.tab.c"
    break;

  case 41: /* assignment: lvalue comparison_lens OP_EQ expression  */
#line 1330 "src/parser.y"
                                              {
        if (!is_modifier_target_expr((yyvsp[-3].expr))) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        (yyval.stmt) = ast_assign((yyvsp[-3].expr), (yyvsp[-2].modifier), (yyvsp[0].expr));
      }
#line 4850 "src/parser.tab.c"
    break;

  case 42: /* type_lock: IDENT  */
#line 1344 "src/parser.y"
            { (yyval.type_lock) = ast_type_lock((yyvsp[0].text), NULL, (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 4856 "src/parser.tab.c"
    break;

  case 43: /* type_lock: IDENT LPAREN IDENT RPAREN  */
#line 1345 "src/parser.y"
                                { (yyval.type_lock) = ast_type_lock((yyvsp[-3].text), (yyvsp[-1].text), (yylsp[-3]).first_line, (yylsp[-3]).first_column); }
#line 4862 "src/parser.tab.c"
    break;

  case 44: /* type_lock: IDENT LPAREN NUMBER RPAREN  */
#line 1348 "src/parser.y"
                                 {
        char digits[64];
        if ((yyvsp[-1].numlit).is_exact && (yyvsp[-1].numlit).exact >= 0) {
            snprintf(digits, sizeof digits, "%lld", (yyvsp[-1].numlit).exact);
        } else {
            snprintf(digits, sizeof digits, "%.17g", (yyvsp[-1].numlit).value);
        }
        (yyval.type_lock) = ast_type_lock((yyvsp[-3].text), kw_name(digits), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
    }
#line 4876 "src/parser.tab.c"
    break;

  case 45: /* compound_op: PLUS_EQ  */
#line 1360 "src/parser.y"
               { (yyval.op_char) = '+'; }
#line 4882 "src/parser.tab.c"
    break;

  case 46: /* compound_op: MINUS_EQ  */
#line 1361 "src/parser.y"
               { (yyval.op_char) = '-'; }
#line 4888 "src/parser.tab.c"
    break;

  case 47: /* compound_op: STAR_EQ  */
#line 1362 "src/parser.y"
               { (yyval.op_char) = '*'; }
#line 4894 "src/parser.tab.c"
    break;

  case 48: /* compound_op: SLASH_EQ  */
#line 1363 "src/parser.y"
               { (yyval.op_char) = '/'; }
#line 4900 "src/parser.tab.c"
    break;

  case 49: /* lvalue: variable_name  */
#line 1367 "src/parser.y"
                                 { (yyval.expr) = expr_at(ast_ident((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 4906 "src/parser.tab.c"
    break;

  case 50: /* lvalue: lvalue LBRACKET expression RBRACKET  */
#line 1368 "src/parser.y"
                                                       { (yyval.expr) = expr_at(ast_index((yyvsp[-3].expr), (yyvsp[-1].expr)), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 4912 "src/parser.tab.c"
    break;

  case 51: /* lvalue: lvalue LBRACKET expression COMMA argument_list RBRACKET  */
#line 1372 "src/parser.y"
                                                                           {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[-3].expr));
        for (size_t i = 0; i < (yyvsp[-1].expr_list).count; i++) {
            items = ast_expr_list_append(items, (yyvsp[-1].expr_list).items[i]);
        }
        free((yyvsp[-1].expr_list).items);
        (yyval.expr) = expr_at(ast_index_list((yyvsp[-5].expr), items), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 4925 "src/parser.tab.c"
    break;

  case 52: /* lvalue: lvalue DOT dot_field_name  */
#line 1380 "src/parser.y"
                                             { (yyval.expr) = expr_at(ast_field((yyvsp[-2].expr), (yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 4931 "src/parser.tab.c"
    break;

  case 53: /* variable_name: IDENT  */
#line 1384 "src/parser.y"
                         { (yyval.text) = (yyvsp[0].text); }
#line 4937 "src/parser.tab.c"
    break;

  case 54: /* variable_name: END  */
#line 1385 "src/parser.y"
                       { (yyval.text) = copy_const("end"); }
#line 4943 "src/parser.tab.c"
    break;

  case 55: /* variable_name: NEXT  */
#line 1386 "src/parser.y"
                        { (yyval.text) = copy_const("next"); }
#line 4949 "src/parser.tab.c"
    break;

  case 56: /* $@1: %empty  */
#line 1397 "src/parser.y"
             { lexer_begin_lens_content(ctx->active_lexer); }
#line 4955 "src/parser.tab.c"
    break;

  case 57: /* comparison_lens: LBRACE $@1 LENS_CONTENT RBRACE  */
#line 1397 "src/parser.y"
                                                                                  {
        (yyval.modifier) = parse_modifier_use((yyvsp[-1].text));
      }
#line 4963 "src/parser.tab.c"
    break;

  case 58: /* comparison_lens: MODIFIER_PREFIX  */
#line 1405 "src/parser.y"
                      { (yyval.modifier) = parse_modifier_use((yyvsp[0].text)); }
#line 4969 "src/parser.tab.c"
    break;

  case 59: /* modifier_name: modifier_word  */
#line 1409 "src/parser.y"
                    { (yyval.text) = (yyvsp[0].text); }
#line 4975 "src/parser.tab.c"
    break;

  case 60: /* modifier_name: modifier_name modifier_word  */
#line 1410 "src/parser.y"
                                  { (yyval.text) = join_words((yyvsp[-1].text), (yyvsp[0].text)); }
#line 4981 "src/parser.tab.c"
    break;

  case 61: /* modifier_word: IDENT  */
#line 1414 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 4987 "src/parser.tab.c"
    break;

  case 62: /* modifier_word: TO  */
#line 1415 "src/parser.y"
         { (yyval.text) = copy_const("to"); }
#line 4993 "src/parser.tab.c"
    break;

  case 63: /* modifier_word: END  */
#line 1416 "src/parser.y"
          { (yyval.text) = copy_const("end"); }
#line 4999 "src/parser.tab.c"
    break;

  case 64: /* modifier_word: NEXT  */
#line 1417 "src/parser.y"
           { (yyval.text) = copy_const("next"); }
#line 5005 "src/parser.tab.c"
    break;

  case 65: /* print_statement: PRINT expression  */
#line 1421 "src/parser.y"
                       { (yyval.stmt) = ast_print((yyvsp[0].expr)); }
#line 5011 "src/parser.tab.c"
    break;

  case 66: /* print_statement: PRINT TO ERROR_VALUE expression  */
#line 1427 "src/parser.y"
                                      { (yyval.stmt) = ast_print_error((yyvsp[0].expr)); }
#line 5017 "src/parser.tab.c"
    break;

  case 67: /* call_statement: IDENT LPAREN argument_list_opt RPAREN  */
#line 1431 "src/parser.y"
                                            { (yyval.stmt) = ast_expr_stmt(ast_call((yyvsp[-3].text), (yyvsp[-1].expr_list))); }
#line 5023 "src/parser.tab.c"
    break;

  case 68: /* call_statement: TRY expression  */
#line 1434 "src/parser.y"
                     { (yyval.stmt) = ast_expr_stmt(expr_at(ast_unary(copy_const("try"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column)); }
#line 5029 "src/parser.tab.c"
    break;

  case 69: /* call_statement: QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 1435 "src/parser.y"
                                                      {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident((yyvsp[-3].text), &library, &name);
        (yyval.stmt) = ast_expr_stmt(ast_qualified_call(library, name, (yyvsp[-1].expr_list)));
      }
#line 5040 "src/parser.tab.c"
    break;

  case 70: /* call_statement: lvalue DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 1441 "src/parser.y"
                                                       {
        /* Bare chained-method-call statement with an lvalue receiver ending in a
         * plain IDENT method (e.g. a[0].show()). */
        (yyval.stmt) = ast_expr_stmt(expr_at(ast_method_call((yyvsp[-5].expr), (yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column));
      }
#line 5050 "src/parser.tab.c"
    break;

  case 71: /* call_statement: lvalue DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 1446 "src/parser.y"
                                                                 {
        /* Bare chained-method-call statement where the lexer folded the trailing
         * `field.method(` into one QUALIFIED_IDENT (e.g. holder.widget.present()). */
        char *field = NULL;
        char *method = NULL;
        split_qualified_ident((yyvsp[-3].text), &field, &method);
        AstExpr *recv = expr_at(ast_field((yyvsp[-5].expr), field), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
        (yyval.stmt) = ast_expr_stmt(expr_at(ast_method_call(recv, method, (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column));
      }
#line 5064 "src/parser.tab.c"
    break;

  case 72: /* call_statement: ERROR_VALUE DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 1455 "src/parser.y"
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
#line 5079 "src/parser.tab.c"
    break;

  case 73: /* with_lock_statement: WITH IDENT LPAREN expression RPAREN NEWLINE statement_list END WITH NEWLINE  */
#line 1468 "src/parser.y"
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
#line 5102 "src/parser.tab.c"
    break;

  case 74: /* for_end: END FOR NEWLINE  */
#line 1497 "src/parser.y"
                                 { (yyval.text) = NULL; }
#line 5108 "src/parser.tab.c"
    break;

  case 75: /* for_end: NEXT NEWLINE  */
#line 1498 "src/parser.y"
                                 { (yyval.text) = NULL; }
#line 5114 "src/parser.tab.c"
    break;

  case 76: /* for_end: NEXT variable_name NEWLINE  */
#line 1499 "src/parser.y"
                                 { (yyval.text) = (yyvsp[-1].text); }
#line 5120 "src/parser.tab.c"
    break;

  case 77: /* for_each_statement: FOR IDENT IN expression NEWLINE statement_list for_end  */
#line 1503 "src/parser.y"
                                                             {
        if (!for_end_matches(ctx, (yyvsp[-5].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-5].text), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5130 "src/parser.tab.c"
    break;

  case 78: /* for_each_statement: FOR EACH IDENT IN expression NEWLINE statement_list for_end  */
#line 1508 "src/parser.y"
                                                                  {
        if (!for_end_matches(ctx, (yyvsp[-5].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-5].text), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5140 "src/parser.tab.c"
    break;

  case 79: /* for_each_statement: FOR IDENT COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1525 "src/parser.y"
                                                                         {
        if (!for_each_index_distinct(ctx, (yyvsp[-7].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5152 "src/parser.tab.c"
    break;

  case 80: /* for_each_statement: FOR EACH IDENT COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1532 "src/parser.y"
                                                                              {
        if (!for_each_index_distinct(ctx, (yyvsp[-7].text), (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        bound_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line);
        (yyval.stmt) = ast_for_each((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5164 "src/parser.tab.c"
    break;

  case 81: /* for_each_statement: FOR IDENT COLON type_lock IN expression NEWLINE statement_list for_end  */
#line 1543 "src/parser.y"
                                                                             {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-7].text), (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                  (yylsp[-5]).last_line, (yylsp[-5]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-7].text), (yyvsp[-5].type_lock), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5178 "src/parser.tab.c"
    break;

  case 82: /* for_each_statement: FOR EACH IDENT COLON type_lock IN expression NEWLINE statement_list for_end  */
#line 1552 "src/parser.y"
                                                                                  {
        size_t before;
        if (!type_lock_check_body(ctx, (yyvsp[-7].text), (yyvsp[-5].type_lock).name, (yyvsp[-5].type_lock).arg, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                  (yylsp[-5]).last_line, (yylsp[-5]).last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        (yyval.stmt) = ast_for_each_locked((yyvsp[-7].text), (yyvsp[-5].type_lock), NULL, (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
        shape_ref_slot(ctx, before, &(yyval.stmt)->as.for_each.lock);
      }
#line 5192 "src/parser.tab.c"
    break;

  case 83: /* for_each_statement: FOR IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1561 "src/parser.y"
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
#line 5208 "src/parser.tab.c"
    break;

  case 84: /* for_each_statement: FOR EACH IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end  */
#line 1572 "src/parser.y"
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
#line 5224 "src/parser.tab.c"
    break;

  case 85: /* for_each_statement: FOR IDENT OP_EQ expression TO expression NEWLINE statement_list for_end  */
#line 1586 "src/parser.y"
                                                                              {
        if (!for_end_matches(ctx, (yyvsp[-7].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-7].text), (yylsp[-7]).first_line);
        (yyval.stmt) = ast_for_range((yyvsp[-7].text), (yyvsp[-5].expr), (yyvsp[-3].expr), NULL, (yyvsp[-1].stmt_list));
      }
#line 5234 "src/parser.tab.c"
    break;

  case 86: /* for_each_statement: FOR IDENT OP_EQ expression TO expression STEP expression NEWLINE statement_list for_end  */
#line 1591 "src/parser.y"
                                                                                              {
        if (!for_end_matches(ctx, (yyvsp[-9].text), (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column)) { GB_REFUSE; }
        bound_note(ctx, (yyvsp[-9].text), (yylsp[-9]).first_line);
        (yyval.stmt) = ast_for_range((yyvsp[-9].text), (yyvsp[-7].expr), (yyvsp[-5].expr), (yyvsp[-3].expr), (yyvsp[-1].stmt_list));
      }
#line 5244 "src/parser.tab.c"
    break;

  case 87: /* do_loop_statement: DO NEWLINE statement_list UNTIL expression NEWLINE  */
#line 1613 "src/parser.y"
                                                         {
        (yyval.stmt) = ast_do_loop((yyvsp[-3].stmt_list), (yyvsp[-1].expr));
      }
#line 5252 "src/parser.tab.c"
    break;

  case 88: /* while_statement: WHILE expression NEWLINE statement_list END WHILE NEWLINE  */
#line 1619 "src/parser.y"
                                                                {
        (yyval.stmt) = ast_while((yyvsp[-5].expr), (yyvsp[-3].stmt_list));
      }
#line 5260 "src/parser.tab.c"
    break;

  case 89: /* consider_statement: CONSIDER expression NEWLINE consider_branch_list consider_else_opt END_CONSIDER NEWLINE  */
#line 1625 "src/parser.y"
                                                                                              {
        (yyval.stmt) = ast_consider((yyvsp[-5].expr), (yyvsp[-3].consider_branch_list), (yyvsp[-2].stmt_list));
      }
#line 5268 "src/parser.tab.c"
    break;

  case 90: /* consider_branch_list: CONSIDER_IF expression THEN NEWLINE consider_statement_list  */
#line 1631 "src/parser.y"
                                                                  {
        (yyval.consider_branch_list) = ast_consider_branch_list_append(ast_consider_branch_list_empty(), (yyvsp[-3].expr), (yyvsp[0].stmt_list));
      }
#line 5276 "src/parser.tab.c"
    break;

  case 91: /* consider_branch_list: consider_branch_list CONSIDER_IF expression THEN NEWLINE consider_statement_list  */
#line 1634 "src/parser.y"
                                                                                       {
        (yyval.consider_branch_list) = ast_consider_branch_list_append((yyvsp[-5].consider_branch_list), (yyvsp[-3].expr), (yyvsp[0].stmt_list));
      }
#line 5284 "src/parser.tab.c"
    break;

  case 92: /* consider_else_opt: %empty  */
#line 1640 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 5290 "src/parser.tab.c"
    break;

  case 93: /* consider_else_opt: CONSIDER_ELSE NEWLINE consider_statement_list  */
#line 1641 "src/parser.y"
                                                    { (yyval.stmt_list) = (yyvsp[0].stmt_list); }
#line 5296 "src/parser.tab.c"
    break;

  case 94: /* consider_statement_list: %empty  */
#line 1645 "src/parser.y"
             { (yyval.stmt_list) = ast_stmt_list_empty(); }
#line 5302 "src/parser.tab.c"
    break;

  case 95: /* consider_statement_list: consider_statement_list NEWLINE  */
#line 1646 "src/parser.y"
                                      { (yyval.stmt_list) = (yyvsp[-1].stmt_list); }
#line 5308 "src/parser.tab.c"
    break;

  case 96: /* consider_statement_list: consider_statement_list consider_body_statement  */
#line 1647 "src/parser.y"
                                                      { (yyval.stmt_list) = ast_stmt_list_append((yyvsp[-1].stmt_list), (yyvsp[0].stmt)); }
#line 5314 "src/parser.tab.c"
    break;

  case 97: /* consider_body_statement: assignment NEWLINE  */
#line 1651 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5320 "src/parser.tab.c"
    break;

  case 98: /* consider_body_statement: print_statement NEWLINE  */
#line 1652 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5326 "src/parser.tab.c"
    break;

  case 99: /* consider_body_statement: call_statement NEWLINE  */
#line 1653 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5332 "src/parser.tab.c"
    break;

  case 100: /* consider_body_statement: with_lock_statement  */
#line 1654 "src/parser.y"
                          { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5338 "src/parser.tab.c"
    break;

  case 101: /* consider_body_statement: window_block  */
#line 1655 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5344 "src/parser.tab.c"
    break;

  case 102: /* consider_body_statement: for_each_statement  */
#line 1656 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5350 "src/parser.tab.c"
    break;

  case 103: /* consider_body_statement: while_statement  */
#line 1657 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5356 "src/parser.tab.c"
    break;

  case 104: /* consider_body_statement: do_loop_statement  */
#line 1658 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5362 "src/parser.tab.c"
    break;

  case 105: /* consider_body_statement: consider_statement  */
#line 1659 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5368 "src/parser.tab.c"
    break;

  case 106: /* consider_body_statement: function_statement  */
#line 1660 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5374 "src/parser.tab.c"
    break;

  case 107: /* consider_body_statement: modifier_statement  */
#line 1661 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5380 "src/parser.tab.c"
    break;

  case 108: /* consider_body_statement: program_statement  */
#line 1662 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5386 "src/parser.tab.c"
    break;

  case 109: /* consider_body_statement: library_statement  */
#line 1663 "src/parser.y"
                        { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5392 "src/parser.tab.c"
    break;

  case 110: /* consider_body_statement: use_statement NEWLINE  */
#line 1664 "src/parser.y"
                            { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5398 "src/parser.tab.c"
    break;

  case 111: /* consider_body_statement: watch_statement  */
#line 1665 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5404 "src/parser.tab.c"
    break;

  case 112: /* consider_body_statement: unwatch_statement NEWLINE  */
#line 1666 "src/parser.y"
                                { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5410 "src/parser.tab.c"
    break;

  case 113: /* consider_body_statement: wait_statement NEWLINE  */
#line 1667 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5416 "src/parser.tab.c"
    break;

  case 114: /* consider_body_statement: without_watchers_statement  */
#line 1668 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5422 "src/parser.tab.c"
    break;

  case 115: /* consider_body_statement: on_error_statement NEWLINE  */
#line 1669 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5428 "src/parser.tab.c"
    break;

  case 116: /* consider_body_statement: error_statement NEWLINE  */
#line 1670 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5434 "src/parser.tab.c"
    break;

  case 117: /* consider_body_statement: return_statement NEWLINE  */
#line 1671 "src/parser.y"
                               { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5440 "src/parser.tab.c"
    break;

  case 118: /* consider_body_statement: label_statement NEWLINE  */
#line 1672 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5446 "src/parser.tab.c"
    break;

  case 119: /* consider_body_statement: goto_statement NEWLINE  */
#line 1673 "src/parser.y"
                             { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5452 "src/parser.tab.c"
    break;

  case 120: /* consider_body_statement: gosub_statement NEWLINE  */
#line 1674 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5458 "src/parser.tab.c"
    break;

  case 121: /* consider_body_statement: break_statement NEWLINE  */
#line 1675 "src/parser.y"
                              { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5464 "src/parser.tab.c"
    break;

  case 122: /* consider_body_statement: continue_statement NEWLINE  */
#line 1676 "src/parser.y"
                                 { (yyval.stmt) = ast_stmt_span((yyvsp[-1].stmt), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line, (yylsp[-1]).last_column); }
#line 5470 "src/parser.tab.c"
    break;

  case 123: /* consider_body_statement: if_statement  */
#line 1677 "src/parser.y"
                   { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 5476 "src/parser.tab.c"
    break;

  case 124: /* consider_body_statement: DIM  */
#line 1683 "src/parser.y"
          {
        (yyval.stmt) = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, (yylsp[0]).first_line, (yylsp[0]).first_column,
                            (yylsp[0]).last_line, (yylsp[0]).last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
#line 5489 "src/parser.tab.c"
    break;

  case 125: /* function_statement: FUNCTION IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1694 "src/parser.y"
                                                                                                  {
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5498 "src/parser.tab.c"
    break;

  case 126: /* function_statement: FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1698 "src/parser.y"
                                                                                                            {
        /* Dotted name: define-and-attach sugar. ast_function splits obj.method. */
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_function((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5508 "src/parser.tab.c"
    break;

  case 127: /* function_statement: FUNCTION IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1706 "src/parser.y"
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
#line 5523 "src/parser.tab.c"
    break;

  case 128: /* function_statement: FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE  */
#line 1716 "src/parser.y"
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
#line 5538 "src/parser.tab.c"
    break;

  case 129: /* modifier_statement: MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE  */
#line 1729 "src/parser.y"
                                                                                                   {
        (yyval.stmt) = ast_modifier((yyvsp[-7].modifier_signature).name, (yyvsp[-7].modifier_signature).params, (yyvsp[-5].text), 0, (yyvsp[-3].stmt_list));
      }
#line 5546 "src/parser.tab.c"
    break;

  case 130: /* modifier_statement: EXPORT MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE  */
#line 1732 "src/parser.y"
                                                                                                          {
        (yyval.stmt) = ast_modifier((yyvsp[-7].modifier_signature).name, (yyvsp[-7].modifier_signature).params, (yyvsp[-5].text), 1, (yyvsp[-3].stmt_list));
      }
#line 5554 "src/parser.tab.c"
    break;

  case 131: /* program_statement: PROGRAM IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END PROGRAM NEWLINE  */
#line 1738 "src/parser.y"
                                                                                                {
        body_note(ctx, (yyvsp[-6].name_list), (yylsp[-9]).first_line, (yylsp[0]).last_line);
        (yyval.stmt) = ast_program((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5563 "src/parser.tab.c"
    break;

  case 132: /* library_statement: LIBRARY IDENT NEWLINE statement_list END LIBRARY NEWLINE  */
#line 1745 "src/parser.y"
                                                               {
        (yyval.stmt) = ast_library((yyvsp[-5].text), (yyvsp[-3].stmt_list));
      }
#line 5571 "src/parser.tab.c"
    break;

  case 133: /* use_statement: USE IDENT  */
#line 1751 "src/parser.y"
                { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5577 "src/parser.tab.c"
    break;

  case 134: /* use_statement: LOAD IDENT  */
#line 1752 "src/parser.y"
                 { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5583 "src/parser.tab.c"
    break;

  case 135: /* use_statement: USE STRING  */
#line 1753 "src/parser.y"
                 { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5589 "src/parser.tab.c"
    break;

  case 136: /* use_statement: LOAD STRING  */
#line 1754 "src/parser.y"
                  { (yyval.stmt) = ast_use((yyvsp[0].text), NULL, NULL); }
#line 5595 "src/parser.tab.c"
    break;

  case 137: /* use_statement: LOAD IDENT AS IDENT  */
#line 1755 "src/parser.y"
                          { (yyval.stmt) = ast_use((yyvsp[-2].text), NULL, (yyvsp[0].text)); }
#line 5601 "src/parser.tab.c"
    break;

  case 138: /* use_statement: USE IDENT IDENT STRING  */
#line 1756 "src/parser.y"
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
#line 5622 "src/parser.tab.c"
    break;

  case 139: /* use_statement: LOAD IDENT IDENT STRING  */
#line 1772 "src/parser.y"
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
#line 5643 "src/parser.tab.c"
    break;

  case 140: /* use_statement: LOAD IDENT IDENT STRING AS IDENT  */
#line 1788 "src/parser.y"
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
#line 5666 "src/parser.tab.c"
    break;

  case 141: /* modifier_signature: modifier_name  */
#line 1809 "src/parser.y"
                    { (yyval.modifier_signature) = ast_modifier_signature((yyvsp[0].text), ast_name_list_empty()); }
#line 5672 "src/parser.tab.c"
    break;

  case 142: /* modifier_signature: modifier_name LPAREN parameter_list_opt RPAREN  */
#line 1810 "src/parser.y"
                                                     { (yyval.modifier_signature) = ast_modifier_signature((yyvsp[-3].text), (yyvsp[-1].name_list)); }
#line 5678 "src/parser.tab.c"
    break;

  case 143: /* modifier_context: IDENT  */
#line 1814 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 5684 "src/parser.tab.c"
    break;

  case 144: /* watch_statement: WATCH LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE  */
#line 1818 "src/parser.y"
                                                                                     {
        (yyval.stmt) = ast_watch(NULL, (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5692 "src/parser.tab.c"
    break;

  case 145: /* watch_statement: WATCH watch_target_list NEWLINE statement_list END WATCH NEWLINE  */
#line 1821 "src/parser.y"
                                                                       {
        (yyval.stmt) = ast_watch(NULL, (yyvsp[-5].name_list), (yyvsp[-3].stmt_list));
      }
#line 5700 "src/parser.tab.c"
    break;

  case 146: /* watch_statement: WATCH IDENT LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE  */
#line 1829 "src/parser.y"
                                                                                           {
        (yyval.stmt) = ast_watch((yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list));
      }
#line 5708 "src/parser.tab.c"
    break;

  case 147: /* unwatch_statement: UNWATCH expression  */
#line 1835 "src/parser.y"
                         { (yyval.stmt) = ast_unwatch((yyvsp[0].expr)); }
#line 5714 "src/parser.tab.c"
    break;

  case 148: /* wait_statement: WAIT UNTIL expression  */
#line 1842 "src/parser.y"
                            { (yyval.stmt) = ast_wait((yyvsp[0].expr), NULL); }
#line 5720 "src/parser.tab.c"
    break;

  case 149: /* wait_statement: WAIT UNTIL expression FOR expression  */
#line 1843 "src/parser.y"
                                           { (yyval.stmt) = ast_wait((yyvsp[-2].expr), (yyvsp[0].expr)); }
#line 5726 "src/parser.tab.c"
    break;

  case 150: /* watch_target_list: watch_target_path  */
#line 1847 "src/parser.y"
                        { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 5732 "src/parser.tab.c"
    break;

  case 151: /* watch_target_list: watch_target_list COMMA watch_target_path  */
#line 1848 "src/parser.y"
                                                { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 5738 "src/parser.tab.c"
    break;

  case 152: /* @2: %empty  */
#line 1868 "src/parser.y"
      { (yyval.stmt) = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column); }
#line 5745 "src/parser.tab.c"
    break;

  case 153: /* server_statement: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE @2 server_item_list END IDENT NEWLINE  */
#line 1870 "src/parser.y"
                                         {
        ctx->bad_block_word[0] = '\0';
        (yyval.stmt) = ast_server((yyvsp[-10].text), (yyvsp[-9].text), (yyvsp[-7].record_field_list), (yyvsp[-3].server_item_list), (yyvsp[-1].text));
      }
#line 5754 "src/parser.tab.c"
    break;

  case 154: /* @3: %empty  */
#line 1875 "src/parser.y"
      { (yyval.stmt) = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, (yyvsp[-4].text), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 5761 "src/parser.tab.c"
    break;

  case 155: /* server_statement: IDENT IDENT LPAREN RPAREN NEWLINE @3 server_item_list END IDENT NEWLINE  */
#line 1877 "src/parser.y"
                                         {
        ctx->bad_block_word[0] = '\0';
        (yyval.stmt) = ast_server((yyvsp[-9].text), (yyvsp[-8].text), ast_record_field_list_empty(), (yyvsp[-3].server_item_list), (yyvsp[-1].text));
      }
#line 5770 "src/parser.tab.c"
    break;

  case 156: /* shape_block: SHAPE_OPEN IDENT NEWLINE shape_body END IDENT NEWLINE  */
#line 1898 "src/parser.y"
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
#line 5786 "src/parser.tab.c"
    break;

  case 157: /* shape_body: %empty  */
#line 1912 "src/parser.y"
             { (yyval.shape_body) = ast_shape_body_empty(); }
#line 5792 "src/parser.tab.c"
    break;

  case 158: /* shape_body: shape_body NEWLINE  */
#line 1913 "src/parser.y"
                         { (yyval.shape_body) = (yyvsp[-1].shape_body); }
#line 5798 "src/parser.tab.c"
    break;

  case 159: /* shape_body: shape_body shape_field  */
#line 1914 "src/parser.y"
                             { (yyval.shape_body) = ast_shape_body_add_field((yyvsp[-1].shape_body), (yyvsp[0].shape_field)); }
#line 5804 "src/parser.tab.c"
    break;

  case 160: /* shape_body: shape_body function_statement  */
#line 1915 "src/parser.y"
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
#line 5819 "src/parser.tab.c"
    break;

  case 161: /* shape_field: dot_field_name COLON type_lock NEWLINE  */
#line 1928 "src/parser.y"
                                             {
        if (!type_lock_check_as(ctx, (yyvsp[-3].text), (yyvsp[-1].type_lock).name, (yyvsp[-1].type_lock).arg, (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                                (yylsp[-1]).last_line, (yylsp[-1]).last_column, 1)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-3].text), (yyvsp[-1].type_lock), NULL, AST_FIELD_POLICY_COPY, NULL, (yylsp[-3]).first_line, (yylsp[-3]).first_column };
      }
#line 5829 "src/parser.tab.c"
    break;

  case 162: /* shape_field: dot_field_name COLON type_lock OP_EQ expression NEWLINE  */
#line 1933 "src/parser.y"
                                                              {
        if (!type_lock_check_as(ctx, (yyvsp[-5].text), (yyvsp[-3].type_lock).name, (yyvsp[-3].type_lock).arg, (yylsp[-3]).first_line, (yylsp[-3]).first_column,
                                (yylsp[-3]).last_line, (yylsp[-3]).last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, (yyvsp[-5].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-5].text), (yyvsp[-3].type_lock), (yyvsp[-1].expr), AST_FIELD_POLICY_COPY, NULL, (yylsp[-5]).first_line, (yylsp[-5]).first_column };
      }
#line 5841 "src/parser.tab.c"
    break;

  case 163: /* shape_field: dot_field_name OP_EQ expression NEWLINE  */
#line 1940 "src/parser.y"
                                              {
        if (!shape_default_check(ctx, (yyvsp[-3].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-3].text), ast_type_lock(NULL, NULL, 0, 0), (yyvsp[-1].expr), AST_FIELD_POLICY_COPY, NULL,
                              (yylsp[-3]).first_line, (yylsp[-3]).first_column };
      }
#line 5852 "src/parser.tab.c"
    break;

  case 164: /* shape_field: dot_field_name LPAREN field_policy RPAREN COLON type_lock NEWLINE  */
#line 1946 "src/parser.y"
                                                                        {
        if (!type_lock_check_as(ctx, (yyvsp[-6].text), (yyvsp[-1].type_lock).name, (yyvsp[-1].type_lock).arg, (yylsp[-1]).first_line, (yylsp[-1]).first_column,
                                (yylsp[-1]).last_line, (yylsp[-1]).last_column, 1)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-6].text), (yyvsp[-1].type_lock), NULL, (yyvsp[-4].field_policy).policy, (yyvsp[-4].field_policy).reset_expr, (yylsp[-6]).first_line, (yylsp[-6]).first_column };
      }
#line 5862 "src/parser.tab.c"
    break;

  case 165: /* shape_field: dot_field_name LPAREN field_policy RPAREN COLON type_lock OP_EQ expression NEWLINE  */
#line 1951 "src/parser.y"
                                                                                         {
        if (!type_lock_check_as(ctx, (yyvsp[-8].text), (yyvsp[-3].type_lock).name, (yyvsp[-3].type_lock).arg, (yylsp[-3]).first_line, (yylsp[-3]).first_column,
                                (yylsp[-3]).last_line, (yylsp[-3]).last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, (yyvsp[-8].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-8].text), (yyvsp[-3].type_lock), (yyvsp[-1].expr), (yyvsp[-6].field_policy).policy, (yyvsp[-6].field_policy).reset_expr, (yylsp[-8]).first_line, (yylsp[-8]).first_column };
      }
#line 5874 "src/parser.tab.c"
    break;

  case 166: /* shape_field: dot_field_name LPAREN field_policy RPAREN OP_EQ expression NEWLINE  */
#line 1958 "src/parser.y"
                                                                         {
        if (!shape_default_check(ctx, (yyvsp[-6].text), (yyvsp[-1].expr), (yylsp[-1]).first_line, (yylsp[-1]).first_column, (yylsp[-1]).last_line,
                                 (yylsp[-1]).last_column)) { GB_REFUSE; }
        (yyval.shape_field) = (AstShapeField){ (yyvsp[-6].text), ast_type_lock(NULL, NULL, 0, 0), (yyvsp[-1].expr), (yyvsp[-4].field_policy).policy, (yyvsp[-4].field_policy).reset_expr,
                              (yylsp[-6]).first_line, (yylsp[-6]).first_column };
      }
#line 5885 "src/parser.tab.c"
    break;

  case 167: /* gsql_block: DATABASE_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE  */
#line 1971 "src/parser.y"
                                                                  {
        (yyval.stmt) = ast_database((yyvsp[-4].text), (yyvsp[-2].record_field_list), (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 5893 "src/parser.tab.c"
    break;

  case 168: /* gsql_block: DATABASE_OPEN IDENT LPAREN RPAREN NEWLINE  */
#line 1974 "src/parser.y"
                                                {
        (yyval.stmt) = ast_database((yyvsp[-3].text), ast_record_field_list_empty(), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 5901 "src/parser.tab.c"
    break;

  case 169: /* gsql_block: SQL_OPEN IDENT ON IDENT NEWLINE SQL_TEXT END IDENT NEWLINE  */
#line 1977 "src/parser.y"
                                                                 {
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_sql((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].text), (yylsp[-3]).first_line, (yylsp[-3]).first_column, (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5910 "src/parser.tab.c"
    break;

  case 170: /* gsql_block: SQL_OPEN IDENT ON IDENT DOT IDENT NEWLINE SQL_TEXT END IDENT NEWLINE  */
#line 1983 "src/parser.y"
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
#line 5927 "src/parser.tab.c"
    break;

  case 171: /* window_block: WINDOW_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 1998 "src/parser.y"
                                                                                                   {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-8].text), (yyvsp[-6].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), NULL, NULL, NULL, (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 5936 "src/parser.tab.c"
    break;

  case 172: /* window_block: WINDOW_OPEN IDENT LPAREN RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 2002 "src/parser.y"
                                                                                 {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-7].text), ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text), NULL, NULL, NULL,
                        (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 5946 "src/parser.tab.c"
    break;

  case 173: /* window_block: WINDOW_OPEN IDENT LPAREN record_field_list RPAREN TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE  */
#line 2012 "src/parser.y"
                                                                                                                           {
        ctx->window_depth--;
        (yyval.stmt) = ast_window((yyvsp[-11].text), (yyvsp[-9].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text),
                        (yylsp[-12]).first_line, (yylsp[-12]).first_column);
      }
#line 5956 "src/parser.tab.c"
    break;

  case 174: /* window_subject: IDENT  */
#line 2026 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 5962 "src/parser.tab.c"
    break;

  case 175: /* window_subject: window_subject DOT IDENT  */
#line 2027 "src/parser.y"
                               {
        size_t a = strlen((yyvsp[-2].text)), b = strlen((yyvsp[0].text));
        char *joined = malloc(a + b + 2);
        if (!joined) {
            abort();
        }
        memcpy(joined, (yyvsp[-2].text), a);
        joined[a] = '.';
        memcpy(joined + a + 1, (yyvsp[0].text), b + 1);
        free((yyvsp[-2].text));
        free((yyvsp[0].text));
        (yyval.text) = joined;
      }
#line 5980 "src/parser.tab.c"
    break;

  case 176: /* window_item_list: %empty  */
#line 2043 "src/parser.y"
             { (yyval.window_item_list) = ast_window_item_list_empty(); }
#line 5986 "src/parser.tab.c"
    break;

  case 177: /* window_item_list: window_item_list NEWLINE  */
#line 2044 "src/parser.y"
                               { (yyval.window_item_list) = (yyvsp[-1].window_item_list); }
#line 5992 "src/parser.tab.c"
    break;

  case 178: /* window_item_list: window_item_list window_item  */
#line 2045 "src/parser.y"
                                   { (yyval.window_item_list) = ast_window_item_list_append((yyvsp[-1].window_item_list), (yyvsp[0].window_item)); }
#line 5998 "src/parser.tab.c"
    break;

  case 179: /* window_item: IDENT LPAREN RPAREN NEWLINE  */
#line 2050 "src/parser.y"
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
#line 6013 "src/parser.tab.c"
    break;

  case 180: /* window_item: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE  */
#line 2061 "src/parser.y"
                                                          {
        (yyval.window_item) = ast_window_leaf((yyvsp[-5].text), (yyvsp[-4].text), (yyvsp[-2].record_field_list), (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 6021 "src/parser.tab.c"
    break;

  case 181: /* window_item: IDENT IDENT LPAREN RPAREN NEWLINE  */
#line 2065 "src/parser.y"
                                        {
        (yyval.window_item) = ast_window_leaf((yyvsp[-4].text), (yyvsp[-3].text), ast_record_field_list_empty(),
                             (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6030 "src/parser.tab.c"
    break;

  case 182: /* window_item: IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 2070 "src/parser.y"
                                                       {
        (yyval.window_item) = ast_window_container((yyvsp[-5].text), NULL, ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                  (yylsp[-5]).first_line, (yylsp[-5]).first_column);
      }
#line 6039 "src/parser.tab.c"
    break;

  case 183: /* window_item: IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 2075 "src/parser.y"
                                                                                       {
        (yyval.window_item) = ast_window_container((yyvsp[-8].text), NULL, (yyvsp[-6].record_field_list), (yyvsp[-3].window_item_list), (yyvsp[-1].text), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 6047 "src/parser.tab.c"
    break;

  case 184: /* window_item: IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE  */
#line 2089 "src/parser.y"
                                                             {
        (yyval.window_item) = ast_window_named_form((yyvsp[-6].text), (yyvsp[-5].text), NULL, NULL, NULL, (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 6056 "src/parser.tab.c"
    break;

  case 185: /* window_item: IDENT IDENT STRING NEWLINE window_item_list END IDENT NEWLINE  */
#line 2104 "src/parser.y"
                                                                    {
        (yyval.window_item) = ast_window_named_container((yyvsp[-7].text), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                        (yylsp[-7]).first_line, (yylsp[-7]).first_column);
      }
#line 6065 "src/parser.tab.c"
    break;

  case 186: /* window_item: IDENT IDENT STRING LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE  */
#line 2115 "src/parser.y"
                                                                                                    {
        (yyval.window_item) = ast_window_named_container((yyvsp[-10].text), (yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                        (yylsp[-10]).first_line, (yylsp[-10]).first_column);
        (yyval.window_item)->options = (yyvsp[-6].record_field_list);
      }
#line 6075 "src/parser.tab.c"
    break;

  case 187: /* window_item: IDENT STRING NEWLINE window_item_list END IDENT NEWLINE  */
#line 2121 "src/parser.y"
                                                              {
        (yyval.window_item) = ast_window_container((yyvsp[-6].text), (yyvsp[-5].text), ast_record_field_list_empty(), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                  (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 6084 "src/parser.tab.c"
    break;

  case 188: /* window_item: IDENT TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE  */
#line 2132 "src/parser.y"
                                                                               {
        (yyval.window_item) = ast_window_form((yyvsp[-8].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                             (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 6093 "src/parser.tab.c"
    break;

  case 189: /* window_item: IDENT IDENT TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE  */
#line 2147 "src/parser.y"
                                                                                     {
        (yyval.window_item) = ast_window_named_form((yyvsp[-9].text), (yyvsp[-8].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 6102 "src/parser.tab.c"
    break;

  case 190: /* window_item: IDENT IDENT LPAREN record_field_list RPAREN TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE  */
#line 2160 "src/parser.y"
                                                                                                                     {
        (yyval.window_item) = ast_window_named_form((yyvsp[-12].text), (yyvsp[-11].text), copy_const("to"), (yyvsp[-6].text), (yyvsp[-5].text), (yyvsp[-3].window_item_list), (yyvsp[-1].text),
                                   (yylsp[-12]).first_line, (yylsp[-12]).first_column);
        (yyval.window_item)->options = (yyvsp[-9].record_field_list);
      }
#line 6112 "src/parser.tab.c"
    break;

  case 191: /* window_item: ON IDENT DOT IDENT NEWLINE statement_list END ON NEWLINE  */
#line 2166 "src/parser.y"
                                                               {
        (yyval.window_item) = ast_window_handler((yyvsp[-7].text), (yyvsp[-5].text), (yyvsp[-3].stmt_list), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 6120 "src/parser.tab.c"
    break;

  case 192: /* server_item_list: %empty  */
#line 2172 "src/parser.y"
             { (yyval.server_item_list) = ast_server_item_list_empty(); }
#line 6126 "src/parser.tab.c"
    break;

  case 193: /* server_item_list: server_item_list NEWLINE  */
#line 2173 "src/parser.y"
                               { (yyval.server_item_list) = (yyvsp[-1].server_item_list); }
#line 6132 "src/parser.tab.c"
    break;

  case 194: /* server_item_list: server_item_list server_item  */
#line 2174 "src/parser.y"
                                   { (yyval.server_item_list) = ast_server_item_list_append((yyvsp[-1].server_item_list), (yyvsp[0].server_item)); }
#line 6138 "src/parser.tab.c"
    break;

  case 195: /* server_item: IDENT server_string_list NEWLINE  */
#line 2178 "src/parser.y"
                                       {
        (yyval.server_item) = ast_server_directive((yyvsp[-2].text), (yyvsp[-1].name_list), (yylsp[-2]).first_line, (yylsp[-2]).first_column);
      }
#line 6146 "src/parser.tab.c"
    break;

  case 196: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN NEWLINE statement_list END IDENT NEWLINE  */
#line 2181 "src/parser.y"
                                                                                             {
        (yyval.server_item) = ast_server_handler((yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-6].name_list), (yyvsp[-3].stmt_list), (yyvsp[-1].text), (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 6154 "src/parser.tab.c"
    break;

  case 197: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END IDENT NEWLINE  */
#line 2188 "src/parser.y"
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
#line 6169 "src/parser.tab.c"
    break;

  case 198: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN IDENT NEWLINE statement_list END IDENT NEWLINE  */
#line 2202 "src/parser.y"
                                                                                                   {
        if (!handler_word_is_public(ctx, (yyvsp[-5].text), (yylsp[-5]).first_line, (yylsp[-5]).first_column, (yylsp[-5]).last_line,
                                    (yylsp[-5]).last_column)) {
            GB_REFUSE;
        }
        free((yyvsp[-5].text));
        (yyval.server_item) = ast_server_handler((yyvsp[-10].text), (yyvsp[-9].text), (yyvsp[-7].name_list), (yyvsp[-3].stmt_list), (yyvsp[-1].text), (yylsp[-10]).first_line, (yylsp[-10]).first_column);
        (yyval.server_item)->is_public = 1;
      }
#line 6183 "src/parser.tab.c"
    break;

  case 199: /* server_item: IDENT STRING LPAREN parameter_list_opt RPAREN COLON type_lock IDENT NEWLINE statement_list END IDENT NEWLINE  */
#line 2211 "src/parser.y"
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
#line 6202 "src/parser.tab.c"
    break;

  case 200: /* server_item: IDENT IDENT LPAREN record_field_list RPAREN NEWLINE server_item_list END IDENT NEWLINE  */
#line 2225 "src/parser.y"
                                                                                             {
        (yyval.server_item) = ast_server_site((yyvsp[-9].text), (yyvsp[-8].text), (yyvsp[-6].record_field_list), (yyvsp[-3].server_item_list), (yyvsp[-1].text), (yylsp[-9]).first_line, (yylsp[-9]).first_column);
      }
#line 6210 "src/parser.tab.c"
    break;

  case 201: /* server_item: IDENT IDENT LPAREN RPAREN NEWLINE server_item_list END IDENT NEWLINE  */
#line 2228 "src/parser.y"
                                                                           {
        (yyval.server_item) = ast_server_site((yyvsp[-8].text), (yyvsp[-7].text), ast_record_field_list_empty(), (yyvsp[-3].server_item_list), (yyvsp[-1].text), (yylsp[-8]).first_line, (yylsp[-8]).first_column);
      }
#line 6218 "src/parser.tab.c"
    break;

  case 202: /* server_item: ON IDENT NEWLINE statement_list END ON NEWLINE  */
#line 2231 "src/parser.y"
                                                     {
        (yyval.server_item) = ast_server_hook((yyvsp[-5].text), (yyvsp[-3].stmt_list), (yylsp[-6]).first_line, (yylsp[-6]).first_column);
      }
#line 6226 "src/parser.tab.c"
    break;

  case 203: /* server_string_list: STRING  */
#line 2237 "src/parser.y"
             { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 6232 "src/parser.tab.c"
    break;

  case 204: /* server_string_list: server_string_list COMMA STRING  */
#line 2238 "src/parser.y"
                                      { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 6238 "src/parser.tab.c"
    break;

  case 205: /* watch_target_path: variable_name  */
#line 2242 "src/parser.y"
                    { (yyval.text) = (yyvsp[0].text); }
#line 6244 "src/parser.tab.c"
    break;

  case 206: /* watch_target_path: watch_target_path DOT IDENT  */
#line 2243 "src/parser.y"
                                  { (yyval.text) = join_watch_path((yyvsp[-2].text), (yyvsp[0].text)); }
#line 6250 "src/parser.tab.c"
    break;

  case 207: /* without_watchers_statement: WITHOUT WATCHERS NEWLINE statement_list END WITHOUT NEWLINE  */
#line 2247 "src/parser.y"
                                                                  {
        (yyval.stmt) = ast_without_watchers((yyvsp[-3].stmt_list));
      }
#line 6258 "src/parser.tab.c"
    break;

  case 208: /* on_error_statement: ON ERROR_VALUE GOTO IDENT  */
#line 2253 "src/parser.y"
                                { (yyval.stmt) = ast_on_error_goto((yyvsp[0].text)); }
#line 6264 "src/parser.tab.c"
    break;

  case 209: /* on_error_statement: ON ERROR_VALUE GOTO NEXT  */
#line 2254 "src/parser.y"
                               { (yyval.stmt) = ast_on_error_goto_next(); }
#line 6270 "src/parser.tab.c"
    break;

  case 210: /* on_error_statement: ON ERROR_VALUE STOP  */
#line 2255 "src/parser.y"
                          { (yyval.stmt) = ast_on_error_stop(); }
#line 6276 "src/parser.tab.c"
    break;

  case 211: /* on_error_statement: ON IDENT GOTO NEXT  */
#line 2256 "src/parser.y"
                         {
        if (!warn_channel_ok(ctx, (yyvsp[-2].text), (yylsp[-2]).first_line, (yylsp[-2]).first_column)) { GB_REFUSE; }
        free((yyvsp[-2].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_NEXT);
      }
#line 6286 "src/parser.tab.c"
    break;

  case 212: /* on_error_statement: ON IDENT GOTO IDENT  */
#line 2261 "src/parser.y"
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
#line 6306 "src/parser.tab.c"
    break;

  case 213: /* on_error_statement: ON IDENT STOP  */
#line 2276 "src/parser.y"
                    {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_STOP);
      }
#line 6316 "src/parser.tab.c"
    break;

  case 214: /* on_error_statement: ON IDENT PRINT  */
#line 2281 "src/parser.y"
                     {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        free((yyvsp[-1].text));
        (yyval.stmt) = ast_on_warning(WARN_MODE_PRINT);
      }
#line 6326 "src/parser.tab.c"
    break;

  case 215: /* on_error_statement: ON IDENT IDENT  */
#line 2286 "src/parser.y"
                     {
        if (!warn_channel_ok(ctx, (yyvsp[-1].text), (yylsp[-1]).first_line, (yylsp[-1]).first_column)) { GB_REFUSE; }
        int mode = warn_mode_word(ctx, (yyvsp[0].text), (yylsp[0]).first_line, (yylsp[0]).first_column);
        if (mode < 0) { free((yyvsp[-1].text)); free((yyvsp[0].text)); (yyvsp[-1].text) = NULL; (yyvsp[0].text) = NULL; GB_REFUSE; }
        free((yyvsp[-1].text)); free((yyvsp[0].text));
        (yyval.stmt) = ast_on_warning(mode);
      }
#line 6338 "src/parser.tab.c"
    break;

  case 216: /* error_statement: ERROR_VALUE expression  */
#line 2296 "src/parser.y"
                             { (yyval.stmt) = ast_error((yyvsp[0].expr)); }
#line 6344 "src/parser.tab.c"
    break;

  case 217: /* return_statement: RETURN  */
#line 2300 "src/parser.y"
             { (yyval.stmt) = ast_return(NULL); }
#line 6350 "src/parser.tab.c"
    break;

  case 218: /* return_statement: RETURN expression  */
#line 2301 "src/parser.y"
                        { (yyval.stmt) = ast_return((yyvsp[0].expr)); }
#line 6356 "src/parser.tab.c"
    break;

  case 219: /* label_statement: variable_name COLON  */
#line 2305 "src/parser.y"
                          { (yyval.stmt) = ast_label((yyvsp[-1].text)); }
#line 6362 "src/parser.tab.c"
    break;

  case 220: /* goto_statement: GOTO variable_name  */
#line 2312 "src/parser.y"
                         { (yyval.stmt) = ast_goto((yyvsp[0].text)); }
#line 6368 "src/parser.tab.c"
    break;

  case 221: /* gosub_statement: GOSUB variable_name  */
#line 2316 "src/parser.y"
                          { (yyval.stmt) = ast_gosub((yyvsp[0].text)); }
#line 6374 "src/parser.tab.c"
    break;

  case 222: /* break_statement: BREAK  */
#line 2325 "src/parser.y"
            { (yyval.stmt) = ast_break(NULL); }
#line 6380 "src/parser.tab.c"
    break;

  case 223: /* break_statement: BREAK IDENT  */
#line 2326 "src/parser.y"
                  { (yyval.stmt) = ast_break((yyvsp[0].text)); }
#line 6386 "src/parser.tab.c"
    break;

  case 224: /* continue_statement: CONTINUE  */
#line 2330 "src/parser.y"
               { (yyval.stmt) = ast_continue(NULL); }
#line 6392 "src/parser.tab.c"
    break;

  case 225: /* continue_statement: CONTINUE IDENT  */
#line 2331 "src/parser.y"
                     { (yyval.stmt) = ast_continue((yyvsp[0].text)); }
#line 6398 "src/parser.tab.c"
    break;

  case 226: /* if_statement: IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2335 "src/parser.y"
                                                              {
        (yyval.stmt) = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        (yyval.stmt)->as.if_stmt.else_body = (yyvsp[0].stmt_list);
      }
#line 6407 "src/parser.tab.c"
    break;

  case 227: /* if_statement: IF expression THEN inline_statement NEWLINE if_inline_tail  */
#line 2339 "src/parser.y"
                                                                 {
        (yyval.stmt) = ast_if((yyvsp[-4].expr), ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-2].stmt)));
        (yyval.stmt)->as.if_stmt.else_body = (yyvsp[0].stmt_list);
      }
#line 6416 "src/parser.tab.c"
    break;

  case 228: /* if_block_tail: END IF NEWLINE  */
#line 2346 "src/parser.y"
                     {
        (yyval.stmt_list) = ast_stmt_list_empty();
      }
#line 6424 "src/parser.tab.c"
    break;

  case 229: /* if_block_tail: ELSE inline_statement NEWLINE  */
#line 2349 "src/parser.y"
                                    {
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-1].stmt));
      }
#line 6432 "src/parser.tab.c"
    break;

  case 230: /* if_block_tail: ELSE NEWLINE statement_list END IF NEWLINE  */
#line 2352 "src/parser.y"
                                                 {
        (yyval.stmt_list) = (yyvsp[-3].stmt_list);
      }
#line 6440 "src/parser.tab.c"
    break;

  case 231: /* if_block_tail: ELSE IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2361 "src/parser.y"
                                                                   {
        AstStmt *inner = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6452 "src/parser.tab.c"
    break;

  case 232: /* if_inline_tail: %empty  */
#line 2371 "src/parser.y"
                                   {
        (yyval.stmt_list) = ast_stmt_list_empty();
      }
#line 6460 "src/parser.tab.c"
    break;

  case 233: /* if_inline_tail: ELSE inline_statement NEWLINE  */
#line 2374 "src/parser.y"
                                    {
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-1].stmt));
      }
#line 6468 "src/parser.tab.c"
    break;

  case 234: /* if_inline_tail: ELSE NEWLINE statement_list END IF NEWLINE  */
#line 2377 "src/parser.y"
                                                 {
        (yyval.stmt_list) = (yyvsp[-3].stmt_list);
      }
#line 6476 "src/parser.tab.c"
    break;

  case 235: /* if_inline_tail: ELSE IF expression THEN inline_statement NEWLINE if_inline_tail  */
#line 2383 "src/parser.y"
                                                                      {
        AstStmt *inner = ast_if((yyvsp[-4].expr), ast_stmt_list_append(ast_stmt_list_empty(), (yyvsp[-2].stmt)));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6488 "src/parser.tab.c"
    break;

  case 236: /* if_inline_tail: ELSE IF expression THEN NEWLINE statement_list if_block_tail  */
#line 2390 "src/parser.y"
                                                                   {
        AstStmt *inner = ast_if((yyvsp[-4].expr), (yyvsp[-1].stmt_list));
        inner->as.if_stmt.else_body = (yyvsp[0].stmt_list);
        (yyval.stmt_list) = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, (yylsp[-5]).first_line, (yylsp[-5]).first_column,
                                      (yylsp[-5]).last_line, (yylsp[-5]).last_column));
      }
#line 6500 "src/parser.tab.c"
    break;

  case 237: /* inline_statement: assignment  */
#line 2400 "src/parser.y"
                 { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6506 "src/parser.tab.c"
    break;

  case 238: /* inline_statement: print_statement  */
#line 2401 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6512 "src/parser.tab.c"
    break;

  case 239: /* inline_statement: call_statement  */
#line 2402 "src/parser.y"
                     { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6518 "src/parser.tab.c"
    break;

  case 240: /* inline_statement: use_statement  */
#line 2403 "src/parser.y"
                    { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6524 "src/parser.tab.c"
    break;

  case 241: /* inline_statement: on_error_statement  */
#line 2404 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6530 "src/parser.tab.c"
    break;

  case 242: /* inline_statement: error_statement  */
#line 2405 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6536 "src/parser.tab.c"
    break;

  case 243: /* inline_statement: return_statement  */
#line 2406 "src/parser.y"
                       { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6542 "src/parser.tab.c"
    break;

  case 244: /* inline_statement: goto_statement  */
#line 2407 "src/parser.y"
                     { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6548 "src/parser.tab.c"
    break;

  case 245: /* inline_statement: gosub_statement  */
#line 2408 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6554 "src/parser.tab.c"
    break;

  case 246: /* inline_statement: break_statement  */
#line 2409 "src/parser.y"
                      { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6560 "src/parser.tab.c"
    break;

  case 247: /* inline_statement: continue_statement  */
#line 2410 "src/parser.y"
                         { (yyval.stmt) = ast_stmt_span((yyvsp[0].stmt), (yylsp[0]).first_line, (yylsp[0]).first_column, (yylsp[0]).last_line, (yylsp[0]).last_column); }
#line 6566 "src/parser.tab.c"
    break;

  case 248: /* expression: conditional_expression  */
#line 2418 "src/parser.y"
                             { (yyval.expr) = (yyvsp[0].expr); }
#line 6572 "src/parser.tab.c"
    break;

  case 249: /* expression: TRY expression  */
#line 2419 "src/parser.y"
                     { (yyval.expr) = expr_at(ast_unary(copy_const("try"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6578 "src/parser.tab.c"
    break;

  case 250: /* conditional_expression: or_expression  */
#line 2423 "src/parser.y"
                    { (yyval.expr) = (yyvsp[0].expr); }
#line 6584 "src/parser.tab.c"
    break;

  case 251: /* conditional_expression: or_expression IF or_expression ELSE conditional_expression  */
#line 2424 "src/parser.y"
                                                                 {
        (yyval.expr) = expr_at(ast_conditional((yyvsp[-2].expr), (yyvsp[-4].expr), (yyvsp[0].expr)), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 6592 "src/parser.tab.c"
    break;

  case 252: /* or_expression: and_expression  */
#line 2430 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6598 "src/parser.tab.c"
    break;

  case 253: /* or_expression: or_expression OR and_expression  */
#line 2431 "src/parser.y"
                                      { (yyval.expr) = expr_at(ast_binary(copy_const("or"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6604 "src/parser.tab.c"
    break;

  case 254: /* and_expression: not_expression  */
#line 2435 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6610 "src/parser.tab.c"
    break;

  case 255: /* and_expression: and_expression AND not_expression  */
#line 2436 "src/parser.y"
                                        { (yyval.expr) = expr_at(ast_binary(copy_const("and"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6616 "src/parser.tab.c"
    break;

  case 256: /* not_expression: comparison_expression  */
#line 2458 "src/parser.y"
                            { (yyval.expr) = (yyvsp[0].expr); }
#line 6622 "src/parser.tab.c"
    break;

  case 257: /* not_expression: NOT not_expression  */
#line 2459 "src/parser.y"
                         { (yyval.expr) = expr_at(ast_unary(copy_const("not"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6628 "src/parser.tab.c"
    break;

  case 258: /* comparison_expression: set_expression  */
#line 2463 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 6634 "src/parser.tab.c"
    break;

  case 259: /* comparison_expression: set_expression comparison_operator set_expression  */
#line 2464 "src/parser.y"
                                                        { (yyval.expr) = expr_at(ast_binary((yyvsp[-1].text), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6640 "src/parser.tab.c"
    break;

  case 260: /* comparison_expression: set_expression comparison_lens comparison_operator set_expression  */
#line 2465 "src/parser.y"
                                                                        {
        (yyval.expr) = expr_at(ast_binary((yyvsp[-1].text), (yyvsp[-2].modifier), (yyvsp[-3].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column);
      }
#line 6648 "src/parser.tab.c"
    break;

  case 261: /* set_expression: additive_expression  */
#line 2471 "src/parser.y"
                          { (yyval.expr) = (yyvsp[0].expr); }
#line 6654 "src/parser.tab.c"
    break;

  case 262: /* set_expression: set_expression EXCLUDING additive_expression  */
#line 2472 "src/parser.y"
                                                   { (yyval.expr) = expr_at(ast_binary(copy_const("excluding"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6660 "src/parser.tab.c"
    break;

  case 263: /* set_expression: set_expression INTERSECTING additive_expression  */
#line 2473 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_binary(copy_const("intersecting"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6666 "src/parser.tab.c"
    break;

  case 264: /* additive_expression: multiplicative_expression  */
#line 2477 "src/parser.y"
                                { (yyval.expr) = (yyvsp[0].expr); }
#line 6672 "src/parser.tab.c"
    break;

  case 265: /* additive_expression: additive_expression PLUS multiplicative_expression  */
#line 2478 "src/parser.y"
                                                         { (yyval.expr) = expr_at(ast_binary(copy_const("+"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6678 "src/parser.tab.c"
    break;

  case 266: /* additive_expression: additive_expression MINUS multiplicative_expression  */
#line 2479 "src/parser.y"
                                                          { (yyval.expr) = expr_at(ast_binary(copy_const("-"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6684 "src/parser.tab.c"
    break;

  case 267: /* multiplicative_expression: unary_expression  */
#line 2483 "src/parser.y"
                       { (yyval.expr) = (yyvsp[0].expr); }
#line 6690 "src/parser.tab.c"
    break;

  case 268: /* multiplicative_expression: multiplicative_expression STAR unary_expression  */
#line 2484 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_binary(copy_const("*"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6696 "src/parser.tab.c"
    break;

  case 269: /* multiplicative_expression: multiplicative_expression SLASH unary_expression  */
#line 2485 "src/parser.y"
                                                       { (yyval.expr) = expr_at(ast_binary(copy_const("/"), ast_modifier_none(), (yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6702 "src/parser.tab.c"
    break;

  case 270: /* unary_expression: postfix_expression  */
#line 2489 "src/parser.y"
                         { (yyval.expr) = (yyvsp[0].expr); }
#line 6708 "src/parser.tab.c"
    break;

  case 271: /* unary_expression: MINUS unary_expression  */
#line 2490 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_unary(copy_const("-"), (yyvsp[0].expr)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6714 "src/parser.tab.c"
    break;

  case 272: /* unary_expression: MODIFIER_PREFIX unary_expression  */
#line 2497 "src/parser.y"
                                       {
        (yyval.expr) = expr_at(ast_modifier_apply(parse_modifier_use((yyvsp[-1].text)), (yyvsp[0].expr)),
                     (yylsp[-1]).first_line, (yylsp[-1]).first_column);
      }
#line 6723 "src/parser.tab.c"
    break;

  case 273: /* unary_expression: NEW postfix_expression  */
#line 2501 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_new((yyvsp[0].expr), NULL), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6729 "src/parser.tab.c"
    break;

  case 274: /* unary_expression: NEW postfix_expression WITH record_literal  */
#line 2502 "src/parser.y"
                                                 { (yyval.expr) = expr_at(ast_new((yyvsp[-2].expr), (yyvsp[0].expr)), (yylsp[-3]).first_line, (yylsp[-3]).first_column); }
#line 6735 "src/parser.tab.c"
    break;

  case 275: /* unary_expression: SPAWN IDENT LPAREN argument_list_opt RPAREN  */
#line 2503 "src/parser.y"
                                                  { (yyval.expr) = expr_at(ast_spawn((yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 6741 "src/parser.tab.c"
    break;

  case 276: /* postfix_expression: primary  */
#line 2507 "src/parser.y"
              { (yyval.expr) = (yyvsp[0].expr); }
#line 6747 "src/parser.tab.c"
    break;

  case 277: /* postfix_expression: postfix_expression LBRACKET expression RBRACKET  */
#line 2508 "src/parser.y"
                                                      { (yyval.expr) = expr_at(ast_index((yyvsp[-3].expr), (yyvsp[-1].expr)), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6753 "src/parser.tab.c"
    break;

  case 278: /* postfix_expression: postfix_expression LBRACKET expression COMMA argument_list RBRACKET  */
#line 2512 "src/parser.y"
                                                                          {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[-3].expr));
        for (size_t i = 0; i < (yyvsp[-1].expr_list).count; i++) {
            items = ast_expr_list_append(items, (yyvsp[-1].expr_list).items[i]);
        }
        free((yyvsp[-1].expr_list).items);
        (yyval.expr) = expr_at(ast_index_list((yyvsp[-5].expr), items), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6766 "src/parser.tab.c"
    break;

  case 279: /* postfix_expression: postfix_expression DOT dot_field_name  */
#line 2520 "src/parser.y"
                                            { (yyval.expr) = expr_at(ast_field((yyvsp[-2].expr), (yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6772 "src/parser.tab.c"
    break;

  case 280: /* postfix_expression: postfix_expression PATH_LBRACE projection_names RBRACE  */
#line 2525 "src/parser.y"
                                                             {
        (yyval.expr) = expr_at(ast_project((yyvsp[-3].expr), (yyvsp[-1].name_list)), (yylsp[-2]).first_line, (yylsp[-2]).first_column);
      }
#line 6780 "src/parser.tab.c"
    break;

  case 281: /* postfix_expression: postfix_expression DOT IDENT LPAREN argument_list_opt RPAREN  */
#line 2528 "src/parser.y"
                                                                   {
        /* Method call on an expression receiver where the method name is a bare
         * IDENT (the receiver ends in ) or ], e.g. make().show(), a[0].show()). */
        (yyval.expr) = expr_at(ast_method_call((yyvsp[-5].expr), (yyvsp[-3].text), (yyvsp[-1].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column);
      }
#line 6790 "src/parser.tab.c"
    break;

  case 282: /* postfix_expression: postfix_expression DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2533 "src/parser.y"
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
#line 6806 "src/parser.tab.c"
    break;

  case 283: /* comparison_operator: OP_EQ  */
#line 2547 "src/parser.y"
            { (yyval.text) = copy_const("="); }
#line 6812 "src/parser.tab.c"
    break;

  case 284: /* comparison_operator: OP_NE  */
#line 2548 "src/parser.y"
            { (yyval.text) = copy_const("!="); }
#line 6818 "src/parser.tab.c"
    break;

  case 285: /* comparison_operator: OP_GT  */
#line 2549 "src/parser.y"
            { (yyval.text) = copy_const(">"); }
#line 6824 "src/parser.tab.c"
    break;

  case 286: /* comparison_operator: OP_LT  */
#line 2550 "src/parser.y"
            { (yyval.text) = copy_const("<"); }
#line 6830 "src/parser.tab.c"
    break;

  case 287: /* comparison_operator: OP_GE  */
#line 2551 "src/parser.y"
            { (yyval.text) = copy_const(">="); }
#line 6836 "src/parser.tab.c"
    break;

  case 288: /* comparison_operator: OP_LE  */
#line 2552 "src/parser.y"
            { (yyval.text) = copy_const("<="); }
#line 6842 "src/parser.tab.c"
    break;

  case 289: /* comparison_operator: OP_NGT  */
#line 2553 "src/parser.y"
             { (yyval.text) = copy_const("!>"); }
#line 6848 "src/parser.tab.c"
    break;

  case 290: /* comparison_operator: OP_NLT  */
#line 2554 "src/parser.y"
             { (yyval.text) = copy_const("!<"); }
#line 6854 "src/parser.tab.c"
    break;

  case 291: /* comparison_operator: OP_NGE  */
#line 2555 "src/parser.y"
             { (yyval.text) = copy_const("!>="); }
#line 6860 "src/parser.tab.c"
    break;

  case 292: /* comparison_operator: OP_NLE  */
#line 2556 "src/parser.y"
             { (yyval.text) = copy_const("!<="); }
#line 6866 "src/parser.tab.c"
    break;

  case 293: /* primary: MODIFIER_VALUE  */
#line 2560 "src/parser.y"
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
#line 6889 "src/parser.tab.c"
    break;

  case 294: /* primary: DOT dot_field_name  */
#line 2581 "src/parser.y"
                         { (yyval.expr) = expr_at(ast_column((yyvsp[0].text)), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 6895 "src/parser.tab.c"
    break;

  case 295: /* primary: NUMBER  */
#line 2582 "src/parser.y"
             { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6901 "src/parser.tab.c"
    break;

  case 296: /* primary: WATCHERS LPAREN RPAREN  */
#line 2583 "src/parser.y"
                             { (yyval.expr) = expr_at(ast_call(copy_const("watchers"), ast_expr_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 6907 "src/parser.tab.c"
    break;

  case 297: /* primary: duration_terms  */
#line 2584 "src/parser.y"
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
#line 6936 "src/parser.tab.c"
    break;

  case 298: /* primary: STRING  */
#line 2608 "src/parser.y"
             { (yyval.expr) = expr_at(ast_string((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6942 "src/parser.tab.c"
    break;

  case 299: /* primary: variable_name ident_suffix  */
#line 2609 "src/parser.y"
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
#line 6964 "src/parser.tab.c"
    break;

  case 300: /* primary: QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2626 "src/parser.y"
                                                      {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident((yyvsp[-3].text), &library, &name);
        (yyval.expr) = expr_at(ast_qualified_call(library, name, (yyvsp[-1].expr_list)), (yylsp[-3]).first_line, (yylsp[-3]).first_column);
      }
#line 6975 "src/parser.tab.c"
    break;

  case 301: /* primary: ERROR_VALUE  */
#line 2632 "src/parser.y"
                  { (yyval.expr) = expr_at(ast_ident(copy_const("error")), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6981 "src/parser.tab.c"
    break;

  case 302: /* primary: TRUE  */
#line 2633 "src/parser.y"
           { (yyval.expr) = expr_at(ast_bool(1), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6987 "src/parser.tab.c"
    break;

  case 303: /* primary: FALSE  */
#line 2634 "src/parser.y"
            { (yyval.expr) = expr_at(ast_bool(0), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6993 "src/parser.tab.c"
    break;

  case 304: /* primary: NOTHING  */
#line 2635 "src/parser.y"
              { (yyval.expr) = expr_at(ast_null(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 6999 "src/parser.tab.c"
    break;

  case 305: /* primary: UNKNOWN_VALUE  */
#line 2636 "src/parser.y"
                    { (yyval.expr) = expr_at(ast_unknown(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7005 "src/parser.tab.c"
    break;

  case 306: /* primary: LPAREN expression RPAREN  */
#line 2637 "src/parser.y"
                               { (yyval.expr) = (yyvsp[-1].expr); (yyval.expr)->parenthesized = 1; }
#line 7011 "src/parser.tab.c"
    break;

  case 307: /* primary: LBRACKET optional_newlines RBRACKET  */
#line 2638 "src/parser.y"
                                          { (yyval.expr) = expr_at(ast_array(ast_expr_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 7017 "src/parser.tab.c"
    break;

  case 308: /* primary: LBRACKET optional_newlines array_argument_list optional_newlines RBRACKET  */
#line 2639 "src/parser.y"
                                                                                { (yyval.expr) = expr_at(ast_array((yyvsp[-2].expr_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 7023 "src/parser.tab.c"
    break;

  case 309: /* primary: record_literal  */
#line 2640 "src/parser.y"
                     { (yyval.expr) = (yyvsp[0].expr); }
#line 7029 "src/parser.tab.c"
    break;

  case 310: /* record_literal: LBRACE optional_newlines RBRACE  */
#line 2644 "src/parser.y"
                                      { (yyval.expr) = expr_at(ast_record(ast_record_field_list_empty()), (yylsp[-2]).first_line, (yylsp[-2]).first_column); }
#line 7035 "src/parser.tab.c"
    break;

  case 311: /* record_literal: LBRACE optional_newlines record_field_list optional_newlines RBRACE  */
#line 2645 "src/parser.y"
                                                                          { (yyval.expr) = expr_at(ast_record((yyvsp[-2].record_field_list)), (yylsp[-4]).first_line, (yylsp[-4]).first_column); }
#line 7041 "src/parser.tab.c"
    break;

  case 312: /* ident_suffix: %empty  */
#line 2649 "src/parser.y"
                          {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_NONE;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = ast_expr_list_empty();
      }
#line 7051 "src/parser.tab.c"
    break;

  case 313: /* ident_suffix: LPAREN argument_list_opt RPAREN  */
#line 2654 "src/parser.y"
                                      {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_CALL;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 7061 "src/parser.tab.c"
    break;

  case 314: /* ident_suffix: DOT dot_field_name ident_dot_suffix  */
#line 2659 "src/parser.y"
                                          {
        /* dot_field_name, not IDENT: a keyword is a legal FIELD name after a
         * dot, because nothing but a name can appear there. */
        (yyval.ident_suffix) = (yyvsp[0].ident_suffix);
        (yyval.ident_suffix).name = (yyvsp[-1].text);
      }
#line 7072 "src/parser.tab.c"
    break;

  case 315: /* ident_suffix: DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN  */
#line 2665 "src/parser.y"
                                                          {
        /* var.field.method(args): the lexer folds the trailing `field.method(` into
         * one QUALIFIED_IDENT, so after `var DOT` we see it directly. This is the
         * first-dot case that the postfix `DOT QUALIFIED_IDENT` rule cannot reach
         * (the variable_name/ident_suffix path claims the first dot). */
        (yyval.ident_suffix).kind = IDENT_SUFFIX_METHOD;
        (yyval.ident_suffix).name = (yyvsp[-3].text);
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 7086 "src/parser.tab.c"
    break;

  case 316: /* ident_dot_suffix: %empty  */
#line 2677 "src/parser.y"
             {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_FIELD;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = ast_expr_list_empty();
      }
#line 7096 "src/parser.tab.c"
    break;

  case 317: /* ident_dot_suffix: LPAREN argument_list_opt RPAREN  */
#line 2682 "src/parser.y"
                                      {
        (yyval.ident_suffix).kind = IDENT_SUFFIX_QUALIFIED_CALL;
        (yyval.ident_suffix).name = NULL;
        (yyval.ident_suffix).args = (yyvsp[-1].expr_list);
      }
#line 7106 "src/parser.tab.c"
    break;

  case 318: /* duration_terms: NUMBER IDENT  */
#line 2690 "src/parser.y"
                   {
        AstDuration duration = {0};
        char *bad = NULL;
        char *badfrac = NULL;
        (yyval.duration) = duration_add_unit(duration, (yyvsp[-1].numlit).value, (yyvsp[0].text), &bad, &badfrac);
        if (bad || badfrac) {
            if (bad) {
                duration_unit_error(ctx, bad, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                    (yylsp[0]).last_line, (yylsp[0]).last_column);
            } else {
                duration_frac_error(ctx, badfrac, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                    (yylsp[0]).last_line, (yylsp[0]).last_column);
            }
            (yyvsp[0].text) = NULL;      /* duration_add_unit took the unit */
            GB_REFUSE;
        }
      }
#line 7128 "src/parser.tab.c"
    break;

  case 319: /* duration_terms: duration_terms NUMBER IDENT  */
#line 2707 "src/parser.y"
                                  {
        char *bad = NULL;
        char *badfrac = NULL;
        (yyval.duration) = duration_add_unit((yyvsp[-2].duration), (yyvsp[-1].numlit).value, (yyvsp[0].text), &bad, &badfrac);
        if (bad || badfrac) {
            if (bad) {
                duration_unit_error(ctx, bad, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                    (yylsp[0]).last_line, (yylsp[0]).last_column);
            } else {
                duration_frac_error(ctx, badfrac, (yylsp[0]).first_line, (yylsp[0]).first_column,
                                    (yylsp[0]).last_line, (yylsp[0]).last_column);
            }
            (yyvsp[0].text) = NULL;      /* duration_add_unit took the unit */
            GB_REFUSE;
        }
      }
#line 7149 "src/parser.tab.c"
    break;

  case 320: /* argument_list_opt: %empty  */
#line 2726 "src/parser.y"
             { (yyval.expr_list) = ast_expr_list_empty(); }
#line 7155 "src/parser.tab.c"
    break;

  case 321: /* argument_list_opt: argument_list  */
#line 2727 "src/parser.y"
                    { (yyval.expr_list) = (yyvsp[0].expr_list); }
#line 7161 "src/parser.tab.c"
    break;

  case 322: /* argument_list: expression  */
#line 2731 "src/parser.y"
                 { (yyval.expr_list) = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[0].expr)); }
#line 7167 "src/parser.tab.c"
    break;

  case 323: /* argument_list: argument_list COMMA expression  */
#line 2732 "src/parser.y"
                                     { (yyval.expr_list) = ast_expr_list_append((yyvsp[-2].expr_list), (yyvsp[0].expr)); }
#line 7173 "src/parser.tab.c"
    break;

  case 324: /* array_argument_list: expression  */
#line 2736 "src/parser.y"
                 { (yyval.expr_list) = ast_expr_list_append(ast_expr_list_empty(), (yyvsp[0].expr)); }
#line 7179 "src/parser.tab.c"
    break;

  case 325: /* array_argument_list: array_argument_list COMMA optional_newlines expression  */
#line 2737 "src/parser.y"
                                                             { (yyval.expr_list) = ast_expr_list_append((yyvsp[-3].expr_list), (yyvsp[0].expr)); }
#line 7185 "src/parser.tab.c"
    break;

  case 326: /* parameter_list_opt: %empty  */
#line 2741 "src/parser.y"
             { (yyval.name_list) = ast_name_list_empty(); }
#line 7191 "src/parser.tab.c"
    break;

  case 327: /* parameter_list_opt: parameter_list  */
#line 2742 "src/parser.y"
                     { (yyval.name_list) = (yyvsp[0].name_list); }
#line 7197 "src/parser.tab.c"
    break;

  case 328: /* parameter_default: NUMBER  */
#line 2756 "src/parser.y"
             { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7203 "src/parser.tab.c"
    break;

  case 329: /* parameter_default: MINUS NUMBER  */
#line 2760 "src/parser.y"
                   { (yyval.expr) = expr_at(ast_number(-(yyvsp[0].numlit).value,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : -(yyvsp[0].numlit).exact,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : (yyvsp[0].numlit).is_exact,
                                             (yyvsp[0].numlit).exact == LLONG_MIN ? 0 : (yyvsp[0].numlit).scale),
                                  (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 7213 "src/parser.tab.c"
    break;

  case 330: /* parameter_default: PLUS NUMBER  */
#line 2765 "src/parser.y"
                  { (yyval.expr) = expr_at(ast_number((yyvsp[0].numlit).value, (yyvsp[0].numlit).exact, (yyvsp[0].numlit).is_exact, (yyvsp[0].numlit).scale), (yylsp[-1]).first_line, (yylsp[-1]).first_column); }
#line 7219 "src/parser.tab.c"
    break;

  case 331: /* parameter_default: STRING  */
#line 2766 "src/parser.y"
             { (yyval.expr) = expr_at(ast_string((yyvsp[0].text)), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7225 "src/parser.tab.c"
    break;

  case 332: /* parameter_default: TRUE  */
#line 2767 "src/parser.y"
           { (yyval.expr) = expr_at(ast_bool(1), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7231 "src/parser.tab.c"
    break;

  case 333: /* parameter_default: FALSE  */
#line 2768 "src/parser.y"
            { (yyval.expr) = expr_at(ast_bool(0), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7237 "src/parser.tab.c"
    break;

  case 334: /* parameter_default: NOTHING  */
#line 2769 "src/parser.y"
              { (yyval.expr) = expr_at(ast_null(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7243 "src/parser.tab.c"
    break;

  case 335: /* parameter_default: UNKNOWN_VALUE  */
#line 2770 "src/parser.y"
                    { (yyval.expr) = expr_at(ast_unknown(), (yylsp[0]).first_line, (yylsp[0]).first_column); }
#line 7249 "src/parser.tab.c"
    break;

  case 336: /* parameter_list: IDENT  */
#line 2774 "src/parser.y"
            { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 7255 "src/parser.tab.c"
    break;

  case 337: /* parameter_list: IDENT OP_EQ parameter_default  */
#line 2775 "src/parser.y"
                                    {
        (yyval.name_list) = ast_name_list_append_default(ast_name_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr));
      }
#line 7263 "src/parser.tab.c"
    break;

  case 338: /* parameter_list: parameter_list COMMA IDENT  */
#line 2778 "src/parser.y"
                                 { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 7269 "src/parser.tab.c"
    break;

  case 339: /* parameter_list: IDENT COLON type_lock  */
#line 2782 "src/parser.y"
                            {
        if (!type_lock_check(ctx, (yyvsp[-2].text), (yyvsp[0].type_lock).name, (yyvsp[0].type_lock).arg, (yylsp[0]).first_line, (yylsp[0]).first_column,
                             (yylsp[0]).last_line, (yylsp[0]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append(ast_name_list_empty(), (yyvsp[-2].text)), (yyvsp[0].type_lock));
      }
#line 7281 "src/parser.tab.c"
    break;

  case 340: /* parameter_list: IDENT COLON type_lock OP_EQ parameter_default  */
#line 2789 "src/parser.y"
                                                    {
        if (!type_lock_check(ctx, (yyvsp[-4].text), (yyvsp[-2].type_lock).name, (yyvsp[-2].type_lock).arg, (yylsp[-2]).first_line, (yylsp[-2]).first_column,
                             (yylsp[-2]).last_line, (yylsp[-2]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append_default(ast_name_list_empty(), (yyvsp[-4].text), (yyvsp[0].expr)), (yyvsp[-2].type_lock));
      }
#line 7293 "src/parser.tab.c"
    break;

  case 341: /* parameter_list: parameter_list COMMA IDENT COLON type_lock  */
#line 2796 "src/parser.y"
                                                 {
        if (!type_lock_check(ctx, (yyvsp[-2].text), (yyvsp[0].type_lock).name, (yyvsp[0].type_lock).arg, (yylsp[0]).first_line, (yylsp[0]).first_column,
                             (yylsp[0]).last_line, (yylsp[0]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append((yyvsp[-4].name_list), (yyvsp[-2].text)), (yyvsp[0].type_lock));
      }
#line 7305 "src/parser.tab.c"
    break;

  case 342: /* parameter_list: parameter_list COMMA IDENT COLON type_lock OP_EQ parameter_default  */
#line 2803 "src/parser.y"
                                                                         {
        if (!type_lock_check(ctx, (yyvsp[-4].text), (yyvsp[-2].type_lock).name, (yyvsp[-2].type_lock).arg, (yylsp[-2]).first_line, (yylsp[-2]).first_column,
                             (yylsp[-2]).last_line, (yylsp[-2]).last_column)) {
            GB_REFUSE;
        }
        (yyval.name_list) = ast_name_list_lock_last(ast_name_list_append_default((yyvsp[-6].name_list), (yyvsp[-4].text), (yyvsp[0].expr)), (yyvsp[-2].type_lock));
      }
#line 7317 "src/parser.tab.c"
    break;

  case 343: /* parameter_list: parameter_list COMMA IDENT OP_EQ parameter_default  */
#line 2810 "src/parser.y"
                                                         {
        (yyval.name_list) = ast_name_list_append_default((yyvsp[-4].name_list), (yyvsp[-2].text), (yyvsp[0].expr));
      }
#line 7325 "src/parser.tab.c"
    break;

  case 344: /* field_name: dot_field_name  */
#line 2825 "src/parser.y"
                     { (yyval.text) = (yyvsp[0].text); }
#line 7331 "src/parser.tab.c"
    break;

  case 345: /* field_name: STRING  */
#line 2832 "src/parser.y"
             { (yyval.text) = (yyvsp[0].text); }
#line 7337 "src/parser.tab.c"
    break;

  case 346: /* projection_names: dot_field_name  */
#line 2841 "src/parser.y"
                     { (yyval.name_list) = ast_name_list_append(ast_name_list_empty(), (yyvsp[0].text)); }
#line 7343 "src/parser.tab.c"
    break;

  case 347: /* projection_names: projection_names COMMA dot_field_name  */
#line 2842 "src/parser.y"
                                            { (yyval.name_list) = ast_name_list_append((yyvsp[-2].name_list), (yyvsp[0].text)); }
#line 7349 "src/parser.tab.c"
    break;

  case 348: /* dot_field_name: IDENT  */
#line 2846 "src/parser.y"
            { (yyval.text) = (yyvsp[0].text); }
#line 7355 "src/parser.tab.c"
    break;

  case 349: /* dot_field_name: AS  */
#line 2847 "src/parser.y"
                     { (yyval.text) = kw_name("as"); }
#line 7361 "src/parser.tab.c"
    break;

  case 350: /* dot_field_name: NEXT  */
#line 2848 "src/parser.y"
                     { (yyval.text) = kw_name("next"); }
#line 7367 "src/parser.tab.c"
    break;

  case 351: /* dot_field_name: STOP  */
#line 2849 "src/parser.y"
                     { (yyval.text) = kw_name("stop"); }
#line 7373 "src/parser.tab.c"
    break;

  case 352: /* dot_field_name: ERROR_VALUE  */
#line 2850 "src/parser.y"
                     { (yyval.text) = kw_name("error"); }
#line 7379 "src/parser.tab.c"
    break;

  case 353: /* dot_field_name: END  */
#line 2851 "src/parser.y"
                     { (yyval.text) = kw_name("end"); }
#line 7385 "src/parser.tab.c"
    break;

  case 354: /* dot_field_name: TO  */
#line 2852 "src/parser.y"
                     { (yyval.text) = kw_name("to"); }
#line 7391 "src/parser.tab.c"
    break;

  case 355: /* dot_field_name: IN  */
#line 2853 "src/parser.y"
                     { (yyval.text) = kw_name("in"); }
#line 7397 "src/parser.tab.c"
    break;

  case 356: /* dot_field_name: ON  */
#line 2854 "src/parser.y"
                     { (yyval.text) = kw_name("on"); }
#line 7403 "src/parser.tab.c"
    break;

  case 357: /* dot_field_name: NEW  */
#line 2855 "src/parser.y"
                     { (yyval.text) = kw_name("new"); }
#line 7409 "src/parser.tab.c"
    break;

  case 358: /* dot_field_name: EACH  */
#line 2856 "src/parser.y"
                     { (yyval.text) = kw_name("each"); }
#line 7415 "src/parser.tab.c"
    break;

  case 359: /* dot_field_name: WITH  */
#line 2857 "src/parser.y"
                     { (yyval.text) = kw_name("with"); }
#line 7421 "src/parser.tab.c"
    break;

  case 360: /* dot_field_name: WITHOUT  */
#line 2858 "src/parser.y"
                     { (yyval.text) = kw_name("without"); }
#line 7427 "src/parser.tab.c"
    break;

  case 361: /* dot_field_name: THEN  */
#line 2859 "src/parser.y"
                     { (yyval.text) = kw_name("then"); }
#line 7433 "src/parser.tab.c"
    break;

  case 362: /* dot_field_name: ELSE  */
#line 2860 "src/parser.y"
                     { (yyval.text) = kw_name("else"); }
#line 7439 "src/parser.tab.c"
    break;

  case 363: /* dot_field_name: FOR  */
#line 2861 "src/parser.y"
                     { (yyval.text) = kw_name("for"); }
#line 7445 "src/parser.tab.c"
    break;

  case 364: /* dot_field_name: IF  */
#line 2862 "src/parser.y"
                     { (yyval.text) = kw_name("if"); }
#line 7451 "src/parser.tab.c"
    break;

  case 365: /* dot_field_name: WHILE  */
#line 2863 "src/parser.y"
                     { (yyval.text) = kw_name("while"); }
#line 7457 "src/parser.tab.c"
    break;

  case 366: /* dot_field_name: DO  */
#line 2864 "src/parser.y"
                     { (yyval.text) = kw_name("do"); }
#line 7463 "src/parser.tab.c"
    break;

  case 367: /* dot_field_name: UNTIL  */
#line 2865 "src/parser.y"
                     { (yyval.text) = kw_name("until"); }
#line 7469 "src/parser.tab.c"
    break;

  case 368: /* dot_field_name: PRINT  */
#line 2866 "src/parser.y"
                     { (yyval.text) = kw_name("print"); }
#line 7475 "src/parser.tab.c"
    break;

  case 369: /* dot_field_name: RETURN  */
#line 2867 "src/parser.y"
                     { (yyval.text) = kw_name("return"); }
#line 7481 "src/parser.tab.c"
    break;

  case 370: /* dot_field_name: LOAD  */
#line 2868 "src/parser.y"
                     { (yyval.text) = kw_name("load"); }
#line 7487 "src/parser.tab.c"
    break;

  case 371: /* dot_field_name: USE  */
#line 2869 "src/parser.y"
                     { (yyval.text) = kw_name("use"); }
#line 7493 "src/parser.tab.c"
    break;

  case 372: /* dot_field_name: NOT  */
#line 2870 "src/parser.y"
                     { (yyval.text) = kw_name("not"); }
#line 7499 "src/parser.tab.c"
    break;

  case 373: /* dot_field_name: TRY  */
#line 2871 "src/parser.y"
                     { (yyval.text) = kw_name("try"); }
#line 7505 "src/parser.tab.c"
    break;

  case 374: /* dot_field_name: AND  */
#line 2872 "src/parser.y"
                     { (yyval.text) = kw_name("and"); }
#line 7511 "src/parser.tab.c"
    break;

  case 375: /* dot_field_name: OR  */
#line 2873 "src/parser.y"
                     { (yyval.text) = kw_name("or"); }
#line 7517 "src/parser.tab.c"
    break;

  case 376: /* dot_field_name: TRUE  */
#line 2874 "src/parser.y"
                     { (yyval.text) = kw_name("true"); }
#line 7523 "src/parser.tab.c"
    break;

  case 377: /* dot_field_name: FALSE  */
#line 2875 "src/parser.y"
                     { (yyval.text) = kw_name("false"); }
#line 7529 "src/parser.tab.c"
    break;

  case 378: /* dot_field_name: NOTHING  */
#line 2876 "src/parser.y"
                     { (yyval.text) = kw_name("nothing"); }
#line 7535 "src/parser.tab.c"
    break;

  case 379: /* dot_field_name: BREAK  */
#line 2877 "src/parser.y"
                     { (yyval.text) = kw_name("break"); }
#line 7541 "src/parser.tab.c"
    break;

  case 380: /* dot_field_name: CONTINUE  */
#line 2878 "src/parser.y"
                     { (yyval.text) = kw_name("continue"); }
#line 7547 "src/parser.tab.c"
    break;

  case 381: /* dot_field_name: GOTO  */
#line 2879 "src/parser.y"
                     { (yyval.text) = kw_name("goto"); }
#line 7553 "src/parser.tab.c"
    break;

  case 382: /* dot_field_name: GOSUB  */
#line 2880 "src/parser.y"
                     { (yyval.text) = kw_name("gosub"); }
#line 7559 "src/parser.tab.c"
    break;

  case 383: /* dot_field_name: SPAWN  */
#line 2881 "src/parser.y"
                     { (yyval.text) = kw_name("spawn"); }
#line 7565 "src/parser.tab.c"
    break;

  case 384: /* dot_field_name: EXPORT  */
#line 2882 "src/parser.y"
                     { (yyval.text) = kw_name("export"); }
#line 7571 "src/parser.tab.c"
    break;

  case 385: /* dot_field_name: LIBRARY  */
#line 2883 "src/parser.y"
                     { (yyval.text) = kw_name("library"); }
#line 7577 "src/parser.tab.c"
    break;

  case 386: /* dot_field_name: FUNCTION  */
#line 2884 "src/parser.y"
                     { (yyval.text) = kw_name("function"); }
#line 7583 "src/parser.tab.c"
    break;

  case 387: /* dot_field_name: MODIFIER  */
#line 2885 "src/parser.y"
                     { (yyval.text) = kw_name("modifier"); }
#line 7589 "src/parser.tab.c"
    break;

  case 388: /* dot_field_name: PROGRAM  */
#line 2886 "src/parser.y"
                     { (yyval.text) = kw_name("program"); }
#line 7595 "src/parser.tab.c"
    break;

  case 389: /* dot_field_name: WATCH  */
#line 2887 "src/parser.y"
                     { (yyval.text) = kw_name("watch"); }
#line 7601 "src/parser.tab.c"
    break;

  case 390: /* dot_field_name: WATCHERS  */
#line 2888 "src/parser.y"
                     { (yyval.text) = kw_name("watchers"); }
#line 7607 "src/parser.tab.c"
    break;

  case 391: /* dot_field_name: CONSIDER  */
#line 2889 "src/parser.y"
                     { (yyval.text) = kw_name("consider"); }
#line 7613 "src/parser.tab.c"
    break;

  case 392: /* dot_field_name: STEP  */
#line 2890 "src/parser.y"
                     { (yyval.text) = kw_name("step"); }
#line 7619 "src/parser.tab.c"
    break;

  case 393: /* dot_field_name: UNWATCH  */
#line 2891 "src/parser.y"
                     { (yyval.text) = kw_name("unwatch"); }
#line 7625 "src/parser.tab.c"
    break;

  case 394: /* dot_field_name: UNKNOWN_VALUE  */
#line 2892 "src/parser.y"
                     { (yyval.text) = kw_name("unknown"); }
#line 7631 "src/parser.tab.c"
    break;

  case 395: /* dot_field_name: DIM  */
#line 2893 "src/parser.y"
                     { (yyval.text) = kw_name("dim"); }
#line 7637 "src/parser.tab.c"
    break;

  case 396: /* record_field_list: field_name OP_EQ expression  */
#line 2897 "src/parser.y"
                                  { (yyval.record_field_list) = ast_record_field_list_append(ast_record_field_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7643 "src/parser.tab.c"
    break;

  case 397: /* record_field_list: field_name COLON expression  */
#line 2898 "src/parser.y"
                                  { (yyval.record_field_list) = ast_record_field_list_append(ast_record_field_list_empty(), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7649 "src/parser.tab.c"
    break;

  case 398: /* record_field_list: IDENT LPAREN field_policy RPAREN COLON expression  */
#line 2899 "src/parser.y"
                                                        { (yyval.record_field_list) = ast_record_field_list_append_policy(ast_record_field_list_empty(), (yyvsp[-5].text), (yyvsp[0].expr), (yyvsp[-3].field_policy).policy, (yyvsp[-3].field_policy).reset_expr); }
#line 7655 "src/parser.tab.c"
    break;

  case 399: /* record_field_list: record_field_list COMMA optional_newlines field_name OP_EQ expression  */
#line 2900 "src/parser.y"
                                                                            { (yyval.record_field_list) = ast_record_field_list_append((yyvsp[-5].record_field_list), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7661 "src/parser.tab.c"
    break;

  case 400: /* record_field_list: record_field_list COMMA optional_newlines field_name COLON expression  */
#line 2901 "src/parser.y"
                                                                            { (yyval.record_field_list) = ast_record_field_list_append((yyvsp[-5].record_field_list), (yyvsp[-2].text), (yyvsp[0].expr)); }
#line 7667 "src/parser.tab.c"
    break;

  case 401: /* record_field_list: record_field_list COMMA optional_newlines IDENT LPAREN field_policy RPAREN COLON expression  */
#line 2902 "src/parser.y"
                                                                                                  { (yyval.record_field_list) = ast_record_field_list_append_policy((yyvsp[-8].record_field_list), (yyvsp[-5].text), (yyvsp[0].expr), (yyvsp[-3].field_policy).policy, (yyvsp[-3].field_policy).reset_expr); }
#line 7673 "src/parser.tab.c"
    break;

  case 402: /* field_policy: IDENT  */
#line 2910 "src/parser.y"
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
#line 7705 "src/parser.tab.c"
    break;

  case 403: /* field_policy: IDENT expression  */
#line 2937 "src/parser.y"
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
#line 7726 "src/parser.tab.c"
    break;


#line 7730 "src/parser.tab.c"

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

#line 2960 "src/parser.y"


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
static int parse_source_reentrant_inner(const char *source, const char *path,
                                        int first_line,
                                        gb_diagnostics *diags, AstStmtList *out_program);

/* one parse, one segment of the node registry (ast.h) */
int parse_source_reentrant_at(const char *source, const char *path,
                              int first_line,
                              gb_diagnostics *diags, AstStmtList *out_program) {
    unsigned saved = ast_segment_begin(source, first_line);
    int result = parse_source_reentrant_inner(source, path, first_line, diags, out_program);
    ast_segment_end(saved);
    return result;
}

static int parse_source_reentrant_inner(const char *source, const char *path,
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
    /* up to `endwhile`, the longest word below: the bound was 6, so it never
       reached its check (gcc 13 on riscv64 saw the strcmp could not match) */
    if (n < 3 || n > 8) {
        return NULL;
    }
    char word[9];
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
