#include "lexer.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int is_at_end(Lexer *lexer) {
    return *lexer->current == '\0';
}

static char advance(Lexer *lexer) {
    char ch = *lexer->current;
    if (ch != '\0') {
        lexer->current++;
        if (ch == '\n') {
            lexer->line++;
            lexer->column = 1;
        } else {
            lexer->column++;
        }
    }
    return ch;
}

static char peek(Lexer *lexer) {
    return *lexer->current;
}

static char peek_next(Lexer *lexer) {
    if (is_at_end(lexer)) {
        return '\0';
    }
    return lexer->current[1];
}

static Token make_token(Lexer *lexer, TokenType type, const char *start, int line, int column) {
    Token token;
    token.type = type;
    token.start = start;
    token.length = (int)(lexer->current - start);
    token.line = line;
    token.column = column;
    return token;
}

static Token error_token(Lexer *lexer, const char *start, int line, int column) {
    return make_token(lexer, TOKEN_ERROR, start, line, column);
}

static Token error_token_message(Lexer *lexer, const char *start, int line, int column, const char *message) {
    snprintf(lexer->error_message, sizeof(lexer->error_message), "%s", message);
    return error_token(lexer, start, line, column);
}

/* A QBasic TYPE SIGIL (a%, b$, c!, d#, e&) against the same character used as
 * an operator or a literal prefix. What separates them is only what PRECEDES
 * the character, which the lexer already knows -- so `a$` can be answered as a
 * sigil while `$19.99` is still answered as a money guess. The same positional
 * technique the reserved-word diagnostics use (run_negative.sh), for the same
 * reason: one character, two different mistakes, two different remedies. */
static int follows_identifier(const Lexer *lexer, const char *start) {
    if (start <= lexer->source) {
        return 0;
    }
    unsigned char prev = (unsigned char)start[-1];
    return prev == '_' || isalnum(prev);
}

/* error_message is char[96]; every message below is written to fit. */
static Token sigil_error(Lexer *lexer, const char *start, int line, int column, char sigil) {
    char message[96];
    snprintf(message, sizeof(message),
             "'%c' is a type sigil; gBASIC has none -- write the name alone", sigil);
    return error_token_message(lexer, start, line, column, message);
}

static int match(Lexer *lexer, char expected) {
    if (is_at_end(lexer) || *lexer->current != expected) {
        return 0;
    }
    advance(lexer);
    return 1;
}

static LexerCommentSink comment_sink = NULL;
static void *comment_sink_ctx = NULL;

void lexer_set_comment_sink(LexerCommentSink sink, void *ctx) {
    comment_sink = sink;
    comment_sink_ctx = ctx;
}

static void skip_spaces_and_comments(Lexer *lexer) {
    for (;;) {
        char ch = peek(lexer);
        if (ch == ' ' || ch == '\r' || ch == '\t') {
            advance(lexer);
        } else if (ch == '\'') {
            const char *start = lexer->current;
            int line = lexer->line;
            int column = lexer->column;
            while (peek(lexer) != '\n' && !is_at_end(lexer)) {
                advance(lexer);
            }
            if (comment_sink) {
                size_t length = (size_t)(lexer->current - start);
                if (length > 0 && start[length - 1] == '\r') {
                    length--;
                }
                comment_sink(comment_sink_ctx, line, column, start, length);
            }
        } else {
            return;
        }
    }
}

static Token string_token(Lexer *lexer, const char *start, int line, int column) {
    while (!is_at_end(lexer)) {
        char ch = advance(lexer);
        if (ch == '"') {
            return make_token(lexer, TOKEN_STRING, start, line, column);
        }
        if (ch == '\\') {
            if (is_at_end(lexer) || peek(lexer) == '\n') {
                return error_token_message(lexer, start, line, column, "unterminated escape sequence");
            }
            char esc = advance(lexer);
            if (esc == 'u') {
                /* \u{HHHH} — consume the braces and hex digits; the parser
                 * validates the value and decodes it to UTF-8. */
                if (is_at_end(lexer) || peek(lexer) != '{') {
                    return error_token_message(lexer, start, line, column,
                                               "invalid escape sequence: \\u must be followed by {");
                }
                advance(lexer);
                int digits = 0;
                while (!is_at_end(lexer) && isxdigit((unsigned char)peek(lexer))) {
                    advance(lexer);
                    digits++;
                }
                if (is_at_end(lexer) || peek(lexer) != '}') {
                    return error_token_message(lexer, start, line, column,
                                               "invalid unicode escape: expected } after \\u{");
                }
                advance(lexer);
                if (digits == 0) {
                    return error_token_message(lexer, start, line, column,
                                               "invalid unicode escape: \\u{} needs hex digits");
                }
            }
            /* AN UNKNOWN ESCAPE IS NO LONGER A LEXER ERROR (2026-09-30). The
             * token carries the raw text and copy_string_literal() in parser.y
             * decides what it means -- keeping both characters and WARNING,
             * rather than refusing the file. Rejecting here made every regex in
             * docs/text_design.md untypable: `"\$([0-9,]+)"` died on the `\$`
             * before the regex engine ever saw it, while the same document
             * correctly says the regex dialect accepts `\d`. Both statements
             * were true and about different layers, and nothing said so. */
        }
    }

    return error_token_message(lexer, start, line, column, "unterminated string");
}

static Token lens_content_token(Lexer *lexer) {
    const char *start = lexer->current;
    int line = lexer->line;
    int column = lexer->column;
    int in_string = 0;
    int escape = 0;

    while (!is_at_end(lexer)) {
        char ch = peek(lexer);
        if (escape) {
            escape = 0;
            advance(lexer);
            continue;
        }
        if (in_string && ch == '\\') {
            escape = 1;
            advance(lexer);
            continue;
        }
        if (ch == '"') {
            in_string = !in_string;
        }
        if (!in_string && ch == '}') {
            Token token = make_token(lexer, TOKEN_LENS_CONTENT, start, line, column);
            lexer->lens_content_mode = 0;
            return token;
        }
        if (ch == '\n') {
            break;
        }
        advance(lexer);
    }

    lexer->lens_content_mode = 0;
    return error_token(lexer, start, line, column);
}

void lexer_begin_lens_content(Lexer *lexer) {
    lexer->lens_content_mode = 1;
}

static Token number_token(Lexer *lexer, const char *start, int line, int column) {
    /* Hexadecimal integer literal: 0x / 0X followed by hex digits (e.g. 0xFF).
     * Only when the leading digit is 0 and at least one hex digit follows the x,
     * so a bare "0" before an identifier is unaffected. strtod parses the
     * "0x..." lexeme to an exact integer value. */
    if (start[0] == '0' && (peek(lexer) == 'x' || peek(lexer) == 'X') &&
        isxdigit((unsigned char)peek_next(lexer))) {
        advance(lexer); /* consume x */
        while (isxdigit((unsigned char)peek(lexer))) {
            advance(lexer);
        }
        return make_token(lexer, TOKEN_NUMBER, start, line, column);
    }

    while (isdigit((unsigned char)peek(lexer))) {
        advance(lexer);
    }

    if (peek(lexer) == '.' && isdigit((unsigned char)peek_next(lexer))) {
        advance(lexer);
        while (isdigit((unsigned char)peek(lexer))) {
            advance(lexer);
        }
    }

    /* Scientific notation: `1e20`, `6.02e23`, `1.5E-3`. Written here rather
     * than left to a helper because until now `1e20` lexed as the NUMBER 1
     * followed by the identifier `e20`, which the grammar reads as a DURATION
     * -- and an unknown unit did not refuse, it printed an unlocated line and
     * answered `0 seconds` with exit 0. So the absence of this literal was not
     * merely an inconvenience; it put a plausible wrong value where a large
     * number was written.
     *
     * AT LEAST ONE DIGIT IS REQUIRED after the optional sign, and that is what
     * keeps this conservative: `1e` is still the number 1 beside an identifier
     * `e`, so nothing that parsed before stops parsing. The hex branch above
     * has already returned, so `0x1e` is untouched. */
    if (peek(lexer) == 'e' || peek(lexer) == 'E') {
        const char *rest = lexer->current + 1;
        if (*rest == '+' || *rest == '-') {
            rest++;
        }
        if (isdigit((unsigned char)*rest)) {
            advance(lexer);                       /* e / E */
            if (peek(lexer) == '+' || peek(lexer) == '-') {
                advance(lexer);
            }
            while (isdigit((unsigned char)peek(lexer))) {
                advance(lexer);
            }
        }
    }

    return make_token(lexer, TOKEN_NUMBER, start, line, column);
}

static int keyword_equals(const char *start, int length, const char *keyword) {
    int keyword_length = (int)strlen(keyword);
    if (length != keyword_length) {
        return 0;
    }

    for (int i = 0; i < length; i++) {
        if (tolower((unsigned char)start[i]) != keyword[i]) {
            return 0;
        }
    }
    return 1;
}

static int text_equals_keyword(const char *start, const char *end, const char *keyword) {
    return keyword_equals(start, (int)(end - start), keyword);
}

/* Defined below, beside the bracket bookkeeping it reads. */
static int lexer_in_brace(Lexer *lexer);

static TokenType identifier_type(const char *start, int length) {
    if (keyword_equals(start, length, "program")) return TOKEN_PROGRAM;
    if (keyword_equals(start, length, "library")) return TOKEN_LIBRARY;
    if (keyword_equals(start, length, "load")) return TOKEN_LOAD;
    if (keyword_equals(start, length, "use")) return TOKEN_USE;
    if (keyword_equals(start, length, "export")) return TOKEN_EXPORT;
    if (keyword_equals(start, length, "if")) return TOKEN_IF;
    if (keyword_equals(start, length, "then")) return TOKEN_THEN;
    if (keyword_equals(start, length, "else")) return TOKEN_ELSE;
    if (keyword_equals(start, length, "end")) return TOKEN_END;
    if (keyword_equals(start, length, "for")) return TOKEN_FOR;
    if (keyword_equals(start, length, "to")) return TOKEN_TO;
    if (keyword_equals(start, length, "step")) return TOKEN_STEP;
    if (keyword_equals(start, length, "do")) return TOKEN_DO;
    if (keyword_equals(start, length, "until")) return TOKEN_UNTIL;
    if (keyword_equals(start, length, "while")) return TOKEN_WHILE;
    if (keyword_equals(start, length, "consider")) return TOKEN_CONSIDER;
    if (keyword_equals(start, length, "break")) return TOKEN_BREAK;
    if (keyword_equals(start, length, "continue")) return TOKEN_CONTINUE;
    if (keyword_equals(start, length, "function")) return TOKEN_FUNCTION;
    if (keyword_equals(start, length, "return")) return TOKEN_RETURN;
    if (keyword_equals(start, length, "print")) return TOKEN_PRINT;
    if (keyword_equals(start, length, "dim")) return TOKEN_DIM;
    if (keyword_equals(start, length, "as")) return TOKEN_AS;
    if (keyword_equals(start, length, "watch")) return TOKEN_WATCH;
    if (keyword_equals(start, length, "unwatch")) return TOKEN_UNWATCH;
    if (keyword_equals(start, length, "without")) return TOKEN_WITHOUT;
    if (keyword_equals(start, length, "watchers")) return TOKEN_WATCHERS;
    if (keyword_equals(start, length, "modifier")) return TOKEN_MODIFIER;
    if (keyword_equals(start, length, "goto")) return TOKEN_GOTO;
    if (keyword_equals(start, length, "gosub")) return TOKEN_GOSUB;
    if (keyword_equals(start, length, "with")) return TOKEN_WITH;
    if (keyword_equals(start, length, "new")) return TOKEN_NEW;
    if (keyword_equals(start, length, "spawn")) return TOKEN_SPAWN;
    if (keyword_equals(start, length, "on")) return TOKEN_ON;
    if (keyword_equals(start, length, "next")) return TOKEN_NEXT;
    if (keyword_equals(start, length, "stop")) return TOKEN_STOP;
    if (keyword_equals(start, length, "error")) return TOKEN_ERROR_VALUE;
    if (keyword_equals(start, length, "true")) return TOKEN_TRUE;
    if (keyword_equals(start, length, "false")) return TOKEN_FALSE;
    if (keyword_equals(start, length, "nothing")) return TOKEN_NOTHING;
    if (keyword_equals(start, length, "unknown")) return TOKEN_UNKNOWN;
    if (keyword_equals(start, length, "and")) return TOKEN_AND;
    if (keyword_equals(start, length, "or")) return TOKEN_OR;
    if (keyword_equals(start, length, "not")) return TOKEN_NOT;
    if (keyword_equals(start, length, "try")) return TOKEN_TRY;
    if (keyword_equals(start, length, "excluding")) return TOKEN_EXCLUDING;
    if (keyword_equals(start, length, "intersecting")) return TOKEN_INTERSECTING;
    if (keyword_equals(start, length, "in")) return TOKEN_IN;
    if (keyword_equals(start, length, "each")) return TOKEN_EACH;
    return TOKEN_IDENT;
}

/* The token an identifier-shaped span would lex as — TOKEN_IDENT if it is an
 * ordinary name, or the keyword's own token if it is reserved.
 *
 * Exposed for the parser's modifier-clause lookahead, which has to decide from
 * raw source whether the thing before a `(` could be a modifier TARGET. A
 * keyword cannot be one, and the authoritative list of keywords is here. There
 * is no other caller and no token stream involved; this is a pure classifier
 * over a span of bytes. */
TokenType lexer_identifier_type(const char *start, int length) {
    return identifier_type(start, length);
}

/* Whether `IDENT on IDENT`, then only blanks or a `'` comment, follows the
 * word `sql`: the exact head of an `sql` block. */
static const char *sql_skip_word(const char *p) {
    if (!(isalpha((unsigned char)*p) || *p == '_')) {
        return NULL;
    }
    while (isalnum((unsigned char)*p) || *p == '_') p++;
    return p;
}

static int sql_head_follows(const char *p) {
    while (*p == ' ' || *p == '\t') p++;
    const char *after = sql_skip_word(p);
    if (!after || (*after != ' ' && *after != '\t')) return 0;
    p = after;
    while (*p == ' ' || *p == '\t') p++;
    const char *on = p;
    after = sql_skip_word(p);
    if (!after || after - on != 2 || tolower((unsigned char)on[0]) != 'o' ||
        tolower((unsigned char)on[1]) != 'n' || (*after != ' ' && *after != '\t')) {
        return 0;
    }
    p = after;
    while (*p == ' ' || *p == '\t') p++;
    after = sql_skip_word(p);
    if (!after) return 0;
    p = after;
    if (*p == '.') {
        /* `sql mine on store.shop`: on a library's database (gap G6) */
        after = sql_skip_word(p + 1);
        if (!after) return 0;
        p = after;
    }
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    return *p == '\n' || *p == '\'' || *p == '\0';
}

static int sql_word_is(const char *p, const char *word) {
    for (; *word; p++, word++) {
        if (tolower((unsigned char)*p) != *word) return 0;
    }
    return 1;
}

/* Whether the line at `p` reads `end sql`, blanks around the words. */
static int sql_end_line(const char *p) {
    while (*p == ' ' || *p == '\t') p++;
    if (!sql_word_is(p, "end") || (p[3] != ' ' && p[3] != '\t')) return 0;
    p += 3;
    while (*p == ' ' || *p == '\t') p++;
    if (!sql_word_is(p, "sql")) return 0;
    p += 3;
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    return *p == '\n' || *p == '\'' || *p == '\0';
}

/* AN `sql` BLOCK'S BODY, raw: every line up to the one reading `end sql`, as
 * ONE token, so SQL is never lexed as gBASIC. The block ends at `end sql`
 * rather than a bare `end` because SQL has its own END -- a CASE expression's,
 * which is written on a line of its own as often as not. The lexer is left at
 * the start of the `end sql` line, which then lexes as ordinary words.
 *
 * Running off the end of the text is an UNCLOSED block, and the message says
 * `unclosed '`, the shape the prompt reads as "give me the rest". */
static Token sql_body_token(Lexer *lexer) {
    lexer->sql_body_pending = 0;
    const char *start = lexer->current;
    int line = lexer->line;
    int column = lexer->column;
    for (;;) {
        if (is_at_end(lexer)) {
            char message[96];
            snprintf(message, sizeof(message),
                     "unclosed 'sql' block opened on line %d -- it ends at a line reading end sql",
                     lexer->sql_open_line);
            return error_token_message(lexer, start, line, column, message);
        }
        if (lexer->column == 1 && sql_end_line(lexer->current)) {
            Token t;
            t.type = TOKEN_SQL_TEXT;
            t.start = start;
            t.length = (int)(lexer->current - start);
            t.line = line;
            t.column = column;
            return t;
        }
        advance(lexer);
    }
}

static Token identifier_token(Lexer *lexer, const char *start, int line, int column) {
    while (isalnum((unsigned char)peek(lexer)) || peek(lexer) == '_') {
        advance(lexer);
    }
    if (text_equals_keyword(start, lexer->current, "end")) {
        const char *saved_current = lexer->current;
        int saved_line = lexer->line;
        int saved_column = lexer->column;
        while (peek(lexer) == ' ' || peek(lexer) == '\t' || peek(lexer) == '\r') {
            advance(lexer);
        }
        const char *word_start = lexer->current;
        while (isalnum((unsigned char)peek(lexer)) || peek(lexer) == '_') {
            advance(lexer);
        }
        if (text_equals_keyword(word_start, lexer->current, "consider")) {
            if (lexer->consider_depth > 0) {
                lexer->consider_depth--;
            }
            return make_token(lexer, TOKEN_END_CONSIDER, start, line, column);
        }
        lexer->current = saved_current;
        lexer->line = saved_line;
        lexer->column = saved_column;
    }
    TokenType type = identifier_type(start, (int)(lexer->current - start));

    /* `wait until`: WAIT IS A KEYWORD ONLY WHEN `until` FOLLOWS on the same
     * line (docs/watch_scope_design.md §4). `until` is already reserved, so
     * the pair can mean nothing else, and every other `wait` stays a name:
     * gdash's throttle has a variable called `wait`, and `{ wait: 10 }` is
     * gsql.close's option. Reserving the word outright would have broken them. */
    if (type == TOKEN_IDENT && keyword_equals(start, (int)(lexer->current - start), "wait")) {
        const char *after = lexer->current;
        while (*after == ' ' || *after == '\t') {
            after++;
        }
        const char *word = after;
        while (isalnum((unsigned char)*after) || *after == '_') {
            after++;
        }
        if (after > word && text_equals_keyword(word, after, "until")) {
            type = TOKEN_WAIT;
        }
    }

    /* A KEYWORD USED AS A RECORD KEY IS A NAME, NOT A KEYWORD.
     *
     * `{ OR: 1 }` used to lex `OR` as the keyword, and the grammar then mapped
     * every keyword token to a canonical LOWERCASE spelling -- so the key was
     * stored as "or", `r["OR"]` missed, and `{ OR: 1, or: 2 }` silently became
     * a record with two fields both called "or". Identifiers are
     * case-sensitive and keywords are not, so whether a field name kept its
     * case depended on whether it happened to collide with a keyword.
     *
     * Fixing it HERE rather than in the grammar is what preserves the case:
     * emitting TOKEN_IDENT hands the parser the original span, which it copies
     * verbatim, where a grammar rule only ever had the token's identity to work
     * from.
     *
     * The context test is exact rather than heuristic. Inside an open `{` --
     * tracked already for line continuation -- an identifier-shaped word
     * followed by `:` can only be a record key: a brace MODIFIER clause
     * (`x {USD}= 5`) contains no colon, and `consider` recognises its branches
     * by column rather than by brace. Anything else that reaches this point is
     * still lexed as the keyword it is. */
    /* The same rule after a DOT. `r.OR` is a field read, so `OR` is a name --
     * and without this the literal and the access would disagree, which is
     * worse than the original defect: `{ OR: 1, or: 2 }` would store two keys
     * while `r.OR` read only the lowercase one. The preceding byte is the
     * whole test; a `.` can only be field access here, since a number's
     * decimal point never precedes an identifier character. */
    if (type != TOKEN_IDENT && start > lexer->source && start[-1] == '.') {
        type = TOKEN_IDENT;
    }

    /* THE `window` BLOCK'S OPENER, and nothing is reserved to get it.
     *
     * Fired only for the exact three-token shape `window IDENT (`. MEASURED
     * 2026-10-17 across every .bas and .gb in the tree: 153 uses of the word
     * and ZERO instances of that shape, so no existing program changes
     * meaning -- which is the same safety argument the inline modifier rested
     * on (`{IDENT}` meant nothing before).
     *
     * IT NEEDS ITS OWN TOKEN rather than riding the `server` block's
     * `IDENT IDENT (` head: sharing that costs 2 reduce/reduce, because after
     * `IDENT IDENT ( ... ) NEWLINE` the parser cannot tell which body is
     * coming, and bison's counterexample names exactly that. With its own
     * token the window block measures ZERO. See docs/qt_gui_design.md §5.2.
     *
     * NO STATEMENT-START TEST IS NEEDED, and the lexer has no state for one:
     * the three-token shape is not legal gBASIC in any other position, so
     * firing wherever it appears turns no working program into a different
     * one. After a DOT the rule above has already made this an IDENT. */
    if (type == TOKEN_IDENT && keyword_equals(start, (int)(lexer->current - start), "window")) {
        const char *probe = lexer->current;
        while (*probe == ' ' || *probe == '\t') probe++;
        if (isalpha((unsigned char)*probe) || *probe == '_') {
            while (isalnum((unsigned char)*probe) || *probe == '_') probe++;
            while (*probe == ' ' || *probe == '\t') probe++;
            if (*probe == '(') {
                type = TOKEN_WINDOW_OPEN;
            }
        }
    }

    /* G-SQL'S DECLARATIONS, on the window block's argument (docs/gsql_design.md
     * §2.1, measured there: ZERO instances of either shape in the tree, so no
     * program changes meaning, and both heads cost zero conflicts).
     *
     * `database IDENT (` opens a database declaration. `sql IDENT on IDENT`
     * opens a statement block, and only when nothing but blanks or a comment
     * follows on the line -- the body starts on the next line, and the lexer
     * delivers it whole (sql_body_token). */
    if (type == TOKEN_IDENT && keyword_equals(start, (int)(lexer->current - start), "database")) {
        const char *probe = lexer->current;
        while (*probe == ' ' || *probe == '\t') probe++;
        if (isalpha((unsigned char)*probe) || *probe == '_') {
            while (isalnum((unsigned char)*probe) || *probe == '_') probe++;
            while (*probe == ' ' || *probe == '\t') probe++;
            if (*probe == '(') {
                type = TOKEN_DATABASE_OPEN;
            }
        }
    }
    /* A SHAPE'S HEAD (docs/shapes_design.md §3): `shape NAME` and nothing
     * after it but blanks or a comment. Measured 2026-11-26: that line is a
     * syntax error in every earlier gBASIC, while `shape` as a variable, a
     * function, a parameter and `frame.shape(df)` all parse -- so the word is
     * not reserved and no program that ran changes meaning
     * (tests/run_reserved_forms.sh). AT A STATEMENT'S START, as well: only
     * blanks between the word and the line's beginning. Without that,
     * `if shape(t) != fam.shape then` (stdlib/ari_discover.bas) read the
     * FIELD `shape` and the keyword after it as a shape's head; run_check's
     * stdlib tier found it. */
    const char *line_start = start;
    while (line_start > lexer->source && (line_start[-1] == ' ' || line_start[-1] == '\t')) {
        line_start--;
    }
    if (type == TOKEN_IDENT && (line_start == lexer->source || line_start[-1] == '\n') &&
        keyword_equals(start, (int)(lexer->current - start), "shape")) {
        const char *probe = lexer->current;
        while (*probe == ' ' || *probe == '\t') probe++;
        if (probe > lexer->current && (isalpha((unsigned char)*probe) || *probe == '_')) {
            while (isalnum((unsigned char)*probe) || *probe == '_') probe++;
            while (*probe == ' ' || *probe == '\t' || *probe == '\r') probe++;
            if (*probe == '\n' || *probe == '\'' || *probe == '\0') {
                type = TOKEN_SHAPE_OPEN;
            }
        }
    }
    if (type == TOKEN_IDENT && keyword_equals(start, (int)(lexer->current - start), "sql") &&
        sql_head_follows(lexer->current)) {
        type = TOKEN_SQL_OPEN;
        lexer->sql_body_pending = 1;
        lexer->sql_open_line = line;
    }

    if (type != TOKEN_IDENT && lexer_in_brace(lexer)) {
        const char *saved_current = lexer->current;
        int saved_line = lexer->line;
        int saved_column = lexer->column;
        while (peek(lexer) == ' ' || peek(lexer) == '\t' || peek(lexer) == '\r') {
            advance(lexer);
        }
        int is_key = (peek(lexer) == ':');
        lexer->current = saved_current;
        lexer->line = saved_line;
        lexer->column = saved_column;
        if (is_key) {
            type = TOKEN_IDENT;
        }
    }

    if (type == TOKEN_IDENT && peek(lexer) == '.' &&
        (isalpha((unsigned char)peek_next(lexer)) || peek_next(lexer) == '_')) {
        const char *saved_current = lexer->current;
        int saved_line = lexer->line;
        int saved_column = lexer->column;

        advance(lexer);
        while (isalnum((unsigned char)peek(lexer)) || peek(lexer) == '_') {
            advance(lexer);
        }

        const char *after_second_ident = lexer->current;
        int after_second_line = lexer->line;
        int after_second_column = lexer->column;
        while (peek(lexer) == ' ' || peek(lexer) == '\t' || peek(lexer) == '\r') {
            advance(lexer);
        }
        if (peek(lexer) == '(') {
            lexer->current = after_second_ident;
            lexer->line = after_second_line;
            lexer->column = after_second_column;
            return make_token(lexer, TOKEN_QUALIFIED_IDENT, start, line, column);
        }

        lexer->current = saved_current;
        lexer->line = saved_line;
        lexer->column = saved_column;
    }
    if (type == TOKEN_CONSIDER) {
        if (lexer->consider_depth < 64) {
            lexer->consider_columns[lexer->consider_depth] = column;
        }
        lexer->consider_depth++;
    } else if (lexer->consider_depth > 0 &&
               column == lexer->consider_columns[lexer->consider_depth - 1] &&
               type == TOKEN_IF) {
        type = TOKEN_CONSIDER_IF;
    } else if (lexer->consider_depth > 0 &&
               column == lexer->consider_columns[lexer->consider_depth - 1] &&
               type == TOKEN_ELSE) {
        type = TOKEN_CONSIDER_ELSE;
    }
    return make_token(lexer, type, start, line, column);
}

void lexer_init(Lexer *lexer, const char *source) {
    lexer_init_at(lexer, source, 1);
}

/* Same, for a buffer that is an EXCERPT of something larger: `first_line` is
 * the line number its first character really has. The prompt needs it because
 * a question with no statement reading is run by WRAPPING it -- `print (`, the
 * text, `)` -- which puts the author's one typed line on line 2 of a buffer
 * they typed one line of, and every diagnostic then named a line that does not
 * exist. Numbering the wrapper's opener line 0 makes the text line 1 again.
 *
 * Nothing about this is prompt-specific: any host parsing a fragment of a
 * document (the LSP, a doc-example extractor) has the same question to answer,
 * and answering it here is the only place it can be answered -- the offsets are
 * stamped onto every AST node as it is built, and BOTH parse and runtime
 * diagnostics read them from there. */
void lexer_init_at(Lexer *lexer, const char *source, int first_line) {
    lexer->source = source;
    lexer->current = source;
    /* A UTF-8 BYTE-ORDER MARK is how the text says its encoding, not text:
     * Notepad's "UTF-8 with BOM", PowerShell 5.1's `Set-Content -Encoding
     * utf8`, and PowerShell PIPING into a native program all put one first,
     * and each read as "lexer error at 1:1: unexpected token" -- a valid
     * program refused for a byte the author cannot see. Skipped here, so
     * offsets stay offsets into the real file and columns still start at 1. */
    if ((unsigned char)source[0] == 0xEF && (unsigned char)source[1] == 0xBB &&
        (unsigned char)source[2] == 0xBF) {
        lexer->current = source + 3;
    }
    lexer->error_message[0] = '\0';
    lexer->line = first_line;
    lexer->column = 1;
    lexer->lens_content_mode = 0;
    lexer->consider_depth = 0;
    lexer->bracket_depth = 0;
    lexer->sql_body_pending = 0;
    lexer->sql_open_line = 0;
    lexer->last_type = -1;
    lexer->before_last_type = -1;
}

static void bracket_open(Lexer *lexer, char ch, int line) {
    if (lexer->bracket_depth < GBASIC_BRACKET_STACK) {
        lexer->bracket_chars[lexer->bracket_depth] = ch;
        lexer->bracket_lines[lexer->bracket_depth] = line;
    }
    lexer->bracket_depth++;
}

/* Is the innermost unclosed bracket a `{`? Used to tell a record key from a
 * keyword; the stack is maintained for line continuation and reused here. */
static int lexer_in_brace(Lexer *lexer) {
    if (lexer->bracket_depth <= 0 ||
        lexer->bracket_depth > GBASIC_BRACKET_STACK) {
        return 0;
    }
    return lexer->bracket_chars[lexer->bracket_depth - 1] == '{';
}

static void bracket_close(Lexer *lexer) {
    if (lexer->bracket_depth > 0) {
        lexer->bracket_depth--;
    }
}

static Token lexer_scan(Lexer *lexer);
static int ends_unfinished(int type, int before);

Token lexer_next(Lexer *lexer) {
    Token t = lexer_scan(lexer);
    lexer->before_last_type = lexer->last_type;
    lexer->last_type = (int)t.type;
    if (ends_unfinished(lexer->last_type, lexer->before_last_type)) {
        int n = t.length < (int)sizeof(lexer->unfinished_op) - 1
                    ? t.length : (int)sizeof(lexer->unfinished_op) - 1;
        memcpy(lexer->unfinished_op, t.start, (size_t)n);
        lexer->unfinished_op[n] = '\0';
        lexer->unfinished_line = t.line;
    }
    return t;
}

/* After the `{` at `p`: does its group close on this line and have `=`, a
 * compound assignment or a comparison next? Then it is an assignment clause,
 * `x {date}= s`, `r{join ","} = list`, `name{upper} += "cd"`, or a
 * comparison's lens, `a {caseless} < b`. */
static int brace_clause_follows(const char *p) {
    int depth = 0, in_string = 0, escape = 0;
    for (; *p && *p != '\n'; p++) {
        if (escape) { escape = 0; continue; }
        if (*p == '\\' && in_string) { escape = 1; continue; }
        if (*p == '"') { in_string = !in_string; continue; }
        if (in_string) continue;
        if (*p == '{') depth++;
        else if (*p == '}') {
            if (depth == 0) {
                p++;
                while (*p == ' ' || *p == '\t') p++;
                return *p == '=' || *p == '<' || *p == '>' || *p == '!' ||
                       ((*p == '+' || *p == '-' || *p == '*' || *p == '/') && p[1] == '=');
            }
            depth--;
        }
    }
    return 0;
}

/* A line ending in a binary operator is unfinished too, since nothing can
 * follow the operator on that line: `total = a +` continues with the next
 * line as `(` does (Studio's ask, Matthew 2026-11-28). Not `=`, which is
 * also assignment and ends a modifier clause (`x {date}=`), and not after a
 * dot, where `or` and `and` are field names (`r.or`). */
static int ends_unfinished(int type, int before) {
    if (before == TOKEN_DOT) {
        return 0;
    }
    switch (type) {
    case TOKEN_PLUS: case TOKEN_MINUS: case TOKEN_STAR: case TOKEN_SLASH:
    case TOKEN_AND: case TOKEN_OR:
    case TOKEN_EXCLUDING: case TOKEN_INTERSECTING:
    case TOKEN_OP_NE: case TOKEN_OP_GT: case TOKEN_OP_LT:
    case TOKEN_OP_GE: case TOKEN_OP_LE:
    case TOKEN_OP_NGT: case TOKEN_OP_NLT: case TOKEN_OP_NGE: case TOKEN_OP_NLE:
        return 1;
    default:
        return 0;
    }
}

static Token lexer_scan(Lexer *lexer) {
    if (lexer->lens_content_mode) {
        return lens_content_token(lexer);
    }
    if (lexer->sql_body_pending == 2) {
        return sql_body_token(lexer);
    }

    skip_spaces_and_comments(lexer);
    /* Inside brackets the statement is unfinished, so a line break is
     * whitespace rather than a terminator. Iterative, not recursive: a blank
     * line costs nothing and a thousand of them must not cost a stack. */
    while ((lexer->bracket_depth > 0 || ends_unfinished(lexer->last_type, lexer->before_last_type)) &&
           !is_at_end(lexer) && peek(lexer) == '\n') {
        advance(lexer);
        skip_spaces_and_comments(lexer);
    }

    const char *start = lexer->current;
    int line = lexer->line;
    int column = lexer->column;
    if (is_at_end(lexer)) {
        /* An unclosed bracket has swallowed every newline to here. Say which
         * one and where it opened: without this the parser reports an
         * unexpected end of file, which points at the wrong end of the file. */
        if (lexer->bracket_depth > 0) {
            int index = lexer->bracket_depth - 1;
            if (index >= GBASIC_BRACKET_STACK) {
                index = GBASIC_BRACKET_STACK - 1;
            }
            char message[96];
            snprintf(message, sizeof(message),
                     "unclosed '%c' opened on line %d -- a line break inside brackets continues the statement",
                     lexer->bracket_chars[index], lexer->bracket_lines[index]);
            lexer->bracket_depth = 0;
            return error_token_message(lexer, start, line, column, message);
        }
        if (ends_unfinished(lexer->last_type, lexer->before_last_type)) {
            char message[96];
            snprintf(message, sizeof(message),
                     "line %d ends in '%s', which continues the statement, but the file ended",
                     lexer->unfinished_line, lexer->unfinished_op);
            lexer->last_type = TOKEN_EOF;
            return error_token_message(lexer, start, line, column, message);
        }
        return make_token(lexer, TOKEN_EOF, start, line, column);
    }

    char ch = advance(lexer);
    if (ch == '\n') {
        if (lexer->sql_body_pending == 1) {
            lexer->sql_body_pending = 2;
        }
        return make_token(lexer, TOKEN_NEWLINE, start, line, column);
    }
    if (isalpha((unsigned char)ch) || ch == '_') {
        return identifier_token(lexer, start, line, column);
    }
    if (isdigit((unsigned char)ch)) {
        return number_token(lexer, start, line, column);
    }

    switch (ch) {
    case '"': return string_token(lexer, start, line, column);
    case '=': return make_token(lexer, TOKEN_OP_EQ, start, line, column);
    case '!':
        if (match(lexer, '=')) return make_token(lexer, TOKEN_OP_NE, start, line, column);
        if (match(lexer, '>')) {
            if (match(lexer, '=')) return make_token(lexer, TOKEN_OP_NGE, start, line, column);
            return make_token(lexer, TOKEN_OP_NGT, start, line, column);
        }
        if (match(lexer, '<')) {
            if (match(lexer, '=')) return make_token(lexer, TOKEN_OP_NLE, start, line, column);
            return make_token(lexer, TOKEN_OP_NLT, start, line, column);
        }
        /* Not `!=`, `!>` or `!<`, so a lone `!`. After a name it is QBasic's
         * single-precision sigil; anywhere else there is nothing to advise. */
        if (follows_identifier(lexer, start)) {
            return sigil_error(lexer, start, line, column, '!');
        }
        break;
    case '>':
        if (match(lexer, '=')) return make_token(lexer, TOKEN_OP_GE, start, line, column);
        return make_token(lexer, TOKEN_OP_GT, start, line, column);
    case '<':
        if (match(lexer, '=')) return make_token(lexer, TOKEN_OP_LE, start, line, column);
        /* `<>` IS NOT A TYPO, IT IS WHAT THE READER LEARNED. It is not-equal in
         * QBasic, VB and every BASIC a reader of this one arrives from, so it
         * belongs with the `\` `^` `%` `&` family below rather than being left
         * to the grammar -- which lexed it as `<` then `>` and reported
         * `unexpected OP_GT`, naming the SECOND HALF of the operator and never
         * mentioning `!=`.
         *
         * Reported by the gbasic-book session (2026-10-04) as an aside while
         * revising the chapter that had complained the `^`/`%` refusals named
         * neither the character typed nor the thing to type instead -- those
         * two had since been written and this one had not. Found by sweeping
         * the rest of what a QBasic reader types, which is also how `let` and
         * `rem` below were found. */
        if (peek(lexer) == '>') {
            advance(lexer);
            return error_token_message(lexer, start, line, column,
                                       "'<>' is not an operator; not-equal is != -- a != b");
        }
        return make_token(lexer, TOKEN_OP_LT, start, line, column);
    case '+':
        if (match(lexer, '=')) return make_token(lexer, TOKEN_PLUS_EQ, start, line, column);
        return make_token(lexer, TOKEN_PLUS, start, line, column);
    case '-':
        if (match(lexer, '=')) return make_token(lexer, TOKEN_MINUS_EQ, start, line, column);
        return make_token(lexer, TOKEN_MINUS, start, line, column);
    case '*':
        if (match(lexer, '=')) return make_token(lexer, TOKEN_STAR_EQ, start, line, column);
        return make_token(lexer, TOKEN_STAR, start, line, column);
    case '/':
        if (match(lexer, '=')) return make_token(lexer, TOKEN_SLASH_EQ, start, line, column);
        return make_token(lexer, TOKEN_SLASH, start, line, column);
    case '(': bracket_open(lexer, '(', line); return make_token(lexer, TOKEN_LPAREN, start, line, column);
    case ')': bracket_close(lexer); return make_token(lexer, TOKEN_RPAREN, start, line, column);
    case '[': bracket_open(lexer, '[', line); return make_token(lexer, TOKEN_LBRACKET, start, line, column);
    case ']': bracket_close(lexer); return make_token(lexer, TOKEN_RBRACKET, start, line, column);
    case '{': {
        /* A PATH'S BRACES, `shop.customer[3]{ name, email }`
         * (docs/gsql_paths_design.md §3.5): right after a name or a `]`, and
         * not an assignment clause, which always has `=` after its `}`
         * (`x {date}= s`). A keyword is not a name, so `return {USD}"1"` and
         * `print {date}s` are untouched. Measured 2026-11-17 over every .bas
         * in the tree: no program had this shape. After a `)` too since
         * 2026-11-20, so a call's answer takes braces (`made(x){ a }`, plain
         * data's braces): measured then, the tree's two `) {` are a lens
         * comparison, `(d) {day}= (e)`, which has its `=` and stays one. */
        if ((lexer->last_type == TOKEN_IDENT || lexer->last_type == TOKEN_QUALIFIED_IDENT ||
             lexer->last_type == TOKEN_RBRACKET || lexer->last_type == TOKEN_RPAREN) &&
            !brace_clause_follows(lexer->current)) {
            bracket_open(lexer, '{', line);
            return make_token(lexer, TOKEN_PATH_LBRACE, start, line, column);
        }
        /* `{ IDENT }` EXACTLY -- an inline type modifier, recognised HERE
         * rather than in the grammar. `{a}` and `{a: 1}` differ only at their
         * THIRD token, which LALR(1) cannot see from the brace: adding the
         * rule to the grammar costs a shift/reduce conflict, and this project
         * rejected `IDENT expression` as a statement form over four of them.
         * The lexer may look as far ahead as it likes, so it costs zero.
         * Measured both ways, 2026-09-22.
         *
         * SAFE BECAUSE `{IDENT}` MEANT NOTHING BEFORE: `r = {x}` is a parse
         * error (`unexpected RBRACE, expecting OP_EQ or COLON`), so no
         * existing program contains this shape and nothing changes meaning.
         *
         * IT ALSO CLAIMS THE COMMONEST ASSIGNMENT CLAUSE -- `x {date}= s` is
         * this exact shape -- so `comparison_lens` accepts this token as well
         * as the LBRACE/lens-mode spelling a clause WITH ARGUMENTS still
         * takes. A MULTI-WORD name (`{end of month}`) still falls through to
         * the old path untouched; a qualified one (`{mylib.upper}`) is one
         * word and is recognised here. */
        const char *probe = lexer->current;
        while (*probe == ' ' || *probe == '\t') probe++;
        if (isalpha((unsigned char)*probe) || *probe == '_') {
            const char *name_start = probe;
            while (isalnum((unsigned char)*probe) || *probe == '_') probe++;
            /* A LIBRARY-qualified name is one word too: `{money.usd}`. The dot
             * must be followed by another word, so a trailing `{a.}` falls
             * through to the old path rather than arriving here as a modifier
             * whose name half is empty. */
            while (*probe == '.' &&
                   (isalpha((unsigned char)probe[1]) || probe[1] == '_')) {
                probe++;
                while (isalnum((unsigned char)*probe) || *probe == '_') probe++;
            }
            size_t name_len = (size_t)(probe - name_start);
            const char *after = probe;
            while (*after == ' ' || *after == '\t') after++;
            if (*after == '}' && name_len > 0) {
                Token t;
                /* NAMING A TYPE, OR APPLYING TO SOMETHING? What follows the
                 * `}` settles it, and only the lexer can ask: a `,`, a `)` or
                 * a newline means the modifier is being NAMED (`type: {USD}`),
                 * anything else means it applies to what comes next
                 * (`{USD}19.99`, `x {date}= s`).
                 *
                 * `=` IS DELIBERATELY NOT IN THE SET, because `x {date}= s` is
                 * the commonest clause in the language and must keep arriving
                 * as MODIFIER_PREFIX. Nor is `}`, so a bare modifier inside a
                 * RECORD LITERAL still refuses -- a record is built at run time
                 * and a type name belongs to a declaration (the decision in
                 * docs/qt_gui_design.md §5.2). */
                const char *tail = after + 1;
                while (*tail == ' ' || *tail == '\t') tail++;
                int names_a_type = (*tail == ',' || *tail == ')' ||
                                    *tail == '\n' || *tail == '\r' ||
                                    *tail == '\0');
                t.type = names_a_type ? TOKEN_MODIFIER_VALUE
                                      : TOKEN_MODIFIER_PREFIX;
                /* The span is the NAME, not the braces: it is what the parser
                 * copies and what a diagnostic has to point at. */
                t.start = name_start;
                t.length = (int)name_len;
                t.line = line;
                t.column = column;
                /* From lexer->current, not `start`: the `{` was consumed by
                 * advance(), which counted its column already. Counting from
                 * `start` put every token after a modifier one column right
                 * (found 2026-11-10 by source_comments' corpus tier). */
                lexer->column += (int)((after + 1) - lexer->current);
                lexer->current = after + 1;
                return t;
            }
            /* AND EVERY OTHER MODIFIER SHAPE, 2026-10-03: `{split ","}`,
             * `{end of month}`, `{trimmed; upper}`. Only the ONE-WORD form was
             * recognised here, so the inline form reached one of the four
             * shapes a clause can take -- and once a clause could CHAIN, the
             * asymmetry was something a reader met on their first
             * `print({end of month}d)`.
             *
             * THE DECISION IS ONE TOKEN PAST THE IDENTIFIER, not a scan for a
             * top-level separator. A record literal always has `:`, `=` or `(`
             * there and a modifier never does -- and that follow-set is DERIVED
             * from the grammar's own `record_field_list` productions rather
             * than surveyed by hand (tests/run_inline_modifier.sh asks
             * src/parser.y and fails if a fourth token joins it).
             *
             *   { a: 1 }                    COLON   -> record
             *   { a = 1 }                   OP_EQ   -> record
             *   { serial (reset 7): 0 }     LPAREN  -> record (the PBI policy form)
             *   { "k": 1 }                  starts with a STRING, never reaches here
             *   {}  { }                     no identifier, never reaches here
             *   { a, b }                    NOT A FORM -- a parse error today
             *
             * MEASURED BEFORE RELYING ON IT: `{wrap("[")}` is not a modifier
             * (the paren clause form was retired by PLAT-BRACE and reports
             * `assign modifier not found: wrap("[")`), so `(` is record-only.
             *
             * A NEWLINE BAILS OUT. A modifier clause already could not span one
             * -- measured, `{join\n"-"}` is a lexer error -- while a record
             * literal spans lines routinely, so stopping at a newline cannot
             * misread a record and costs the modifier nothing. It also keeps
             * the column bookkeeping below a single-line arithmetic. */
            if (*after != ':' && *after != '=' && *after != '(' && name_len > 0) {
                const char *scan = after;
                int in_string = 0;
                int escape = 0;
                int depth = 0;
                const char *close = NULL;
                while (*scan && *scan != '\n') {
                    if (escape) { escape = 0; scan++; continue; }
                    if (*scan == '\\' && in_string) { escape = 1; scan++; continue; }
                    if (*scan == '"') { in_string = !in_string; scan++; continue; }
                    if (!in_string) {
                        if (*scan == '{') { depth++; }
                        else if (*scan == '}') {
                            if (depth == 0) { close = scan; break; }
                            depth--;
                        }
                    }
                    scan++;
                }
                if (close) {
                    const char *end = close;
                    while (end > name_start &&
                           (end[-1] == ' ' || end[-1] == '\t')) {
                        end--;
                    }
                    Token t;
                    t.type = TOKEN_MODIFIER_PREFIX;
                    /* The whole PHRASE, which is what `parse_modifier_use`
                     * takes: it splits the stages, then the library qualifier,
                     * and the resolver separates the name from its arguments by
                     * longest match. The clause form has always handed it this
                     * same text through the lens path. */
                    t.start = name_start;
                    t.length = (int)(end - name_start);
                    t.line = line;
                    t.column = column;
                    lexer->column += (int)((close + 1) - lexer->current);
                    lexer->current = close + 1;
                    return t;
                }
            }
        }
        bracket_open(lexer, '{', line);
        return make_token(lexer, TOKEN_LBRACE, start, line, column);
    }
    case '}': bracket_close(lexer); return make_token(lexer, TOKEN_RBRACE, start, line, column);
    case ',': return make_token(lexer, TOKEN_COMMA, start, line, column);
    case '.': return make_token(lexer, TOKEN_DOT, start, line, column);
    case ':': return make_token(lexer, TOKEN_COLON, start, line, column);
    /* There is no money literal, and '$' is the guess everyone makes first.
     * A targeted message teaches the modifier form instead of just refusing:
     * sigils privilege one currency and change over time, so money is a
     * modifier on a plain number -- p = {USD}19.99, the inline form, which
     * works in any expression where `p {USD}= 19.99` works only in an
     * assignment (see reference.md; the advice named the paren spelling,
     * refused since PLAT-BRACE, until 2026-11-20, and nothing ran it; then
     * the assignment form, until later that day).
     *
     * SPLIT BY POSITION 2026-09-30: `a$ = "x"` is not a money guess at all, it
     * is QBasic's string sigil, and answering it with advice about `p {USD}=`
     * names a remedy for a mistake the reader did not make. */
    case '$':
        if (follows_identifier(lexer, start)) {
            return sigil_error(lexer, start, line, column, '$');
        }
        return error_token_message(lexer, start, line, column,
                                   "'$' is not a money literal; write p = {USD}19.99 -- money is a modifier on a plain number");
    /* The QBasic arithmetic a reader types before they have read anything.
     * Each names a call that EXISTS -- measured: pow(2,3) is 8, floor(7/2) is 3,
     * mod(-7,3) is 2 -- because web.configure shipped a refusal naming a remedy
     * that did not, and that is the mistake worth not repeating. `dim` has had
     * this treatment since the beginning and these did not, which is what makes
     * it an inconsistency rather than a policy. */
    case '\\':
        return error_token_message(lexer, start, line, column,
                                   "'\\' is not an operator; integer division is floor(a / b)");
    case '^':
        return error_token_message(lexer, start, line, column,
                                   "'^' is not an operator; exponentiation is pow(a, b)");
    /* C's and JavaScript's conditional, `c ? a : b` (DOGFOOD 2026-11-20):
       the bare "unexpected token" named neither the absence nor the fix. A
       `?` is used nowhere else in gBASIC, so the sentence cannot misfire. */
    case '?':
        return error_token_message(lexer, start, line, column,
                                   "gBASIC has no `c ? a : b`; write `a if c else b`");
    /* QBasic's print separator (2026-11-26, found writing the rules card):
       `print a; b` said only "unexpected token". `;` is used nowhere else. */
    case ';':
        return error_token_message(lexer, start, line, column,
                                   "';' is not gBASIC; print takes one expression -- print a + \" \" + b");
    case '%':
        if (follows_identifier(lexer, start)) {
            return sigil_error(lexer, start, line, column, '%');
        }
        return error_token_message(lexer, start, line, column,
                                   "'%' is not an operator; the remainder is mod(a, b)");
    case '#':
        if (follows_identifier(lexer, start)) {
            return sigil_error(lexer, start, line, column, '#');
        }
        break;
    case '&':
        if (follows_identifier(lexer, start)) {
            return sigil_error(lexer, start, line, column, '&');
        }
        return error_token_message(lexer, start, line, column,
                                   "'&' does not join text; use + -- \"a\" + \"b\"");
    }

    return error_token(lexer, start, line, column);
}

const char *token_type_name(TokenType type) {
    switch (type) {
    case TOKEN_EOF: return "EOF";
    case TOKEN_IDENT: return "IDENT";
    case TOKEN_QUALIFIED_IDENT: return "QUALIFIED_IDENT";
    case TOKEN_NUMBER: return "NUMBER";
    case TOKEN_STRING: return "STRING";
    case TOKEN_LENS_CONTENT: return "LENS_CONTENT";
    case TOKEN_PROGRAM: return "PROGRAM";
    case TOKEN_LIBRARY: return "LIBRARY";
    case TOKEN_LOAD: return "LOAD";
    case TOKEN_USE: return "USE";
    case TOKEN_EXPORT: return "EXPORT";
    case TOKEN_IF: return "IF";
    case TOKEN_CONSIDER_IF: return "CONSIDER_IF";
    case TOKEN_THEN: return "THEN";
    case TOKEN_ELSE: return "ELSE";
    case TOKEN_CONSIDER_ELSE: return "CONSIDER_ELSE";
    case TOKEN_END: return "END";
    case TOKEN_END_CONSIDER: return "END_CONSIDER";
    case TOKEN_FOR: return "FOR";
    case TOKEN_EACH: return "EACH";
    case TOKEN_TO: return "TO";
    case TOKEN_STEP: return "STEP";
    case TOKEN_WHILE: return "WHILE";
    case TOKEN_DO: return "DO";
    case TOKEN_UNTIL: return "UNTIL";
    case TOKEN_WAIT: return "WAIT";
    case TOKEN_CONSIDER: return "CONSIDER";
    case TOKEN_BREAK: return "BREAK";
    case TOKEN_CONTINUE: return "CONTINUE";
    case TOKEN_FUNCTION: return "FUNCTION";
    case TOKEN_RETURN: return "RETURN";
    case TOKEN_PRINT: return "PRINT";
    case TOKEN_DIM: return "DIM";
    case TOKEN_AS: return "AS";
    case TOKEN_WATCH: return "WATCH";
    case TOKEN_UNWATCH: return "UNWATCH";
    case TOKEN_WITHOUT: return "WITHOUT";
    case TOKEN_WATCHERS: return "WATCHERS";
    case TOKEN_MODIFIER: return "MODIFIER";
    case TOKEN_GOTO: return "GOTO";
    case TOKEN_GOSUB: return "GOSUB";
    case TOKEN_WITH: return "WITH";
    case TOKEN_NEW: return "NEW";
    case TOKEN_SPAWN: return "SPAWN";
    case TOKEN_ON: return "ON";
    case TOKEN_NEXT: return "NEXT";
    case TOKEN_STOP: return "STOP";
    case TOKEN_ERROR_VALUE: return "ERROR_VALUE";
    case TOKEN_TRUE: return "TRUE";
    case TOKEN_FALSE: return "FALSE";
    case TOKEN_NOTHING: return "NOTHING";
    case TOKEN_UNKNOWN: return "UNKNOWN";
    case TOKEN_EXCLUDING: return "EXCLUDING";
    case TOKEN_INTERSECTING: return "INTERSECTING";
    case TOKEN_AND: return "AND";
    case TOKEN_OR: return "OR";
    case TOKEN_NOT: return "NOT";
    case TOKEN_TRY: return "TRY";
    case TOKEN_IN: return "IN";
    case TOKEN_OP_EQ: return "OP_EQ";
    case TOKEN_OP_NE: return "OP_NE";
    case TOKEN_OP_GT: return "OP_GT";
    case TOKEN_OP_LT: return "OP_LT";
    case TOKEN_OP_GE: return "OP_GE";
    case TOKEN_OP_LE: return "OP_LE";
    case TOKEN_OP_NGT: return "OP_NGT";
    case TOKEN_OP_NLT: return "OP_NLT";
    case TOKEN_OP_NGE: return "OP_NGE";
    case TOKEN_OP_NLE: return "OP_NLE";
    case TOKEN_PLUS: return "PLUS";
    case TOKEN_PLUS_EQ: return "PLUS_EQ";
    case TOKEN_MINUS_EQ: return "MINUS_EQ";
    case TOKEN_STAR_EQ: return "STAR_EQ";
    case TOKEN_SLASH_EQ: return "SLASH_EQ";
    case TOKEN_MINUS: return "MINUS";
    case TOKEN_STAR: return "STAR";
    case TOKEN_SLASH: return "SLASH";
    case TOKEN_LPAREN: return "LPAREN";
    case TOKEN_RPAREN: return "RPAREN";
    case TOKEN_LBRACKET: return "LBRACKET";
    case TOKEN_RBRACKET: return "RBRACKET";
    case TOKEN_MODIFIER_PREFIX: return "MODIFIER_PREFIX";
    case TOKEN_MODIFIER_VALUE: return "MODIFIER_VALUE";
    case TOKEN_WINDOW_OPEN: return "WINDOW_OPEN";
    case TOKEN_DATABASE_OPEN: return "DATABASE_OPEN";
    case TOKEN_SQL_OPEN: return "SQL_OPEN";
    case TOKEN_SHAPE_OPEN: return "SHAPE_OPEN";
    case TOKEN_SQL_TEXT: return "SQL_TEXT";
    case TOKEN_LBRACE: return "LBRACE";
    case TOKEN_PATH_LBRACE: return "PATH_LBRACE";
    case TOKEN_RBRACE: return "RBRACE";
    case TOKEN_COMMA: return "COMMA";
    case TOKEN_DOT: return "DOT";
    case TOKEN_COLON: return "COLON";
    case TOKEN_NEWLINE: return "NEWLINE";
    case TOKEN_ERROR: return "ERROR";
    }
    return "UNKNOWN";
}
