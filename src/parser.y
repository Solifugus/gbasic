%{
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


%}

%code requires {
#include "ast.h"
#include "parse_ctx.h"

typedef enum {
    IDENT_SUFFIX_NONE,
    IDENT_SUFFIX_CALL,
    IDENT_SUFFIX_FIELD,
    IDENT_SUFFIX_QUALIFIED_CALL,
    IDENT_SUFFIX_METHOD          /* var.field.method(args): a chained method call */
} AstIdentSuffixKind;

typedef struct {
    AstIdentSuffixKind kind;
    char *name;
    AstExprList args;
} AstIdentSuffix;

/* Parsed PBI per-field policy clause: `( copy | link | exclude | reset <expr> )` */
typedef struct {
    AstFieldPolicy policy;
    AstExpr *reset_expr;
} FieldPolicySpec;
}

%union {
    double number;
    /* A NUMBER LITERAL plus the exactness `yylex` determined from its digits.
     * `number` stays for anything that only needs the double. */
    struct { double value; long long exact; int is_exact; int scale; } numlit;
    char *text;
    AstExpr *expr;
    AstStmt *stmt;
    AstStmtList stmt_list;
    AstExprList expr_list;
    AstRecordFieldList record_field_list;
    AstConsiderBranchList consider_branch_list;
    AstNameList name_list;
    AstModifierUse modifier;
    AstModifierSignature modifier_signature;
    AstDuration duration;
    AstIdentSuffix ident_suffix;
    FieldPolicySpec field_policy;
    char op_char;   /* compound-assignment operator: + - * / */
    AstServerItem *server_item;
    AstServerItemList server_item_list;
    AstWindowItem *window_item;
    AstWindowItemList window_item_list;
    AstTypeLock type_lock;
    AstShapeField shape_field;
    AstShapeBody shape_body;
}

%token <numlit> NUMBER
%token <text> IDENT STRING LENS_CONTENT QUALIFIED_IDENT MODIFIER_PREFIX
/* A modifier NAMING A TYPE rather than applying to something -- the lexer
 * decides, which is what makes it free (docs/qt_gui_design.md §5.2). */
%token <text> MODIFIER_VALUE
/* The `window` block's opener, for the exact shape `window IDENT (`. It needs
 * its own token because sharing the server block's `IDENT IDENT (` head costs
 * 2 reduce/reduce; with it, the block measures ZERO. Nothing is reserved. */
%token WINDOW_OPEN
%token DATABASE_OPEN SQL_OPEN SHAPE_OPEN
%token <text> SQL_TEXT
/* `as` reaches the parser ONLY as a field name; everywhere else it is consumed
 * by the lexer's modifier/lens modes. Declared so it can join field_name --
 * before this it fell through to the token mapper's default arm and was
 * reported as an unexpected token rather than a keyword clash. */
%token AS
%token DIM
%token PLUS_EQ MINUS_EQ STAR_EQ SLASH_EQ
%token EXCLUDING INTERSECTING
%token IF CONSIDER_IF THEN ELSE CONSIDER_ELSE END END_CONSIDER PRINT TRUE FALSE NOTHING UNKNOWN_VALUE AND OR NOT TRY WITH NEW SPAWN FOR TO STEP DO UNTIL IN EACH WHILE CONSIDER BREAK CONTINUE FUNCTION RETURN GOTO GOSUB WATCH UNWATCH WAIT WITHOUT WATCHERS ON NEXT STOP ERROR_VALUE MODIFIER PROGRAM LIBRARY LOAD USE EXPORT
%token OP_EQ OP_NE OP_GT OP_LT OP_GE OP_LE OP_NGT OP_NLT OP_NGE OP_NLE
%token PLUS MINUS STAR SLASH LPAREN RPAREN LBRACKET RBRACKET LBRACE RBRACE COMMA COLON NEWLINE
%token PATH_LBRACE
%precedence IF_WITHOUT_ELSE
%precedence ELSE
%precedence NO_DOT
%left DOT
%define parse.error verbose
%define api.pure full
%param {gb_parse_ctx *ctx}
%locations
/* A pure parser keeps its error count in a local, `yynerrs`, which Bison
 * counts and this grammar never reads (errors go to ctx's sink); clang 20 says
 * "set but not used" of the generated parser. Read here, once, at the start. */
%initial-action { (void)yynerrs; }

/* Emitted after YYSTYPE/YYLTYPE are defined (so the pure-parser signatures are
 * legal here) and before yyparse — where the grammar actions that call
 * report_syntax_error live. */
%code {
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
}

/* A FAILED PARSE USED TO LEAK THE STATEMENTS IT HAD ALREADY BUILT. Bison drops
 * the semantic values left on its stack when a syntax error ends the parse, and
 * without a destructor "drops" means forgets: `gbasic bad.bas` leaked the whole
 * prefix before the bad token, and so did every rejected import.
 *
 * Harmless-looking at a few hundred bytes per process, and not harmless at a
 * PROMPT, where a failed parse is an ordinary event -- every question the
 * session answers (`1 + 2` is not a statement) goes through one, so the leak is
 * per line rather than per process and grows for as long as the session lasts.
 *
 * `program` is deliberately NOT in this list: its value is the one handed out
 * to the caller (ctx->parsed_program), and by the time bison accepts, every
 * statement_list has already been popped by its own reduction, so nothing here
 * can run on a value someone still owns. The other stmt_list nonterminals are
 * consumed by their parent rule on success and reachable only on failure. */
%destructor { ast_free_program($$); } statement_list consider_statement_list consider_else_opt if_block_tail if_inline_tail

%type <expr> not_expression
%type <stmt_list> program statement_list consider_statement_list consider_else_opt if_block_tail if_inline_tail
%type <text> for_end window_subject
%type <op_char> compound_op
%type <type_lock> type_lock
%type <window_item> window_item
%type <window_item_list> window_item_list
%type <stmt> window_block
%type <stmt> gsql_block shape_block
%type <shape_field> shape_field
%type <shape_body> shape_body
%type <stmt> statement assignment print_statement call_statement with_lock_statement for_each_statement do_loop_statement while_statement consider_statement consider_body_statement function_statement modifier_statement program_statement library_statement use_statement return_statement label_statement goto_statement gosub_statement break_statement continue_statement watch_statement unwatch_statement wait_statement without_watchers_statement on_error_statement error_statement if_statement inline_statement server_statement
%type <server_item> server_item
%type <server_item_list> server_item_list
%type <name_list> server_string_list
%type <expr> expression conditional_expression or_expression and_expression comparison_expression
%type <expr> additive_expression multiplicative_expression unary_expression postfix_expression primary lvalue record_literal set_expression
%type <expr_list> argument_list argument_list_opt array_argument_list
%type <text> field_name dot_field_name
%type <name_list> projection_names
%type <record_field_list> record_field_list
%type <field_policy> field_policy
%type <consider_branch_list> consider_branch_list
%type <expr> parameter_default
%type <name_list> parameter_list parameter_list_opt watch_target_list
%type <modifier> comparison_lens
%type <modifier_signature> modifier_signature
%type <duration> duration_terms
%type <ident_suffix> ident_suffix ident_dot_suffix
%type <text> modifier_name modifier_word modifier_context comparison_operator variable_name watch_target_path

/* Free semantic values discarded during error recovery. Without these, every
 * syntax error leaks the AST nodes / strings that were on the parser stack — which
 * matters now that gb_parse is called repeatedly on often-invalid source by
 * gbasic-lsp (per keystroke) and source_outline. Bison invokes a %destructor only
 * for symbols DISCARDED (popped on error / left on the stack at abort), never for
 * symbols consumed by a reduction, so these do not double-free values moved into a
 * parent node. Actions that both free a symbol and YYERROR null it first (below) so
 * the destructor's free is a no-op. POD types (number, duration, field_policy w/o
 * expr) need no destructor. */
%destructor { free($$); }                              <text>
%destructor { ast_free_expr($$); }                     <expr>
%destructor { ast_free_stmt($$); }                     <stmt>
%destructor { ast_free_expr_list($$); }                <expr_list>
%destructor { ast_free_record_field_list($$); }        <record_field_list>
%destructor { ast_free_consider_branch_list($$); }     <consider_branch_list>
%destructor { ast_free_name_list($$); }                <name_list>
%destructor { ast_free_modifier_use($$); }             <modifier>
%destructor { ast_free_modifier_signature($$); }       <modifier_signature>
%destructor { free($$.name); ast_free_expr_list($$.args); } <ident_suffix>
%destructor { ast_free_expr($$.reset_expr); }          <field_policy>
%destructor { AstServerItemList one = ast_server_item_list_append(ast_server_item_list_empty(), $$); ast_free_server_item_list(one); } <server_item>
%destructor { ast_free_server_item_list($$); }         <server_item_list>
%destructor { ast_type_lock_free($$); }               <type_lock>
%destructor { ast_free_shape_field($$); }             <shape_field>
%destructor { ast_free_shape_body($$); }              <shape_body>

/* Bison also treats THE START SYMBOL AS DISCARDED WHEN THE PARSE SUCCEEDS: on
 * YYACCEPT the cleanup loop pops the whole stack, `program` included. Its value
 * has already been handed to ctx->parsed_program (and thence to the caller's
 * out_program), so a destructor freeing it would free the finished AST out from
 * under the evaluator. This one deliberately does nothing -- ownership moved to
 * ctx. (A per-TYPE <stmt_list> destructor stood above until 2026-11-15; every
 * symbol of that type has its own, so bison never applied it and said so.) `program` is only ever on the stack after its own reduction, i.e.
 * one step from accepting, so exempting it leaks nothing on the error paths. */
%destructor { (void) $$; }                             program

%%

program
    : statement_list { ctx->parsed_program = $1; $$ = $1; }
    ;

statement_list
    : %empty { $$ = ast_stmt_list_empty(); }
    | statement_list NEWLINE { $$ = $1; }
    | statement_list statement { $$ = ast_stmt_list_append($1, $2); }
    ;

statement
    : assignment NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | print_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | call_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | with_lock_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | window_block { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | gsql_block { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | shape_block { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | for_each_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | while_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | do_loop_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | consider_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | function_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | modifier_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | program_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | library_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | use_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | watch_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | server_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | unwatch_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | wait_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | without_watchers_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | on_error_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | error_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | return_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | label_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | goto_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | gosub_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | break_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | continue_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | if_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    /* The QBasic refusal, now sited where it MEANS something: `dim` starting a
     * statement. Message byte-identical to the one yylex used to emit, so the
     * negative goldens do not move. Stated in both statement positions -- a
     * `dim` inside a `consider` body used to get this advice too, and losing
     * it there would be a regression dressed as a fix. */
    | DIM {
        $$ = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, @1.first_line, @1.first_column,
                            @1.last_line, @1.last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
    ;

assignment
    : lvalue OP_EQ expression {
        if ($1->kind == AST_EXPR_IDENT) {
            bound_note(ctx, $1->as.ident, @1.first_line);
        }
        $$ = ast_assign($1, ast_modifier_none(), $3);
      }
    /* `x op= e` is exactly `x = x op e`, inheriting every type rule and every
     * refusal the operator already has -- `a += [1]` fails the way
     * `a = a + [1]` does. The operator rides the assign node rather than being
     * desugared here, so the target is built once and evaluated once. */
    | lvalue compound_op expression { $$ = ast_assign_op($1, ast_modifier_none(), $3, $2); }
    | lvalue comparison_lens compound_op expression {
        if (!is_modifier_target_expr($1)) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        $$ = ast_assign_op($1, $2, $4, $3);
      }
    /* PLAT-BRACE: the assignment clause in braces. A brace cannot open a call,
     * so unlike the paren spelling this needs no lookahead to recognize --
     * which is the whole reason the paren form was retired. */
    /* `x:number = e` locks x to a data type (docs/typed_variables_design.md).
     * A label is `name :` and then a NEWLINE, so the token after the colon
     * decides and the grammar stays at zero conflicts. A variable only: record
     * fields and loop variables are not locked in the first version. */
    | variable_name COLON type_lock OP_EQ expression {
        size_t before;
        if (!type_lock_check_body(ctx, $1, $3.name, $3.arg, @3.first_line, @3.first_column,
                                  @3.last_line, @3.last_column, &before)) {
            GB_REFUSE;
        }
        bound_note(ctx, $1, @1.first_line);
        $$ = ast_assign_locked(expr_at(ast_ident($1), @1.first_line, @1.first_column), $3, $5);
        shape_ref_slot(ctx, before, &$$->as.assign.lock);
      }
    | lvalue comparison_lens OP_EQ expression {
        if (!is_modifier_target_expr($1)) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "modifier target must be a variable, field, or index");
            GB_REFUSE;
        }
        $$ = ast_assign($1, $2, $4);
      }
    ;

/* The type a lock names. Checked by type_lock_check where the lock is used,
 * because the suggested spelling names the variable. */
type_lock
    : IDENT { $$ = ast_type_lock($1, NULL, @1.first_line, @1.first_column); }
    | IDENT LPAREN IDENT RPAREN { $$ = ast_type_lock($1, $3, @1.first_line, @1.first_column); }
    /* a vector's dimension (docs/vectors_design.md §5): the literal as written
       when it is a whole number, so the check can refuse anything else */
    | IDENT LPAREN NUMBER RPAREN {
        char digits[64];
        if ($3.is_exact && $3.exact >= 0) {
            snprintf(digits, sizeof digits, "%lld", $3.exact);
        } else {
            snprintf(digits, sizeof digits, "%.17g", $3.value);
        }
        $$ = ast_type_lock($1, kw_name(digits), @1.first_line, @1.first_column);
    }
    ;

compound_op
    : PLUS_EQ  { $$ = '+'; }
    | MINUS_EQ { $$ = '-'; }
    | STAR_EQ  { $$ = '*'; }
    | SLASH_EQ { $$ = '/'; }
    ;

lvalue
    : variable_name %prec NO_DOT { $$ = expr_at(ast_ident($1), @1.first_line, @1.first_column); }
    | lvalue LBRACKET expression RBRACKET %prec NO_DOT { $$ = expr_at(ast_index($1, $3), @2.first_line, @2.first_column); }
    /* `shop.line[17, 2] = { item: "pad" }`: a G-SQL path's key written
     * through (docs/gsql_paths_design.md §4). Measured 2026-11-17: 0 new
     * conflicts. */
    | lvalue LBRACKET expression COMMA argument_list RBRACKET %prec NO_DOT {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), $3);
        for (size_t i = 0; i < $5.count; i++) {
            items = ast_expr_list_append(items, $5.items[i]);
        }
        free($5.items);
        $$ = expr_at(ast_index_list($1, items), @2.first_line, @2.first_column);
      }
    | lvalue DOT dot_field_name %prec NO_DOT { $$ = expr_at(ast_field($1, $3), @2.first_line, @2.first_column); }
    ;

variable_name
    : IDENT %prec NO_DOT { $$ = $1; }
    | END %prec NO_DOT { $$ = copy_const("end"); }
    | NEXT %prec NO_DOT { $$ = copy_const("next"); }
    /* `end` and `next` never START a statement -- they only close one -- so
     * they stay usable as ordinary names. `until` was here too until
     * 2026-08-27, and could not stay: once `do ... until c` closes the loop
     * without `loop` in front, `until` IS statement-initial, and it collides
     * with `until[0] = 5` and `until{USD} = 9.95` on the `[`/`{` lookahead.
     * That is the price of dropping `loop`, and it was paid deliberately.
     * `loop` itself is no longer a keyword in any position -- see lexer.c. */
    ;

comparison_lens
    : LBRACE { lexer_begin_lens_content(ctx->active_lexer); } LENS_CONTENT RBRACE {
        $$ = parse_modifier_use($3);
      }
    /* A bare one-word clause never reaches the lens mode above, because the
     * LEXER recognises `{ IDENT }` and hands over one token carrying the name
     * (see src/lexer.c). That is what buys the INLINE form below at zero
     * grammar conflicts, and it means the clause spelling every program
     * already uses -- `x {date}= s`, `p {USD}= 19.99` -- arrives here. */
    | MODIFIER_PREFIX { $$ = parse_modifier_use($1); }
    ;

modifier_name
    : modifier_word { $$ = $1; }
    | modifier_name modifier_word { $$ = join_words($1, $2); }
    ;

modifier_word
    : IDENT { $$ = $1; }
    | TO { $$ = copy_const("to"); }
    | END { $$ = copy_const("end"); }
    | NEXT { $$ = copy_const("next"); }
    ;

print_statement
    : PRINT expression { $$ = ast_print($2); }
      /* PLAT-STDERR: the same statement with a named destination. `to` cannot
       * begin an expression, so the two alternatives are distinguishable at the
       * token right after PRINT and no conflict is introduced. Both existing
       * keywords are reused, so no identifier that was legal before stops being
       * legal now. */
    | PRINT TO ERROR_VALUE expression { $$ = ast_print_error($4); }
    ;

call_statement
    : IDENT LPAREN argument_list_opt RPAREN { $$ = ast_expr_stmt(ast_call($1, $3)); }
    /* `try conn.write(b)` alone: best-effort work whose value nobody wants,
       the cleanup `try` exists for. Its own first token, so no conflict. */
    | TRY expression { $$ = ast_expr_stmt(expr_at(ast_unary(copy_const("try"), $2), @1.first_line, @1.first_column)); }
    | QUALIFIED_IDENT LPAREN argument_list_opt RPAREN {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident($1, &library, &name);
        $$ = ast_expr_stmt(ast_qualified_call(library, name, $3));
      }
    | lvalue DOT IDENT LPAREN argument_list_opt RPAREN {
        /* Bare chained-method-call statement with an lvalue receiver ending in a
         * plain IDENT method (e.g. a[0].show()). */
        $$ = ast_expr_stmt(expr_at(ast_method_call($1, $3, $5), @2.first_line, @2.first_column));
      }
    | lvalue DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN {
        /* Bare chained-method-call statement where the lexer folded the trailing
         * `field.method(` into one QUALIFIED_IDENT (e.g. holder.widget.present()). */
        char *field = NULL;
        char *method = NULL;
        split_qualified_ident($3, &field, &method);
        AstExpr *recv = expr_at(ast_field($1, field), @2.first_line, @2.first_column);
        $$ = ast_expr_stmt(expr_at(ast_method_call(recv, method, $5), @2.first_line, @2.first_column));
      }
    | ERROR_VALUE DOT IDENT LPAREN argument_list_opt RPAREN {
        size_t length = strlen("error.") + strlen($3);
        char *name = malloc(length + 1);
        if (!name) {
            abort();
        }
        snprintf(name, length + 1, "error.%s", $3);
        free($3);
        $$ = ast_expr_stmt(ast_call(name, $5));
      }
    ;

with_lock_statement
    : WITH IDENT LPAREN expression RPAREN NEWLINE statement_list END WITH NEWLINE {
        /* The opener word is recognised by POSITION, not reserved -- the same
         * technique the `server` block's verbs use -- so `lock` and
         * `principal` both stay ordinary identifiers. A second accepted word
         * is a semantic check, not a grammar change: 0 new conflicts. */
        int is_lock = strcmp($2, "lock") == 0;
        int is_principal = strcmp($2, "principal") == 0;
        if (!is_lock && !is_principal) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected lock or principal in a with block");
            free($2);
            $2 = NULL;
            GB_REFUSE;
        }
        free($2);
        $$ = is_lock ? ast_with_lock($4, $7) : ast_with_principal($4, $7);
      }
    ;

/* PLAT-NEXT: BASIC's own terminator, beside the house `end <opener>` form.
 * Both spellings stay -- 410 `end for` sites do not move, and `next` costs
 * nothing to admit: it is not statement-initial, so it stays usable as an
 * ordinary variable name (see `variable_name`). Measured: 0 new conflicts.
 *
 * The optional name must MATCH the loop it closes. Classic BASIC let `next x`
 * close an inner `y` loop by implicitly closing both, which turns a one-letter
 * typo into a silent change of program structure; here it is refused. */
for_end
    : END FOR NEWLINE            { $$ = NULL; }
    | NEXT NEWLINE               { $$ = NULL; }
    | NEXT variable_name NEWLINE { $$ = $2; }
    ;

for_each_statement
    : FOR IDENT IN expression NEWLINE statement_list for_end {
        if (!for_end_matches(ctx, $2, $7, @7.first_line, @7.first_column)) { GB_REFUSE; }
        bound_note(ctx, $2, @2.first_line);
        $$ = ast_for_each($2, NULL, $4, $6);
      }
    | FOR EACH IDENT IN expression NEWLINE statement_list for_end {
        if (!for_end_matches(ctx, $3, $8, @8.first_line, @8.first_column)) { GB_REFUSE; }
        bound_note(ctx, $3, @3.first_line);
        $$ = ast_for_each($3, NULL, $5, $7);
      }
    /* `for each item, i in list` -- the element AND its position.
     *
     * gBASIC has no references, so a loop body cannot write through the
     * element variable: `item.x = 1` mutates a copy and is silently lost. The
     * index is what makes the write expressible, because `list[i] = item` is
     * an lvalue PATH and those write in place. Iteration is over a SNAPSHOT
     * (the array value is evaluated once, and a write detaches the variable's
     * store through copy-on-write), so writing back while walking is safe and
     * terminating -- appending inside the loop does not extend it.
     *
     * One lookahead past the name settles which form this is: COMMA here, IN
     * for the plain element form, OP_EQ for the counted loop. No conflicts. */
    | FOR IDENT COMMA IDENT IN expression NEWLINE statement_list for_end {
        if (!for_each_index_distinct(ctx, $2, $4, @4.first_line, @4.first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, $2, $9, @9.first_line, @9.first_column)) { GB_REFUSE; }
        bound_note(ctx, $2, @2.first_line);
        bound_note(ctx, $4, @4.first_line);
        $$ = ast_for_each($2, $4, $6, $8);
      }
    | FOR EACH IDENT COMMA IDENT IN expression NEWLINE statement_list for_end {
        if (!for_each_index_distinct(ctx, $3, $5, @5.first_line, @5.first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, $3, $10, @10.first_line, @10.first_column)) { GB_REFUSE; }
        bound_note(ctx, $3, @3.first_line);
        bound_note(ctx, $5, @5.first_line);
        $$ = ast_for_each($3, $5, $7, $9);
      }
    /* `for each x:number in xs` (Matthew, 2026-11-25): each element bound as
     * `x:number = element` binds it, the lock checked here as an
     * assignment's is. COLON after the name is the one lookahead that tells
     * these from the forms above, so no conflicts. */
    | FOR IDENT COLON type_lock IN expression NEWLINE statement_list for_end {
        size_t before;
        if (!type_lock_check_body(ctx, $2, $4.name, $4.arg, @4.first_line, @4.first_column,
                                  @4.last_line, @4.last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, $2, @2.first_line);
        if (!for_end_matches(ctx, $2, $9, @9.first_line, @9.first_column)) { GB_REFUSE; }
        $$ = ast_for_each_locked($2, $4, NULL, $6, $8);
        shape_ref_slot(ctx, before, &$$->as.for_each.lock);
      }
    | FOR EACH IDENT COLON type_lock IN expression NEWLINE statement_list for_end {
        size_t before;
        if (!type_lock_check_body(ctx, $3, $5.name, $5.arg, @5.first_line, @5.first_column,
                                  @5.last_line, @5.last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, $3, @3.first_line);
        if (!for_end_matches(ctx, $3, $10, @10.first_line, @10.first_column)) { GB_REFUSE; }
        $$ = ast_for_each_locked($3, $5, NULL, $7, $9);
        shape_ref_slot(ctx, before, &$$->as.for_each.lock);
      }
    | FOR IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end {
        size_t before;
        if (!type_lock_check_body(ctx, $2, $4.name, $4.arg, @4.first_line, @4.first_column,
                                  @4.last_line, @4.last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, $2, @2.first_line);
        bound_note(ctx, $6, @6.first_line);
        if (!for_each_index_distinct(ctx, $2, $6, @6.first_line, @6.first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, $2, $11, @11.first_line, @11.first_column)) { GB_REFUSE; }
        $$ = ast_for_each_locked($2, $4, $6, $8, $10);
        shape_ref_slot(ctx, before, &$$->as.for_each.lock);
      }
    | FOR EACH IDENT COLON type_lock COMMA IDENT IN expression NEWLINE statement_list for_end {
        size_t before;
        if (!type_lock_check_body(ctx, $3, $5.name, $5.arg, @5.first_line, @5.first_column,
                                  @5.last_line, @5.last_column, &before)) { GB_REFUSE; }
        bound_note(ctx, $3, @3.first_line);
        bound_note(ctx, $7, @7.first_line);
        if (!for_each_index_distinct(ctx, $3, $7, @7.first_line, @7.first_column)) { GB_REFUSE; }
        if (!for_end_matches(ctx, $3, $12, @12.first_line, @12.first_column)) { GB_REFUSE; }
        $$ = ast_for_each_locked($3, $5, $7, $9, $11);
        shape_ref_slot(ctx, before, &$$->as.for_each.lock);
      }
    /* Counted loop. `to` is INCLUSIVE, as every BASIC has had it, and `step`
     * defaults to 1. Distinguished from `for each`/`for ... in` by the token
     * after the name -- OP_EQ here, IN there -- so one lookahead settles it. */
    | FOR IDENT OP_EQ expression TO expression NEWLINE statement_list for_end {
        if (!for_end_matches(ctx, $2, $9, @9.first_line, @9.first_column)) { GB_REFUSE; }
        bound_note(ctx, $2, @2.first_line);
        $$ = ast_for_range($2, $4, $6, NULL, $8);
      }
    | FOR IDENT OP_EQ expression TO expression STEP expression NEWLINE statement_list for_end {
        if (!for_end_matches(ctx, $2, $11, @11.first_line, @11.first_column)) { GB_REFUSE; }
        bound_note(ctx, $2, @2.first_line);
        $$ = ast_for_range($2, $4, $6, $8, $10);
      }
    ;

do_loop_statement
    /* POST-test loop: the body always runs at least once. `while ... end while`
     * already covers the pre-test case, so only this one was missing.
     *
     * ONE FORM, and `until` is a STOP condition. A continue-condition spelling
     * was carried until 2026-08-27 and removed, for two reasons that turned out
     * to be the same reason. It is redundant -- `loop while c` is `until not c`,
     * and gBASIC has `!<`/`!>` for the single-comparison case. And it FORCED THE
     * `loop` KEYWORD: `do ... while c` is ambiguous with a body whose next
     * statement is a nested `while c ... end while`, because both readings are
     * complete programs and the `end while` that separates them can be
     * arbitrarily far ahead. Measured: 32 reduce/reduce conflicts, and dropping
     * the until form does not help -- the ambiguity is with the nested
     * statement, not with the other terminator. `until` never begins a
     * statement, so it needs no opening keyword and `loop` is gone. */
    : DO NEWLINE statement_list UNTIL expression NEWLINE {
        $$ = ast_do_loop($3, $5);
      }
    ;

while_statement
    : WHILE expression NEWLINE statement_list END WHILE NEWLINE {
        $$ = ast_while($2, $4);
      }
    ;

consider_statement
    : CONSIDER expression NEWLINE consider_branch_list consider_else_opt END_CONSIDER NEWLINE {
        $$ = ast_consider($2, $4, $5);
      }
    ;

consider_branch_list
    : CONSIDER_IF expression THEN NEWLINE consider_statement_list {
        $$ = ast_consider_branch_list_append(ast_consider_branch_list_empty(), $2, $5);
      }
    | consider_branch_list CONSIDER_IF expression THEN NEWLINE consider_statement_list {
        $$ = ast_consider_branch_list_append($1, $3, $6);
      }
    ;

consider_else_opt
    : %empty { $$ = ast_stmt_list_empty(); }
    | CONSIDER_ELSE NEWLINE consider_statement_list { $$ = $3; }
    ;

consider_statement_list
    : %empty { $$ = ast_stmt_list_empty(); }
    | consider_statement_list NEWLINE { $$ = $1; }
    | consider_statement_list consider_body_statement { $$ = ast_stmt_list_append($1, $2); }
    ;

consider_body_statement
    : assignment NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | print_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | call_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | with_lock_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | window_block { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | for_each_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | while_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | do_loop_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | consider_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | function_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | modifier_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | program_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | library_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | use_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | watch_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | unwatch_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | wait_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | without_watchers_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | on_error_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | error_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | return_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | label_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | goto_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | gosub_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | break_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | continue_statement NEWLINE { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | if_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    /* The QBasic refusal, now sited where it MEANS something: `dim` starting a
     * statement. Message byte-identical to the one yylex used to emit, so the
     * negative goldens do not move. Stated in both statement positions -- a
     * `dim` inside a `consider` body used to get this advice too, and losing
     * it there would be a regression dressed as a fix. */
    | DIM {
        $$ = NULL;      /* never read: YYERROR unwinds. Set so bison does not
                         * report an unset value and grow the warning list. */
        report_syntax_error(ctx, @1.first_line, @1.first_column,
                            @1.last_line, @1.last_column,
                            "`dim` is not a gBASIC statement; assign to create a variable (x = 0)");
        GB_REFUSE;
      }
    ;

function_statement
    : FUNCTION IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE {
        body_note(ctx, $4, @1.first_line, @10.last_line);
        $$ = ast_function($2, $4, $7);
      }
    | FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END FUNCTION NEWLINE {
        /* Dotted name: define-and-attach sugar. ast_function splits obj.method. */
        body_note(ctx, $4, @1.first_line, @10.last_line);
        $$ = ast_function($2, $4, $7);
      }
    /* `function f(...):number`, an optional return type: every `return` with a
     * value converts into it or is refused (docs/typed_variables_design.md
     * rule 9). Both function forms; zero conflicts. */
    | FUNCTION IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE {
        char who[160];
        snprintf(who, sizeof who, "%s(...)", $2);
        if (!type_lock_check(ctx, who, $7.name, $7.arg, @7.first_line, @7.first_column,
                             @7.last_line, @7.last_column)) {
            GB_REFUSE;
        }
        body_note(ctx, $4, @1.first_line, @12.last_line);
        $$ = ast_function_returning($2, $4, $7, $9);
      }
    | FUNCTION QUALIFIED_IDENT LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END FUNCTION NEWLINE {
        char who[160];
        snprintf(who, sizeof who, "%s(...)", $2);
        if (!type_lock_check(ctx, who, $7.name, $7.arg, @7.first_line, @7.first_column,
                             @7.last_line, @7.last_column)) {
            GB_REFUSE;
        }
        body_note(ctx, $4, @1.first_line, @12.last_line);
        $$ = ast_function_returning($2, $4, $7, $9);
      }
    ;

modifier_statement
    : MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE {
        $$ = ast_modifier($2.name, $2.params, $4, 0, $6);
      }
    | EXPORT MODIFIER modifier_signature FOR modifier_context NEWLINE statement_list END MODIFIER NEWLINE {
        $$ = ast_modifier($3.name, $3.params, $5, 1, $7);
      }
    ;

program_statement
    : PROGRAM IDENT LPAREN parameter_list_opt RPAREN NEWLINE statement_list END PROGRAM NEWLINE {
        body_note(ctx, $4, @1.first_line, @10.last_line);
        $$ = ast_program($2, $4, $7);
      }
    ;

library_statement
    : LIBRARY IDENT NEWLINE statement_list END LIBRARY NEWLINE {
        $$ = ast_library($2, $4);
      }
    ;

use_statement
    : USE IDENT { $$ = ast_use($2, NULL, NULL); }
    | LOAD IDENT { $$ = ast_use($2, NULL, NULL); }
    | USE STRING { $$ = ast_use($2, NULL, NULL); }
    | LOAD STRING { $$ = ast_use($2, NULL, NULL); }
    | LOAD IDENT AS IDENT { $$ = ast_use($2, NULL, $4); }
    | USE IDENT IDENT STRING {
        if (strcmp($3, "from") != 0) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected from in use statement");
            free($2);
            free($3);
            free($4);
            $2 = NULL;
            $3 = NULL;
            $4 = NULL;
            GB_REFUSE;
        }
        free($3);
        $$ = ast_use($2, $4, NULL);
      }
    | LOAD IDENT IDENT STRING {
        if (strcmp($3, "from") != 0) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected from in load statement");
            free($2);
            free($3);
            free($4);
            $2 = NULL;
            $3 = NULL;
            $4 = NULL;
            GB_REFUSE;
        }
        free($3);
        $$ = ast_use($2, $4, NULL);
      }
    | LOAD IDENT IDENT STRING AS IDENT {
        if (strcmp($3, "from") != 0) {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "expected from in load statement");
            free($2);
            free($3);
            free($4);
            free($6);
            $2 = NULL;
            $3 = NULL;
            $4 = NULL;
            $6 = NULL;
            GB_REFUSE;
        }
        free($3);
        $$ = ast_use($2, $4, $6);
      }
    ;

modifier_signature
    : modifier_name { $$ = ast_modifier_signature($1, ast_name_list_empty()); }
    | modifier_name LPAREN parameter_list_opt RPAREN { $$ = ast_modifier_signature($1, $3); }
    ;

modifier_context
    : IDENT { $$ = $1; }
    ;

watch_statement
    : WATCH LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE {
        $$ = ast_watch(NULL, $3, $6);
      }
    | WATCH watch_target_list NEWLINE statement_list END WATCH NEWLINE {
        $$ = ast_watch(NULL, $2, $4);
      }
    /* The NAMED form: `watch doubler(a, b)` registers the watcher AND binds
     * `doubler` to a first-class watcher value. After `WATCH IDENT` the
     * lookahead decides: '(' can only continue this form (a target path never
     * contains one), so bison's default shift resolves the overlap with the
     * paren-free anonymous form correctly. */
    | WATCH IDENT LPAREN watch_target_list RPAREN NEWLINE statement_list END WATCH NEWLINE {
        $$ = ast_watch($2, $4, $7);
      }
    ;

unwatch_statement
    : UNWATCH expression { $$ = ast_unwatch($2); }
    ;

/* wait until <condition> [for <limit>]: the event loop runs from here until
 * the condition is true (docs/watch_scope_design.md §4). WAIT is a token only
 * when `until` follows, so no other `wait` is claimed. */
wait_statement
    : WAIT UNTIL expression { $$ = ast_wait($3, NULL); }
    | WAIT UNTIL expression FOR expression { $$ = ast_wait($3, $5); }
    ;

watch_target_list
    : watch_target_path { $$ = ast_name_list_append(ast_name_list_empty(), $1); }
    | watch_target_list COMMA watch_target_path { $$ = ast_name_list_append($1, $3); }
    ;

/* PLAT-WEB-5: the declarative server block (docs/plat-web-design-draft.md §2).
 *
 * ZERO reserved words -- one better than the draft's "exactly one". The head is
 * a generic IDENT IDENT production ("server" is checked by the load-time
 * validation pass, not the grammar), because by the time this grammar was
 * written the layer beneath the sugar had made `server` load-bearing
 * vocabulary: `server = webserver.listen(...)` appears in stdlib/web.bas and
 * thirty-odd fixtures, and a reserved word would have broken all of it. The
 * body words -- verbs, directives, `web`, hook names -- are ordinary IDENTs
 * validated semantically (draft §3), so adding PUT or a websocket kind never
 * touches this file. `on` rides the token the language already reserves.
 *
 * Head options are a record_field_list, and the validation pass restricts the
 * VALUES to literals: that restriction is what makes every §8 load-time check
 * (duplicate host, port collision, worker count) statically decidable. */
server_statement
    : IDENT IDENT LPAREN record_field_list RPAREN NEWLINE
      { $<stmt>$ = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, $1, @1.first_line, @1.first_column); }
      server_item_list END IDENT NEWLINE {
        ctx->bad_block_word[0] = '\0';
        $$ = ast_server($1, $2, $4, $8, $10);
      }
    | IDENT IDENT LPAREN RPAREN NEWLINE
      { $<stmt>$ = NULL;   /* the mid-rule carries no value; typed so bison stays quiet */
        server_head_note(ctx, $1, @1.first_line, @1.first_column); }
      server_item_list END IDENT NEWLINE {
        ctx->bad_block_word[0] = '\0';
        $$ = ast_server($1, $2, ast_record_field_list_empty(), $7, $9);
      }
    ;

/* THE `window` BLOCK. Parsed into data and validated in one load-time pass,
 * the treatment the `server` block already gets -- so the whole declarative
 * surface is testable with no display, which is what let `web.routes` be proven
 * with no socket.
 *
 * EVERY HEAD SHAPE DECIDES ON ITS OWN WHETHER A BODY FOLLOWS. That is the
 * discipline that makes the server block cost zero conflicts, and obeying it is
 * why `stretch()` carries parentheses and why options are always parenthesised.
 * Ten shapes were measured; see docs/qt_gui_design.md §5.2 for all of them. */
/* A SHAPE (docs/shapes_design.md §2): `shape NAME` (a lexer trigger, so the
 * word is not reserved), then one field per line, each written as a typed
 * variable is, and the shape's methods; `end shape`. Anything else in the
 * body is a syntax error, and stays one: a contract's `invariant` line goes
 * here after 1.0 (§9), so 1.0 must not give it a meaning. */
shape_block
    : SHAPE_OPEN IDENT NEWLINE shape_body END IDENT NEWLINE {
        if (strcmp($6, "shape") != 0) {
            char message[160];
            snprintf(message, sizeof message, "a shape ends with `end shape`, not `end %s`", $6);
            report_syntax_error(ctx, @6.first_line, @6.first_column, @6.last_line, @6.last_column, message);
            GB_REFUSE;
        }
        free($6);
        shape_decl_note(ctx, $2);
        $$ = ast_shape($2, $4.fields, $4.methods, $4.method_count, @1.first_line, @1.first_column);
      }
    ;

shape_body
    : %empty { $$ = ast_shape_body_empty(); }
    | shape_body NEWLINE { $$ = $1; }
    | shape_body shape_field { $$ = ast_shape_body_add_field($1, $2); }
    | shape_body function_statement {
        if ($2->as.function.object) {
            report_syntax_error(ctx, @2.first_line, @2.first_column, @2.first_line, @2.first_column,
                                "a method in a shape is named alone: write `function deposit(...)`, "
                                "and it is the shape's own");
            GB_REFUSE;
        }
        $$ = ast_shape_body_add_method($1, ast_stmt_span($2, @2.first_line, @2.first_column,
                                                          @2.last_line, @2.last_column));
      }
    ;

shape_field
    : dot_field_name COLON type_lock NEWLINE {
        if (!type_lock_check_as(ctx, $1, $3.name, $3.arg, @3.first_line, @3.first_column,
                                @3.last_line, @3.last_column, 1)) { GB_REFUSE; }
        $$ = (AstShapeField){ $1, $3, NULL, AST_FIELD_POLICY_COPY, NULL, @1.first_line, @1.first_column };
      }
    | dot_field_name COLON type_lock OP_EQ expression NEWLINE {
        if (!type_lock_check_as(ctx, $1, $3.name, $3.arg, @3.first_line, @3.first_column,
                                @3.last_line, @3.last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, $1, $5, @5.first_line, @5.first_column, @5.last_line,
                                 @5.last_column)) { GB_REFUSE; }
        $$ = (AstShapeField){ $1, $3, $5, AST_FIELD_POLICY_COPY, NULL, @1.first_line, @1.first_column };
      }
    | dot_field_name OP_EQ expression NEWLINE {
        if (!shape_default_check(ctx, $1, $3, @3.first_line, @3.first_column, @3.last_line,
                                 @3.last_column)) { GB_REFUSE; }
        $$ = (AstShapeField){ $1, ast_type_lock(NULL, NULL, 0, 0), $3, AST_FIELD_POLICY_COPY, NULL,
                              @1.first_line, @1.first_column };
      }
    | dot_field_name LPAREN field_policy RPAREN COLON type_lock NEWLINE {
        if (!type_lock_check_as(ctx, $1, $6.name, $6.arg, @6.first_line, @6.first_column,
                                @6.last_line, @6.last_column, 1)) { GB_REFUSE; }
        $$ = (AstShapeField){ $1, $6, NULL, $3.policy, $3.reset_expr, @1.first_line, @1.first_column };
      }
    | dot_field_name LPAREN field_policy RPAREN COLON type_lock OP_EQ expression NEWLINE {
        if (!type_lock_check_as(ctx, $1, $6.name, $6.arg, @6.first_line, @6.first_column,
                                @6.last_line, @6.last_column, 1)) { GB_REFUSE; }
        if (!shape_default_check(ctx, $1, $8, @8.first_line, @8.first_column, @8.last_line,
                                 @8.last_column)) { GB_REFUSE; }
        $$ = (AstShapeField){ $1, $6, $8, $3.policy, $3.reset_expr, @1.first_line, @1.first_column };
      }
    | dot_field_name LPAREN field_policy RPAREN OP_EQ expression NEWLINE {
        if (!shape_default_check(ctx, $1, $6, @6.first_line, @6.first_column, @6.last_line,
                                 @6.last_column)) { GB_REFUSE; }
        $$ = (AstShapeField){ $1, ast_type_lock(NULL, NULL, 0, 0), $6, $3.policy, $3.reset_expr,
                              @1.first_line, @1.first_column };
      }
    ;

/* G-SQL'S TWO DECLARATIONS (docs/gsql_module_design.md §7). Both heads are
 * lexer triggers, so neither word is reserved; the `sql` body arrives as ONE
 * token of raw SQL, parsed later by G-SQL's own parser, so SQL's grammar never
 * meets this one. */
gsql_block
    : DATABASE_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE {
        $$ = ast_database($2, $4, @1.first_line, @1.first_column);
      }
    | DATABASE_OPEN IDENT LPAREN RPAREN NEWLINE {
        $$ = ast_database($2, ast_record_field_list_empty(), @1.first_line, @1.first_column);
      }
    | SQL_OPEN IDENT ON IDENT NEWLINE SQL_TEXT END IDENT NEWLINE {
        free($8);
        $$ = ast_sql($2, $4, $6, @6.first_line, @6.first_column, @1.first_line, @1.first_column);
      }
    /* on a LIBRARY's database (gap G6): found in that library's frame when
     * the block runs, kept as the dotted name until then */
    | SQL_OPEN IDENT ON IDENT DOT IDENT NEWLINE SQL_TEXT END IDENT NEWLINE {
        free($10);
        size_t qn = strlen($4) + strlen($6) + 2;
        char *q = malloc(qn);
        if (!q) {
            abort();
        }
        snprintf(q, qn, "%s.%s", $4, $6);
        free($4);
        free($6);
        $$ = ast_sql($2, q, $8, @8.first_line, @8.first_column, @1.first_line, @1.first_column);
      }
    ;

window_block
    : WINDOW_OPEN IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE {
        ctx->window_depth--;
        $$ = ast_window($2, $4, $7, $9, NULL, NULL, NULL, @1.first_line, @1.first_column);
      }
    | WINDOW_OPEN IDENT LPAREN RPAREN NEWLINE window_item_list END IDENT NEWLINE {
        ctx->window_depth--;
        $$ = ast_window($2, ast_record_field_list_empty(), $6, $8, NULL, NULL, NULL,
                        @1.first_line, @1.first_column);
      }
    /* THE SUBJECT SHORTHAND: `window customer( ... ) to edit cust`. A window's
     * subject is a DEFAULT a `form` may shadow, never a binding, and a `table`
     * never inherits it -- a table wants a list where this is one record, so
     * inheriting there would be a guess dressed as a shorthand. Validation
     * owns that rule; the grammar only carries the words. */
    | WINDOW_OPEN IDENT LPAREN record_field_list RPAREN TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE {
        ctx->window_depth--;
        $$ = ast_window($2, $4, $10, $12, copy_const("to"), $7, $8,
                        @1.first_line, @1.first_column);
      }
    ;

/* A SUBJECT IS A VARIABLE OR A FIELD OF ONE: `to show rows`, or `to show
 * g.rows` (docs/compatibility_1_0.md §5.2 question 35, scifi-writer's ask).
 * State lives in one record a handler changes, and a handler cannot rebind
 * main's variable, so a table over `g.rows` is replaced by `g.rows = ...`
 * where a list in a variable had to be emptied and refilled in place. Kept
 * as the text `g.rows`; ui.open reads it from the frame, then field by field. */
window_subject
    : IDENT { $$ = $1; }
    | window_subject DOT IDENT {
        size_t a = strlen($1), b = strlen($3);
        char *joined = malloc(a + b + 2);
        if (!joined) {
            abort();
        }
        memcpy(joined, $1, a);
        joined[a] = '.';
        memcpy(joined + a + 1, $3, b + 1);
        free($1);
        free($3);
        $$ = joined;
      }
    ;

window_item_list
    : %empty { $$ = ast_window_item_list_empty(); }
    | window_item_list NEWLINE { $$ = $1; }
    | window_item_list window_item { $$ = ast_window_item_list_append($1, $2); }
    ;

window_item
    /* LEAF, no options:         stretch()                          */
    : IDENT LPAREN RPAREN NEWLINE {
        if (gb_window_word_is_container($1) && strlen($1) < sizeof ctx->empty_container) {
            snprintf(ctx->empty_container, sizeof ctx->empty_container, "%s", $1);
            ctx->empty_container_line = @1.first_line;
            ctx->empty_container_parens = @2.first_column;
            ctx->empty_container_parens_end = @3.last_column;
        }
        $$ = ast_window_leaf($1, NULL, ast_record_field_list_empty(),
                             @1.first_line, @1.first_column);
      }
    /* LEAF, named with options: field id( label: "Account" )        */
    | IDENT IDENT LPAREN record_field_list RPAREN NEWLINE {
        $$ = ast_window_leaf($1, $2, $4, @1.first_line, @1.first_column);
      }
    /* LEAF, named, NO options:  source code()                       */
    | IDENT IDENT LPAREN RPAREN NEWLINE {
        $$ = ast_window_leaf($1, $2, ast_record_field_list_empty(),
                             @1.first_line, @1.first_column);
      }
    /* CONTAINER, bare:          row ... end row                     */
    | IDENT NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_container($1, NULL, ast_record_field_list_empty(), $3, $5,
                                  @1.first_line, @1.first_column);
      }
    /* CONTAINER with options:   column( margin: 8 ) ... end column   */
    | IDENT LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_container($1, NULL, $3, $6, $8, @1.first_line, @1.first_column);
      }
    /* NAMED CONTAINER, no options:  tabs settings ... end tabs
     *
     * MEASURED AT ZERO CONFLICTS; the form WITH options --
     * `tabs settings( movable: true )` and a body -- costs FOUR reduce/reduce
     * and bison reports the rule useless, because after
     * `IDENT IDENT ( ... ) NEWLINE` the parser cannot tell a named LEAF from
     * the head of a container whose body is still to come. That is the same
     * wall §5.2 records for the server block's head, so the vocabulary carries
     * A NAME OR OPTIONS AND NOT BOTH -- and `ui.set` is what makes that
     * affordable, since a named container's properties can be set at run time
     * instead. */
    | IDENT IDENT NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_named_form($1, $2, NULL, NULL, NULL, $4, $6,
                                   @1.first_line, @1.first_column);
      }
    /* NAMED CONTAINER WITH A CAPTION:  dock branches "Branches" ... end dock
     *
     * THE ONE SHAPE CARRYING BOTH, and it costs nothing: MEASURED AT ZERO
     * shift/reduce and ZERO reduce/reduce before the word existed, because
     * §0.8's one-slot wall is about two heads that both end in `NEWLINE` --
     * `IDENT IDENT NEWLINE` (a named container) against
     * `IDENT IDENT LPAREN ... RPAREN NEWLINE` (a named leaf) -- and this head
     * has a STRING where the choice would have been, so one token of lookahead
     * settles it. A `dock` needs both: the caption is what a person reads on
     * its title bar, and the NAME is what addresses it and what Qt keys a
     * saved layout by. */
    | IDENT IDENT STRING NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_named_container($1, $2, $3, $5, $7,
                                        @1.first_line, @1.first_column);
      }
    /* ... AND OPTIONS:  group credit "Credit"( collapsible: true ) ... end group
     *
     * A collapsible group (docs/ui_widgets_1_0.md §3 #10) wants all three:
     * the caption a person reads, the name a program turns it by, and the
     * option. The STRING already separates this head from a named leaf, and
     * `) NEWLINE` here from the caption-only head's `NEWLINE`, so one token
     * of lookahead does -- MEASURED AT ZERO CONFLICTS before it was written. */
    | IDENT IDENT STRING LPAREN record_field_list RPAREN NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_named_container($1, $2, $3, $8, $10,
                                        @1.first_line, @1.first_column);
        $$->options = $5;
      }
    /* CONTAINER with a label:   group "Credit" ... end group         */
    | IDENT STRING NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_container($1, $2, ast_record_field_list_empty(), $4, $6,
                                  @1.first_line, @1.first_column);
      }
    /* CONTAINER with a subject: form to edit cust ... end form
     *
     * `to` IS A RESERVED WORD already (`for i = 1 to 10`), so this is
     * `IDENT TO IDENT IDENT` rather than four bare identifiers -- which is
     * better rather than worse: the shape is unmistakable and cannot collide
     * with a leaf or a container head. The infinitive carries the DIRECTION
     * (`edit` or `show`), which is the decision §2.2 records. */
    | IDENT TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_form($1, copy_const("to"), $3, $4, $6, $8,
                             @1.first_line, @1.first_column);
      }
    /* NAMED CONTAINER with a subject:  table orders to show lines ... end table
     *
     * A `table` NEEDS A NAME where a `form` does not, and that is not a whim:
     * a form's parts are addressed by their OWN names, where a table shows
     * many rows, so `ui.read(win, "placed")` could not say which -- the table
     * itself is the thing a handler and `ui.selected` address.
     *
     * MEASURED AT ZERO CONFLICTS before being written, which is what decided
     * the spelling §7 records rather than a nameless `table to show lines`:
     * `TO` is a hard keyword, so after `IDENT IDENT` one token of lookahead
     * separates this from the named LEAF's `LPAREN`. */
    | IDENT IDENT TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_named_form($1, $2, copy_const("to"), $4, $5, $7, $9,
                                   @1.first_line, @1.first_column);
      }
    /* NAMED CONTAINER with options AND a subject:
     *     table people( multi: true ) to edit rows ... end table
     *
     * A table's options sit in its head (docs/ui_widgets_1_0.md §3 #7,
     * 2026-12-01), and this is the one head that can carry a name AND
     * options: the named leaf ends `) NEWLINE` and this goes on `) TO`, so
     * one token of lookahead separates them -- MEASURED AT ZERO CONFLICTS
     * before it was written, where §0.8's wall is two heads both ending in
     * NEWLINE. */
    | IDENT IDENT LPAREN record_field_list RPAREN TO IDENT window_subject NEWLINE window_item_list END IDENT NEWLINE {
        $$ = ast_window_named_form($1, $2, copy_const("to"), $7, $8, $10, $12,
                                   @1.first_line, @1.first_column);
        $$->options = $4;
      }
    /* HANDLER:                  on save.clicked ... end on           */
    | ON IDENT DOT IDENT NEWLINE statement_list END ON NEWLINE {
        $$ = ast_window_handler($2, $4, $6, @1.first_line, @1.first_column);
      }
    ;

server_item_list
    : %empty { $$ = ast_server_item_list_empty(); }
    | server_item_list NEWLINE { $$ = $1; }
    | server_item_list server_item { $$ = ast_server_item_list_append($1, $2); }
    ;

server_item
    : IDENT server_string_list NEWLINE {
        $$ = ast_server_directive($1, $2, @1.first_line, @1.first_column);
      }
    | IDENT STRING LPAREN parameter_list_opt RPAREN NEWLINE statement_list END IDENT NEWLINE {
        $$ = ast_server_handler($1, $2, $4, $7, $9, @1.first_line, @1.first_column);
      }
    /* `get "/invoices/{id}"( req, id:number ):invoice`: what a handler
     * answers, as a function's return type is written
     * (docs/web_openapi_console_design.md §3.1, ruled before 1.0). The value
     * it returns converts into the type and is the answer's JSON body. */
    | IDENT STRING LPAREN parameter_list_opt RPAREN COLON type_lock NEWLINE statement_list END IDENT NEWLINE {
        char who[400];
        snprintf(who, sizeof who, "%s \"%s\"(...)", $1, $2);
        if (!type_lock_check(ctx, who, $7.name, $7.arg, @7.first_line, @7.first_column,
                             @7.last_line, @7.last_column)) {
            GB_REFUSE;
        }
        $$ = ast_server_handler($1, $2, $4, $9, $11, @1.first_line, @1.first_column);
        $$->returns = $7;
      }
    /* `get "/health"( req ) public`: a route answered with no login when the
     * server declares `auth:` (Matthew, 2026-12-01: a word after the header,
     * on the route itself). Contextual: `public` is an ordinary name
     * everywhere else. */
    | IDENT STRING LPAREN parameter_list_opt RPAREN IDENT NEWLINE statement_list END IDENT NEWLINE {
        if (!handler_word_is_public(ctx, $6, @6.first_line, @6.first_column, @6.last_line,
                                    @6.last_column)) {
            GB_REFUSE;
        }
        free($6);
        $$ = ast_server_handler($1, $2, $4, $8, $10, @1.first_line, @1.first_column);
        $$->is_public = 1;
      }
    | IDENT STRING LPAREN parameter_list_opt RPAREN COLON type_lock IDENT NEWLINE statement_list END IDENT NEWLINE {
        char who[400];
        snprintf(who, sizeof who, "%s \"%s\"(...)", $1, $2);
        if (!type_lock_check(ctx, who, $7.name, $7.arg, @7.first_line, @7.first_column,
                             @7.last_line, @7.last_column) ||
            !handler_word_is_public(ctx, $8, @8.first_line, @8.first_column, @8.last_line,
                                    @8.last_column)) {
            GB_REFUSE;
        }
        free($8);
        $$ = ast_server_handler($1, $2, $4, $10, $12, @1.first_line, @1.first_column);
        $$->returns = $7;
        $$->is_public = 1;
      }
    | IDENT IDENT LPAREN record_field_list RPAREN NEWLINE server_item_list END IDENT NEWLINE {
        $$ = ast_server_site($1, $2, $4, $7, $9, @1.first_line, @1.first_column);
      }
    | IDENT IDENT LPAREN RPAREN NEWLINE server_item_list END IDENT NEWLINE {
        $$ = ast_server_site($1, $2, ast_record_field_list_empty(), $6, $8, @1.first_line, @1.first_column);
      }
    | ON IDENT NEWLINE statement_list END ON NEWLINE {
        $$ = ast_server_hook($2, $4, @1.first_line, @1.first_column);
      }
    ;

server_string_list
    : STRING { $$ = ast_name_list_append(ast_name_list_empty(), $1); }
    | server_string_list COMMA STRING { $$ = ast_name_list_append($1, $3); }
    ;

watch_target_path
    : variable_name { $$ = $1; }
    | watch_target_path DOT IDENT { $$ = join_watch_path($1, $3); }
    ;

without_watchers_statement
    : WITHOUT WATCHERS NEWLINE statement_list END WITHOUT NEWLINE {
        $$ = ast_without_watchers($4);
      }
    ;

on_error_statement
    : ON ERROR_VALUE GOTO IDENT { $$ = ast_on_error_goto($4); }
    | ON ERROR_VALUE GOTO NEXT { $$ = ast_on_error_goto_next(); }
    | ON ERROR_VALUE STOP { $$ = ast_on_error_stop(); }
    | ON IDENT GOTO NEXT {
        if (!warn_channel_ok(ctx, $2, @2.first_line, @2.first_column)) { GB_REFUSE; }
        free($2);
        $$ = ast_on_warning(WARN_MODE_NEXT);
      }
    | ON IDENT GOTO IDENT {
        /* A warning fires from a statement that SUCCEEDED, so a label jump
         * would mean leaving successful code on an advisory signal. Refused
         * BY NAME rather than as a bare syntax error. */
        if (!warn_channel_ok(ctx, $2, @2.first_line, @2.first_column)) { GB_REFUSE; }
        report_diag(ctx, GB_DIAG_PARSE_ERROR, @3.first_line, @3.first_column,
                    @3.first_line, @3.first_column,
                    "on warning has no goto-label form: a warning does not abandon "
                    "its statement, so there is nothing to jump away from "
                    "(use goto next, stop, ignore or print)");
        free($2); free($4);
        $2 = NULL; $4 = NULL;
        $$ = NULL;   /* never used: YYERROR discards it, but bison asks every rule to set one */
        GB_REFUSE;
      }
    | ON IDENT STOP {
        if (!warn_channel_ok(ctx, $2, @2.first_line, @2.first_column)) { GB_REFUSE; }
        free($2);
        $$ = ast_on_warning(WARN_MODE_STOP);
      }
    | ON IDENT PRINT {
        if (!warn_channel_ok(ctx, $2, @2.first_line, @2.first_column)) { GB_REFUSE; }
        free($2);
        $$ = ast_on_warning(WARN_MODE_PRINT);
      }
    | ON IDENT IDENT {
        if (!warn_channel_ok(ctx, $2, @2.first_line, @2.first_column)) { GB_REFUSE; }
        int mode = warn_mode_word(ctx, $3, @3.first_line, @3.first_column);
        if (mode < 0) { free($2); free($3); $2 = NULL; $3 = NULL; GB_REFUSE; }
        free($2); free($3);
        $$ = ast_on_warning(mode);
      }
    ;

error_statement
    : ERROR_VALUE expression { $$ = ast_error($2); }
    ;

return_statement
    : RETURN { $$ = ast_return(NULL); }
    | RETURN expression { $$ = ast_return($2); }
    ;

label_statement
    : variable_name COLON { $$ = ast_label($1); }
    ;

goto_statement
    /* `variable_name`, not IDENT, so a label may be any word a variable may be
     * -- `end`, `next`, `loop`, `until`. `label_statement` already used it, so
     * `loop:` parsed while `goto loop` did not, which stdlib/dates.bas found. */
    : GOTO variable_name { $$ = ast_goto($2); }
    ;

gosub_statement
    : GOSUB variable_name { $$ = ast_gosub($2); }
    ;

/* An optional loop name: `break x` leaves the loop whose variable is x,
 * `continue x` starts its next iteration. This is the capability classic
 * BASIC got from `next x` popping a runtime FOR stack -- spelled on the two
 * keywords that already exist, because `next x` would be ambiguous with the
 * terminator above and cannot express `break` at all. */
break_statement
    : BREAK { $$ = ast_break(NULL); }
    | BREAK IDENT { $$ = ast_break($2); }
    ;

continue_statement
    : CONTINUE { $$ = ast_continue(NULL); }
    | CONTINUE IDENT { $$ = ast_continue($2); }
    ;

if_statement
    : IF expression THEN NEWLINE statement_list if_block_tail {
        $$ = ast_if($2, $5);
        $$->as.if_stmt.else_body = $6;
      }
    | IF expression THEN inline_statement NEWLINE if_inline_tail {
        $$ = ast_if($2, ast_stmt_list_append(ast_stmt_list_empty(), $4));
        $$->as.if_stmt.else_body = $6;
      }
    ;

if_block_tail
    : END IF NEWLINE {
        $$ = ast_stmt_list_empty();
      }
    | ELSE inline_statement NEWLINE {
        $$ = ast_stmt_list_append(ast_stmt_list_empty(), $2);
      }
    | ELSE NEWLINE statement_list END IF NEWLINE {
        $$ = $3;
      }
    /* `else if` -- a chain closed by ONE `end if`, because the tail recurses
     * rather than nesting a whole if_statement (which would demand an `end if`
     * per rung). Desugars to exactly the nested form a reader would otherwise
     * write by hand, so the evaluator needs no new node and `--ast` shows the
     * nesting that is really there. `inline_statement` does not include `if`,
     * so `ELSE IF` cannot be confused with `ELSE inline_statement`. */
    | ELSE IF expression THEN NEWLINE statement_list if_block_tail {
        AstStmt *inner = ast_if($3, $6);
        inner->as.if_stmt.else_body = $7;
        $$ = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, @2.first_line, @2.first_column,
                                      @2.last_line, @2.last_column));
      }
    ;

if_inline_tail
    : %empty %prec IF_WITHOUT_ELSE {
        $$ = ast_stmt_list_empty();
      }
    | ELSE inline_statement NEWLINE {
        $$ = ast_stmt_list_append(ast_stmt_list_empty(), $2);
      }
    | ELSE NEWLINE statement_list END IF NEWLINE {
        $$ = $3;
      }
    /* `else if` after an INLINE consequent, so a chain that began inline can
     * continue that way. The rung itself may be inline or a block; the two
     * productions differ only in which tail closes them. */
    | ELSE IF expression THEN inline_statement NEWLINE if_inline_tail {
        AstStmt *inner = ast_if($3, ast_stmt_list_append(ast_stmt_list_empty(), $5));
        inner->as.if_stmt.else_body = $7;
        $$ = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, @2.first_line, @2.first_column,
                                      @2.last_line, @2.last_column));
      }
    | ELSE IF expression THEN NEWLINE statement_list if_block_tail {
        AstStmt *inner = ast_if($3, $6);
        inner->as.if_stmt.else_body = $7;
        $$ = ast_stmt_list_append(ast_stmt_list_empty(),
                 ast_stmt_span(inner, @2.first_line, @2.first_column,
                                      @2.last_line, @2.last_column));
      }
    ;

inline_statement
    : assignment { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | print_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | call_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | use_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | on_error_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | error_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | return_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | goto_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | gosub_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | break_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    | continue_statement { $$ = ast_stmt_span($1, @1.first_line, @1.first_column, @1.last_line, @1.last_column); }
    ;

/* `try` BINDS LOOSEST, so `try f() + 1` covers the whole expression to its
 * right: the value, or nothing when it raised, with the error left readable
 * by the next `if error then` and never raised again at the return
 * (docs/error_model_design.md, Matthew 2026-11-07, Transward §8.2). */
expression
    : conditional_expression { $$ = $1; }
    | TRY expression { $$ = expr_at(ast_unary(copy_const("try"), $2), @1.first_line, @1.first_column); }
    ;

conditional_expression
    : or_expression { $$ = $1; }
    | or_expression IF or_expression ELSE conditional_expression {
        $$ = expr_at(ast_conditional($3, $1, $5), @2.first_line, @2.first_column);
      }
    ;

or_expression
    : and_expression { $$ = $1; }
    | or_expression OR and_expression { $$ = expr_at(ast_binary(copy_const("or"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    ;

and_expression
    : not_expression { $$ = $1; }
    | and_expression AND not_expression { $$ = expr_at(ast_binary(copy_const("and"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    ;

/* `not` SITS BETWEEN COMPARISON AND `and`, which is where every BASIC puts it
 * -- QBasic, VB, VB.NET and FreeBASIC, and also Python, SQL, Pascal and Ada.
 *
 * It used to sit at the UNARY level beside `-`, which is C's `!` precedence, so
 * `not a = b` meant `(not a) = b` and answered a perfectly plausible `false`.
 * Silent, and the opposite of what the author wrote. The reference documented
 * it accurately, which did not help: a reader who has to consult a precedence
 * table to find out that the obvious reading is wrong has already been caught.
 *
 * MEASURED BEFORE CHANGING IT: of 3,760 uses of `not` across stdlib, examples
 * and tests, ZERO are `not X = Y` in code position, so nothing in the tree
 * depended on the old reading -- which is the evidence that this is a pure fix
 * rather than a migration. `not a and b` is unchanged, because a
 * comparison_expression cannot contain `and`.
 *
 * The one thing it removes is `-not x`, which was legal and is now a parse
 * error. Nothing writes it (every `-not` in the tree is prose in a comment).
 * DOGFOOD 15. */
not_expression
    : comparison_expression { $$ = $1; }
    | NOT not_expression { $$ = expr_at(ast_unary(copy_const("not"), $2), @1.first_line, @1.first_column); }
    ;

comparison_expression
    : set_expression { $$ = $1; }
    | set_expression comparison_operator set_expression { $$ = expr_at(ast_binary($2, ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    | set_expression comparison_lens comparison_operator set_expression {
        $$ = expr_at(ast_binary($3, $2, $1, $4), @3.first_line, @3.first_column);
      }
    ;

set_expression
    : additive_expression { $$ = $1; }
    | set_expression EXCLUDING additive_expression { $$ = expr_at(ast_binary(copy_const("excluding"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    | set_expression INTERSECTING additive_expression { $$ = expr_at(ast_binary(copy_const("intersecting"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    ;

additive_expression
    : multiplicative_expression { $$ = $1; }
    | additive_expression PLUS multiplicative_expression { $$ = expr_at(ast_binary(copy_const("+"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    | additive_expression MINUS multiplicative_expression { $$ = expr_at(ast_binary(copy_const("-"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    ;

multiplicative_expression
    : unary_expression { $$ = $1; }
    | multiplicative_expression STAR unary_expression { $$ = expr_at(ast_binary(copy_const("*"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    | multiplicative_expression SLASH unary_expression { $$ = expr_at(ast_binary(copy_const("/"), ast_modifier_none(), $1, $3), @2.first_line, @2.first_column); }
    ;

unary_expression
    : postfix_expression { $$ = $1; }
    | MINUS unary_expression { $$ = expr_at(ast_unary(copy_const("-"), $2), @1.first_line, @1.first_column); }
    /* The inline type modifier: `read({file}path)`, `{date}row.opened`. The
     * assignment clause could always do this and needed a NAME and a LINE to
     * do it in -- measured 2026-09-22, 510 of the tree's 1,034 one-word
     * clauses bind a name that is then read exactly once. Binds like unary
     * minus, tighter than any binary operator, so `{USD}a + b` parses as
     * `({USD}a) + b`. */
    | MODIFIER_PREFIX unary_expression {
        $$ = expr_at(ast_modifier_apply(parse_modifier_use($1), $2),
                     @1.first_line, @1.first_column);
      }
    | NEW postfix_expression { $$ = expr_at(ast_new($2, NULL), @1.first_line, @1.first_column); }
    | NEW postfix_expression WITH record_literal { $$ = expr_at(ast_new($2, $4), @1.first_line, @1.first_column); }
    | SPAWN IDENT LPAREN argument_list_opt RPAREN { $$ = expr_at(ast_spawn($2, $4), @1.first_line, @1.first_column); }
    ;

postfix_expression
    : primary { $$ = $1; }
    | postfix_expression LBRACKET expression RBRACKET { $$ = expr_at(ast_index($1, $3), @2.first_line, @2.first_column); }
    /* `shop.line[17, 2]`, `shop.customer[.city = "Rome", .active]`: a G-SQL
     * path's key or filters (docs/gsql_paths_design.md §3.1), refused at run
     * time on anything else. Measured 2026-11-16: 0 new conflicts. */
    | postfix_expression LBRACKET expression COMMA argument_list RBRACKET {
        AstExprList items = ast_expr_list_append(ast_expr_list_empty(), $3);
        for (size_t i = 0; i < $5.count; i++) {
            items = ast_expr_list_append(items, $5.items[i]);
        }
        free($5.items);
        $$ = expr_at(ast_index_list($1, items), @2.first_line, @2.first_column);
      }
    | postfix_expression DOT dot_field_name { $$ = expr_at(ast_field($1, $3), @2.first_line, @2.first_column); }
    /* `shop.customer[3]{ name, email }`: a G-SQL path's columns
     * (docs/gsql_paths_design.md §3.5). The lexer gives PATH_LBRACE only
     * after a name or `]` with no `=` or comparison after the group, so no
     * modifier, lens or record literal reaches this rule. */
    | postfix_expression PATH_LBRACE projection_names RBRACE {
        $$ = expr_at(ast_project($1, $3), @2.first_line, @2.first_column);
      }
    | postfix_expression DOT IDENT LPAREN argument_list_opt RPAREN {
        /* Method call on an expression receiver where the method name is a bare
         * IDENT (the receiver ends in ) or ], e.g. make().show(), a[0].show()). */
        $$ = expr_at(ast_method_call($1, $3, $5), @2.first_line, @2.first_column);
      }
    | postfix_expression DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN {
        /* Method call on an expression receiver where the lexer folded the final
         * `field.method(` into one QUALIFIED_IDENT (e.g. a.b.method(): the
         * `b.method` is a QUALIFIED_IDENT following `a DOT`). Split it: the field
         * extends the receiver, the tail is the method name. */
        char *field = NULL;
        char *method = NULL;
        split_qualified_ident($3, &field, &method);
        AstExpr *recv = expr_at(ast_field($1, field), @2.first_line, @2.first_column);
        $$ = expr_at(ast_method_call(recv, method, $5), @2.first_line, @2.first_column);
      }
    ;

comparison_operator
    : OP_EQ { $$ = copy_const("="); }
    | OP_NE { $$ = copy_const("!="); }
    | OP_GT { $$ = copy_const(">"); }
    | OP_LT { $$ = copy_const("<"); }
    | OP_GE { $$ = copy_const(">="); }
    | OP_LE { $$ = copy_const("<="); }
    | OP_NGT { $$ = copy_const("!>"); }
    | OP_NLT { $$ = copy_const("!<"); }
    | OP_NGE { $$ = copy_const("!>="); }
    | OP_NLE { $$ = copy_const("!<="); }
    ;

primary
    : MODIFIER_VALUE {
        /* A DECLARATION IS NOT AN EXPRESSION CONTEXT, which is the line the
         * `server` block's literal-only head already draws. `type: {USD}`
         * names a type inside a `window`; `m = {USD}` is refused here rather
         * than becoming a 28th value kind with answers owed for rendering,
         * `encode` and comparison. See docs/qt_gui_design.md §5.2. */
        if (ctx->window_depth <= 0) {
            report_syntax_error(ctx, @1.first_line, @1.first_column,
                                @1.last_line, @1.last_column,
                                "a modifier names a type only inside a declaration; "
                                "apply it to something (`{USD}19.99`) or use a clause "
                                "(`x {USD}= 19.99`)");
            free($1);
            $1 = NULL;
            GB_REFUSE;
        }
        $$ = expr_at(ast_string($1), @1.first_line, @1.first_column);
      }
    /* `.city`: a column, inside a G-SQL path's brackets
     * (docs/gsql_paths_design.md §3.1). Nothing else starts an expression
     * with a dot, `.5` included. Measured 2026-11-16: 0 new conflicts. */
    | DOT dot_field_name { $$ = expr_at(ast_column($2), @1.first_line, @1.first_column); }
    | NUMBER { $$ = expr_at(ast_number($1.value, $1.exact, $1.is_exact, $1.scale), @1.first_line, @1.first_column); }
    | WATCHERS LPAREN RPAREN { $$ = expr_at(ast_call(copy_const("watchers"), ast_expr_list_empty()), @1.first_line, @1.first_column); }
    | duration_terms {
        if ($1.cells) {
            /* `40 columns` is the record `{ columns: 40 }`, a size the `ui`
             * backends convert; one term, a whole number of at least 1 */
            if ($1.cells_mixed) {
                report_syntax_error(ctx, @1.first_line, @1.first_column, @1.last_line, @1.last_column,
                                    "a size in columns or rows is one term on its own, "
                                    "as `40 columns` or `12 rows`: it cannot join a duration or another size");
                GB_REFUSE;
            }
            if ($1.cells_amount < 1 || $1.cells_amount != floor($1.cells_amount) || $1.cells_amount > 100000) {
                report_syntax_error(ctx, @1.first_line, @1.first_column, @1.last_line, @1.last_column,
                                    "a size in columns or rows is a whole number from 1, as `40 columns`");
                GB_REFUSE;
            }
            AstRecordFieldList f = ast_record_field_list_empty();
            f = ast_record_field_list_append(f, copy_const($1.cells == 1 ? "columns" : "rows"),
                                             expr_at(ast_number($1.cells_amount, (long long)$1.cells_amount, 1, 0),
                                                     @1.first_line, @1.first_column));
            $$ = expr_at(ast_record(f), @1.first_line, @1.first_column);
        } else {
            $$ = expr_at(ast_duration($1), @1.first_line, @1.first_column);
        }
      }
    | STRING { $$ = expr_at(ast_string($1), @1.first_line, @1.first_column); }
    | variable_name ident_suffix {
        if ($2.kind == IDENT_SUFFIX_CALL) {
            $$ = expr_at(ast_call($1, $2.args), @1.first_line, @1.first_column);
        } else if ($2.kind == IDENT_SUFFIX_FIELD) {
            $$ = expr_at(ast_field(expr_at(ast_ident($1), @1.first_line, @1.first_column), $2.name), @2.first_line, @2.first_column);
        } else if ($2.kind == IDENT_SUFFIX_QUALIFIED_CALL) {
            $$ = expr_at(ast_qualified_call($1, $2.name, $2.args), @2.first_line, @2.first_column);
        } else if ($2.kind == IDENT_SUFFIX_METHOD) {
            char *field = NULL;
            char *method = NULL;
            split_qualified_ident($2.name, &field, &method);
            AstExpr *recv = expr_at(ast_field(expr_at(ast_ident($1), @1.first_line, @1.first_column), field), @2.first_line, @2.first_column);
            $$ = expr_at(ast_method_call(recv, method, $2.args), @2.first_line, @2.first_column);
        } else {
            $$ = expr_at(ast_ident($1), @1.first_line, @1.first_column);
        }
      }
    | QUALIFIED_IDENT LPAREN argument_list_opt RPAREN {
        char *library = NULL;
        char *name = NULL;
        split_qualified_ident($1, &library, &name);
        $$ = expr_at(ast_qualified_call(library, name, $3), @1.first_line, @1.first_column);
      }
    | ERROR_VALUE { $$ = expr_at(ast_ident(copy_const("error")), @1.first_line, @1.first_column); }
    | TRUE { $$ = expr_at(ast_bool(1), @1.first_line, @1.first_column); }
    | FALSE { $$ = expr_at(ast_bool(0), @1.first_line, @1.first_column); }
    | NOTHING { $$ = expr_at(ast_null(), @1.first_line, @1.first_column); }
    | UNKNOWN_VALUE { $$ = expr_at(ast_unknown(), @1.first_line, @1.first_column); }
    | LPAREN expression RPAREN { $$ = $2; $$->parenthesized = 1; }
    | LBRACKET optional_newlines RBRACKET { $$ = expr_at(ast_array(ast_expr_list_empty()), @1.first_line, @1.first_column); }
    | LBRACKET optional_newlines array_argument_list optional_newlines RBRACKET { $$ = expr_at(ast_array($3), @1.first_line, @1.first_column); }
    | record_literal { $$ = $1; }
    ;

record_literal
    : LBRACE optional_newlines RBRACE { $$ = expr_at(ast_record(ast_record_field_list_empty()), @1.first_line, @1.first_column); }
    | LBRACE optional_newlines record_field_list optional_newlines RBRACE { $$ = expr_at(ast_record($3), @1.first_line, @1.first_column); }
    ;

ident_suffix
    : %empty %prec NO_DOT {
        $$.kind = IDENT_SUFFIX_NONE;
        $$.name = NULL;
        $$.args = ast_expr_list_empty();
      }
    | LPAREN argument_list_opt RPAREN {
        $$.kind = IDENT_SUFFIX_CALL;
        $$.name = NULL;
        $$.args = $2;
      }
    | DOT dot_field_name ident_dot_suffix {
        /* dot_field_name, not IDENT: a keyword is a legal FIELD name after a
         * dot, because nothing but a name can appear there. */
        $$ = $3;
        $$.name = $2;
      }
    | DOT QUALIFIED_IDENT LPAREN argument_list_opt RPAREN {
        /* var.field.method(args): the lexer folds the trailing `field.method(` into
         * one QUALIFIED_IDENT, so after `var DOT` we see it directly. This is the
         * first-dot case that the postfix `DOT QUALIFIED_IDENT` rule cannot reach
         * (the variable_name/ident_suffix path claims the first dot). */
        $$.kind = IDENT_SUFFIX_METHOD;
        $$.name = $2;
        $$.args = $4;
      }
    ;

ident_dot_suffix
    : %empty {
        $$.kind = IDENT_SUFFIX_FIELD;
        $$.name = NULL;
        $$.args = ast_expr_list_empty();
      }
    | LPAREN argument_list_opt RPAREN {
        $$.kind = IDENT_SUFFIX_QUALIFIED_CALL;
        $$.name = NULL;
        $$.args = $2;
      }
    ;

duration_terms
    : NUMBER IDENT {
        AstDuration duration = {0};
        char *bad = NULL;
        char *badfrac = NULL;
        $$ = duration_add_unit(duration, $1.value, $2, &bad, &badfrac);
        if (bad || badfrac) {
            if (bad) {
                duration_unit_error(ctx, bad, @2.first_line, @2.first_column,
                                    @2.last_line, @2.last_column);
            } else {
                duration_frac_error(ctx, badfrac, @2.first_line, @2.first_column,
                                    @2.last_line, @2.last_column);
            }
            $2 = NULL;      /* duration_add_unit took the unit */
            GB_REFUSE;
        }
      }
    | duration_terms NUMBER IDENT {
        char *bad = NULL;
        char *badfrac = NULL;
        $$ = duration_add_unit($1, $2.value, $3, &bad, &badfrac);
        if (bad || badfrac) {
            if (bad) {
                duration_unit_error(ctx, bad, @3.first_line, @3.first_column,
                                    @3.last_line, @3.last_column);
            } else {
                duration_frac_error(ctx, badfrac, @3.first_line, @3.first_column,
                                    @3.last_line, @3.last_column);
            }
            $3 = NULL;      /* duration_add_unit took the unit */
            GB_REFUSE;
        }
      }
    ;

argument_list_opt
    : %empty { $$ = ast_expr_list_empty(); }
    | argument_list { $$ = $1; }
    ;

argument_list
    : expression { $$ = ast_expr_list_append(ast_expr_list_empty(), $1); }
    | argument_list COMMA expression { $$ = ast_expr_list_append($1, $3); }
    ;

array_argument_list
    : expression { $$ = ast_expr_list_append(ast_expr_list_empty(), $1); }
    | array_argument_list COMMA optional_newlines expression { $$ = ast_expr_list_append($1, $4); }
    ;

parameter_list_opt
    : %empty { $$ = ast_name_list_empty(); }
    | parameter_list { $$ = $1; }
    ;

/* An OPTIONAL PARAMETER's default is a LITERAL and nothing else -- a number
 * (optionally signed), a string, `true`/`false`, `nothing` or `unknown`.
 *
 * Not an arbitrary expression, and the restriction is semantic rather than
 * grammatical convenience: an expression default has to be evaluated in SOME
 * scope, and gBASIC has no closures, so "can a default see an earlier
 * parameter, or a global" has no comfortable answer -- the read-then-shadow
 * rule run_core.sh guards would apply to it. A literal has nothing to see, so
 * the question does not arise. Going literal -> expression later is possible;
 * the reverse is not. */
parameter_default
    : NUMBER { $$ = expr_at(ast_number($1.value, $1.exact, $1.is_exact, $1.scale), @1.first_line, @1.first_column); }
      /* A SIGNED LITERAL NEGATES THE EXACT VALUE TOO, or `-9007199254740993`
       * would be exact in magnitude and inexact in sign. `LLONG_MIN` has no
       * positive counterpart, so negating it is the one case that degrades. */
    | MINUS NUMBER { $$ = expr_at(ast_number(-$2.value,
                                             $2.exact == LLONG_MIN ? 0 : -$2.exact,
                                             $2.exact == LLONG_MIN ? 0 : $2.is_exact,
                                             $2.exact == LLONG_MIN ? 0 : $2.scale),
                                  @1.first_line, @1.first_column); }
    | PLUS NUMBER { $$ = expr_at(ast_number($2.value, $2.exact, $2.is_exact, $2.scale), @1.first_line, @1.first_column); }
    | STRING { $$ = expr_at(ast_string($1), @1.first_line, @1.first_column); }
    | TRUE { $$ = expr_at(ast_bool(1), @1.first_line, @1.first_column); }
    | FALSE { $$ = expr_at(ast_bool(0), @1.first_line, @1.first_column); }
    | NOTHING { $$ = expr_at(ast_null(), @1.first_line, @1.first_column); }
    | UNKNOWN_VALUE { $$ = expr_at(ast_unknown(), @1.first_line, @1.first_column); }
    ;

parameter_list
    : IDENT { $$ = ast_name_list_append(ast_name_list_empty(), $1); }
    | IDENT OP_EQ parameter_default {
        $$ = ast_name_list_append_default(ast_name_list_empty(), $1, $3);
      }
    | parameter_list COMMA IDENT { $$ = ast_name_list_append($1, $3); }
    /* `function f(a:number)`: a parameter's own lock. Measured at zero
     * conflicts; the evaluator refuses one on a modifier, program block or
     * server handler, whose caller is the runtime. */
    | IDENT COLON type_lock {
        if (!type_lock_check(ctx, $1, $3.name, $3.arg, @3.first_line, @3.first_column,
                             @3.last_line, @3.last_column)) {
            GB_REFUSE;
        }
        $$ = ast_name_list_lock_last(ast_name_list_append(ast_name_list_empty(), $1), $3);
      }
    | IDENT COLON type_lock OP_EQ parameter_default {
        if (!type_lock_check(ctx, $1, $3.name, $3.arg, @3.first_line, @3.first_column,
                             @3.last_line, @3.last_column)) {
            GB_REFUSE;
        }
        $$ = ast_name_list_lock_last(ast_name_list_append_default(ast_name_list_empty(), $1, $5), $3);
      }
    | parameter_list COMMA IDENT COLON type_lock {
        if (!type_lock_check(ctx, $3, $5.name, $5.arg, @5.first_line, @5.first_column,
                             @5.last_line, @5.last_column)) {
            GB_REFUSE;
        }
        $$ = ast_name_list_lock_last(ast_name_list_append($1, $3), $5);
      }
    | parameter_list COMMA IDENT COLON type_lock OP_EQ parameter_default {
        if (!type_lock_check(ctx, $3, $5.name, $5.arg, @5.first_line, @5.first_column,
                             @5.last_line, @5.last_column)) {
            GB_REFUSE;
        }
        $$ = ast_name_list_lock_last(ast_name_list_append_default($1, $3, $7), $5);
      }
    | parameter_list COMMA IDENT OP_EQ parameter_default {
        $$ = ast_name_list_append_default($1, $3, $5);
      }
    ;


/* A FIELD NAME may be a keyword.
 *
 * Both places a field name appears are CLOSED CONTEXTS -- immediately before
 * ':' or '=' inside a record literal, and immediately after '.' -- so nothing
 * but a name is legal there and a keyword cannot be anything else. Without
 * this the keyword namespace reaches into the DATA namespace: a mapping spec
 * cannot say `from:` or `as:`, and ends up named by the grammar rather than by
 * meaning. See the 2026-08-12 DOGFOOD entry (c). */
field_name
    : dot_field_name { $$ = $1; }
    /* A QUOTED key admits names an identifier cannot spell -- "content-type",
     * "x y" -- closing a real asymmetry: decode() has always produced records
     * with such keys from JSON, but the literal syntax could not write them.
     * Reading them back is the existing dynamic form, r["content-type"].
     * Deliberately NOT part of dot_field_name: `r."content-type"` would be new
     * syntax nobody asked for, and the bracket form already reads it. */
    | STRING { $$ = $1; }
    ;

/* The keyword list itself, usable wherever a NAME is the only thing legal:
 * a record-literal key, and after a DOT. Both are closed contexts -- nothing
 * but a name can appear -- so admitting a keyword here costs no ambiguity and
 * keeps the KEYWORD namespace out of the DATA namespace. Before this was wired
 * into dot access, `{ end: 1 }` built a field that `r.end` could never read. */
projection_names
    : dot_field_name { $$ = ast_name_list_append(ast_name_list_empty(), $1); }
    | projection_names COMMA dot_field_name { $$ = ast_name_list_append($1, $3); }
    ;

dot_field_name
    : IDENT { $$ = $1; }
    | AS             { $$ = kw_name("as"); }
    | NEXT           { $$ = kw_name("next"); }
    | STOP           { $$ = kw_name("stop"); }
    | ERROR_VALUE    { $$ = kw_name("error"); }
    | END            { $$ = kw_name("end"); }
    | TO             { $$ = kw_name("to"); }
    | IN             { $$ = kw_name("in"); }
    | ON             { $$ = kw_name("on"); }
    | NEW            { $$ = kw_name("new"); }
    | EACH           { $$ = kw_name("each"); }
    | WITH           { $$ = kw_name("with"); }
    | WITHOUT        { $$ = kw_name("without"); }
    | THEN           { $$ = kw_name("then"); }
    | ELSE           { $$ = kw_name("else"); }
    | FOR            { $$ = kw_name("for"); }
    | IF             { $$ = kw_name("if"); }
    | WHILE          { $$ = kw_name("while"); }
    | DO             { $$ = kw_name("do"); }
    | UNTIL          { $$ = kw_name("until"); }
    | PRINT          { $$ = kw_name("print"); }
    | RETURN         { $$ = kw_name("return"); }
    | LOAD           { $$ = kw_name("load"); }
    | USE            { $$ = kw_name("use"); }
    | NOT            { $$ = kw_name("not"); }
    | TRY            { $$ = kw_name("try"); }
    | AND            { $$ = kw_name("and"); }
    | OR             { $$ = kw_name("or"); }
    | TRUE           { $$ = kw_name("true"); }
    | FALSE          { $$ = kw_name("false"); }
    | NOTHING        { $$ = kw_name("nothing"); }
    | BREAK          { $$ = kw_name("break"); }
    | CONTINUE       { $$ = kw_name("continue"); }
    | GOTO           { $$ = kw_name("goto"); }
    | GOSUB          { $$ = kw_name("gosub"); }
    | SPAWN          { $$ = kw_name("spawn"); }
    | EXPORT         { $$ = kw_name("export"); }
    | LIBRARY        { $$ = kw_name("library"); }
    | FUNCTION       { $$ = kw_name("function"); }
    | MODIFIER       { $$ = kw_name("modifier"); }
    | PROGRAM        { $$ = kw_name("program"); }
    | WATCH          { $$ = kw_name("watch"); }
    | WATCHERS       { $$ = kw_name("watchers"); }
    | CONSIDER       { $$ = kw_name("consider"); }
    | STEP           { $$ = kw_name("step"); }
    | UNWATCH        { $$ = kw_name("unwatch"); }
    | UNKNOWN_VALUE  { $$ = kw_name("unknown"); }
    | DIM            { $$ = kw_name("dim"); }
    ;

record_field_list
    : field_name OP_EQ expression { $$ = ast_record_field_list_append(ast_record_field_list_empty(), $1, $3); }
    | field_name COLON expression { $$ = ast_record_field_list_append(ast_record_field_list_empty(), $1, $3); }
    | IDENT LPAREN field_policy RPAREN COLON expression { $$ = ast_record_field_list_append_policy(ast_record_field_list_empty(), $1, $6, $3.policy, $3.reset_expr); }
    | record_field_list COMMA optional_newlines field_name OP_EQ expression { $$ = ast_record_field_list_append($1, $4, $6); }
    | record_field_list COMMA optional_newlines field_name COLON expression { $$ = ast_record_field_list_append($1, $4, $6); }
    | record_field_list COMMA optional_newlines IDENT LPAREN field_policy RPAREN COLON expression { $$ = ast_record_field_list_append_policy($1, $4, $9, $6.policy, $6.reset_expr); }
    ;

/* PBI per-field policy clause. Keywords are contextual (matched as IDENT here),
 * so `copy`/`link`/`reset`/`exclude` remain ordinary identifiers and builtins
 * everywhere else. Only `reset` takes a value; the `)` lookahead is not in
 * FIRST(expression), so the two productions do not conflict. */
field_policy
    : IDENT {
        FieldPolicySpec spec;
        spec.reset_expr = NULL;
        if (strcmp($1, "copy") == 0) {
            spec.policy = AST_FIELD_POLICY_COPY;
        } else if (strcmp($1, "link") == 0) {
            spec.policy = AST_FIELD_POLICY_LINK;
        } else if (strcmp($1, "exclude") == 0) {
            spec.policy = AST_FIELD_POLICY_EXCLUDE;
        } else if (strcmp($1, "reset") == 0) {
            free($1);
            $1 = NULL;
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "reset policy requires a value, e.g. (reset 0)");
            GB_REFUSE;
        } else {
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "unknown field policy (expected copy, link, reset, or exclude)");
            free($1);
            $1 = NULL;
            GB_REFUSE;
        }
        free($1);
        $$ = spec;
      }
    | IDENT expression {
        FieldPolicySpec spec;
        if (strcmp($1, "reset") == 0) {
            spec.policy = AST_FIELD_POLICY_RESET;
            spec.reset_expr = $2;
        } else {
            free($1);
            $1 = NULL;
            report_syntax_error(ctx, ctx->la_line, ctx->la_column,
                                ctx->la_end_line, ctx->la_end_column,
                                "only the reset policy takes a value");
            GB_REFUSE;
        }
        free($1);
        $$ = spec;
      }
    ;

optional_newlines
    : %empty
    | optional_newlines NEWLINE
    ;

%%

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
