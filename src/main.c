/* mkdtemp, for --build's scratch directory */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef GBASIC_REVISION
#define GBASIC_REVISION ""
#endif

#include "ast.h"
#include "builtins.h"
#include "eval.h"
#include "gbasic.h"
#include "repl.h"
#include "kernel.h"
#include "source_ext.h"
#include "docindex.h"
#include "lexer.h"
#include "deprecated.h"
#include "lineedit.h"
#include "platform.h"
#include "gb_aot.h"
#include "diagnostics.h"

#include <dirent.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#ifdef _WIN32
#include <process.h>   /* _spawnvp: --build runs the compiler */
#include <direct.h>    /* _mkdir: the plugin folders beside a built program */
#include <stdarg.h>    /* build_path */
#else
#include <sys/wait.h>
#endif

int parse_source(const char *source, AstStmtList *out_program);
void parse_set_source_path(const char *path);

static void print_help(const char *argv0) {
    printf("usage:\n");
    printf("  %s FILE [args...]\n", argv0);
    printf("  %s              (no arguments: the interactive prompt)\n", argv0);
    printf("  %s --repl\n", argv0);
    printf("  %s --tokens FILE\n", argv0);
    printf("  %s --ast FILE\n", argv0);
    printf("  %s --add-loads FILE\n", argv0);
    printf("  %s --add-uses FILE\n", argv0);
    printf("  %s --json-diagnostics FILE [args...]\n", argv0);
    printf("  %s --check FILE\n", argv0);
    printf("  %s --gsql DATABASE [--create]\n", argv0);
    printf("  %s --line-buffered FILE [args...]\n", argv0);
    printf("\n");
    printf("flags:\n");
    printf("  --help          show this help\n");
    printf("  --repl          the interactive prompt; also what no arguments does\n");
    printf("  --kernel        a live session for a notebook: JSON requests on stdin, replies on stdout\n");
    printf("  --version       show version\n");
    printf("  --tokens FILE   print lexer tokens\n");
    printf("  --ast FILE      parse and print AST\n");
    printf("  --add-loads FILE analyze unresolved calls/modifiers and print source with load statements\n");
    printf("  --capabilities   list what this interpreter can touch (name, labels), for capability scanners\n");
    printf("  --modules        list the parts a build can leave out, and whether this one has each\n");
    printf("  --doc NAME       what a builtin, module verb or library function takes and does, from this build\n");
    printf("  --explain CODE   what a diagnostic, error or warning code means\n");
    printf("  --rules          the rules card: the traps a model writing gBASIC meets first\n");
    printf("  --add-uses FILE  compatibility alias; emits use statements\n");
    printf("  --check FILE     parse FILE and every library it loads, and run every check\n");
    printf("                   made before a statement runs; RUN NOTHING. Each diagnostic\n");
    printf("                   is a JSON line on stdout (none: clean); exits 1 on an error\n");
    printf("  --gsql DATABASE  a SQL prompt on a G-SQL database (stdlib/gsql_shell.bas); --create\n");
    printf("                   makes it. Statements end with ';'; .help lists the rest\n");
    printf("  --json-diagnostics FILE [args...]  run FILE, emitting diagnostics as JSON\n");
    printf("                   lines to stderr. Runs the program, so it takes program\n");
    printf("                   arguments; the inspect-only modes above do not.\n");
    printf("  --ui=NAME        draw windows with this ui backend (qt, tui), as GBASIC_UI does\n");
    printf("  --line-buffered  flush stdout at every completed line instead of at buffer\n");
    printf("                   capacity; combines with any of the above\n");
    printf("  --full-trace     list every frame inside a library in a traceback\n");
    printf("  --profile        after the run, each function's calls and each line's runs,\n");
    printf("                   with the share of time in each, on stderr; --profile=FILE\n");
    printf("                   writes every row to FILE, as JSON if it ends .json\n");
    printf("                   (GBASIC_PROFILE_HZ=0: counts only)\n");
}

static void print_tokens(const char *source) {
    Lexer lexer;
    lexer_init(&lexer, source);

    for (;;) {
        Token token = lexer_next(&lexer);
        printf("%4d:%-3d  %-10s", token.line, token.column, token_type_name(token.type));
        if (token.length > 0 && token.type != TOKEN_NEWLINE && token.type != TOKEN_EOF) {
            printf("  %.*s", token.length, token.start);
        }
        printf("\n");

        if (token.type == TOKEN_EOF || token.type == TOKEN_ERROR) {
            break;
        }
    }
}

static char *read_file(const char *path, size_t *out_len) {
    FILE *file = fopen(path, "rb");
    if (!file) {
        perror(path);
        return NULL;
    }

    if (fseek(file, 0, SEEK_END) != 0) {
        perror(path);
        fclose(file);
        return NULL;
    }

    long size = ftell(file);
    if (size < 0) {
        perror(path);
        fclose(file);
        return NULL;
    }

    rewind(file);

    char *source = malloc((size_t)size + 1);
    if (!source) {
        fclose(file);
        return NULL;
    }

    size_t bytes_read = fread(source, 1, (size_t)size, file);
    if (ferror(file)) {
        perror(path);
        free(source);
        fclose(file);
        return NULL;
    }

    source[bytes_read] = '\0';
    fclose(file);
    if (out_len) {
        *out_len = bytes_read;
    }
    return source;
}

/* A file read AS GBASIC SOURCE: the same bytes, refused at the door when a
 * zero byte lies inside them, because past this point the length is gone and
 * that byte is indistinguishable from the end of the file (the lexer's end of
 * input is the terminator; see gb_source_bytes_ok). read_file itself stays a
 * plain byte reader -- `--licenses` reads a notices file through it, and a
 * notices file is not a program to report a syntax error about. */
static char *read_source(const char *path) {
    size_t len = 0;
    char *source = read_file(path, &len);
    if (source && !gb_source_bytes_ok(source, len, path)) {
        free(source);
        return NULL;
    }
    return source;
}

typedef struct {
    char **items;
    size_t count;
} StringList;

typedef struct {
    char *path;
    AstStmtList program;
} ParsedFile;

typedef struct {
    char *library;
    char *path;
} Provider;

typedef struct {
    ParsedFile *files;
    size_t file_count;
    Provider *providers;
    size_t provider_count;
    StringList local_functions;
    StringList local_assign_modifiers;
    StringList local_compare_modifiers;
    StringList existing_uses;
    StringList insert_uses;
    /* When set, a scan matches a library by its own NAME rather than by a
     * function it provides -- what a QUALIFIED call needs, since the call
     * already names the library and there is nothing to search for. Threaded
     * on the context because every scan function already carries it, where a
     * sixth parameter would have to be added to five of them. */
    int match_library_name;
    const char *root_path;
    AstStmtList root_program;
} AddUsesContext;

static char *copy_string_main(const char *text) {
    size_t length = strlen(text);
    char *copy = malloc(length + 1);
    if (!copy) {
        abort();
    }
    memcpy(copy, text, length + 1);
    return copy;
}

static int string_list_contains(StringList *list, const char *text) {
    for (size_t i = 0; i < list->count; i++) {
        if (strcmp(list->items[i], text) == 0) {
            return 1;
        }
    }
    return 0;
}

static void string_list_add(StringList *list, const char *text) {
    if (string_list_contains(list, text)) {
        return;
    }
    char **next = realloc(list->items, sizeof(char *) * (list->count + 1));
    if (!next) {
        abort();
    }
    list->items = next;
    list->items[list->count++] = copy_string_main(text);
}

static void string_list_free(StringList *list) {
    for (size_t i = 0; i < list->count; i++) {
        free(list->items[i]);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

/* Either separator read, '/' written -- see src/eval.c's dirname_copy for the
 * measurement. This is --add-loads' copy of it and had the same blind spot. */
/* The last separator of a path as the PLATFORM spells one. */
static const char *last_sep_main(const char *path) {
    const char *slash = strrchr(path, '/');
#ifdef _WIN32
    const char *back = strrchr(path, '\\');
    if (!slash || (back && back > slash)) {
        slash = back;
    }
#endif
    return slash;
}

static char *dirname_copy_main(const char *path) {
    const char *slash = last_sep_main(path);
    if (!slash) {
        return copy_string_main(".");
    }
    if (slash == path) {
        return copy_string_main("/");
    }
    size_t len = (size_t)(slash - path);
    char *dir = malloc(len + 1);
    if (!dir) {
        abort();
    }
    memcpy(dir, path, len);
    dir[len] = '\0';
    return dir;
}

static char *join_path_main(const char *dir, const char *name) {
    size_t dir_len = strlen(dir);
    size_t name_len = strlen(name);
    int needs_slash = dir_len > 0 && dir[dir_len - 1] != '/';
    char *path = malloc(dir_len + (size_t)needs_slash + name_len + 1);
    if (!path) {
        abort();
    }
    memcpy(path, dir, dir_len);
    if (needs_slash) {
        path[dir_len] = '/';
    }
    memcpy(path + dir_len + (size_t)needs_slash, name, name_len + 1);
    return path;
}


static const char *basename_main(const char *path) {
    const char *slash = last_sep_main(path);
    return slash ? slash + 1 : path;
}

static ParsedFile *parsed_file_get(AddUsesContext *ctx, const char *path) {
    for (size_t i = 0; i < ctx->file_count; i++) {
        if (strcmp(ctx->files[i].path, path) == 0) {
            return &ctx->files[i];
        }
    }

    char *source = read_source(path);
    if (!source) {
        return NULL;
    }
    AstStmtList program = ast_stmt_list_empty();
    parse_set_source_path(path);
    if (parse_source(source, &program) != 0) {
        free(source);
        return NULL;
    }
    free(source);

    ParsedFile *next = realloc(ctx->files, sizeof(ParsedFile) * (ctx->file_count + 1));
    if (!next) {
        abort();
    }
    ctx->files = next;
    ctx->files[ctx->file_count].path = copy_string_main(path);
    ctx->files[ctx->file_count].program = program;
    ctx->file_count++;
    return &ctx->files[ctx->file_count - 1];
}

static int builtin_function(const char *name) {
    return gbasic_builtin_function(name);
}

static int modifier_phrase_matches_main(const char *phrase, const char *name);

static int builtin_modifier(const char *name, const char *context) {
    if (strcmp(context, "compare") == 0) {
        return strcmp(name, "caseless") == 0;
    }
    if (strcmp(context, "assign") == 0) {
        return strcmp(name, "USD") == 0 || strcmp(name, "date") == 0 ||
            strcmp(name, "time") == 0 || strcmp(name, "file") == 0 ||
            strcmp(name, "dir") == 0 ||
            modifier_phrase_matches_main(name, "trimmed") ||
            modifier_phrase_matches_main(name, "lowered") ||
            modifier_phrase_matches_main(name, "uppered") ||
            modifier_phrase_matches_main(name, "split") ||
            modifier_phrase_matches_main(name, "join") ||
            modifier_phrase_matches_main(name, "length") ||
            modifier_phrase_matches_main(name, "number") ||
            modifier_phrase_matches_main(name, "string");
    }
    return 0;
}

static int modifier_phrase_matches_main(const char *phrase, const char *name) {
    size_t name_len = strlen(name);
    while (*phrase == ' ' || *phrase == '\t') {
        phrase++;
    }
    if (strncmp(phrase, name, name_len) != 0) {
        return 0;
    }
    return phrase[name_len] == '\0' || phrase[name_len] == ' ' || phrase[name_len] == '\t';
}

static void provider_add(AddUsesContext *ctx, const char *library, const char *path) {
    Provider *next = realloc(ctx->providers, sizeof(Provider) * (ctx->provider_count + 1));
    if (!next) {
        abort();
    }
    ctx->providers = next;
    ctx->providers[ctx->provider_count].library = copy_string_main(library);
    ctx->providers[ctx->provider_count].path = copy_string_main(path);
    ctx->provider_count++;
}

static int library_provides_function(AstStmt *library, const char *name) {
    for (size_t i = 0; i < library->as.library.body.count; i++) {
        AstStmt *stmt = library->as.library.body.items[i];
        if (stmt->kind == AST_STMT_FUNCTION && stmt->as.function.name &&
            strcmp(stmt->as.function.name, name) == 0) {
            return 1;
        }
    }
    return 0;
}

static int library_provides_modifier(AstStmt *library, const char *name, const char *context) {
    for (size_t i = 0; i < library->as.library.body.count; i++) {
        AstStmt *stmt = library->as.library.body.items[i];
        if (stmt->kind == AST_STMT_MODIFIER &&
            stmt->as.modifier.exported &&
            strcmp(stmt->as.modifier.context, context) == 0 &&
            modifier_phrase_matches_main(name, stmt->as.modifier.name)) {
            return 1;
        }
    }
    return 0;
}

/* `NAME` plus any source extension (include/source_ext.h). */
static int provider_file_matches_library(const char *path, const char *library_name) {
    const char *base = basename_main(path);
    size_t name_len = strlen(library_name);
    if (strncmp(base, library_name, name_len) != 0) {
        return 0;
    }
    for (size_t i = 0; gb_source_exts[i]; i++) {
        if (strcmp(base + name_len, gb_source_exts[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static void scan_program_for_provider(AddUsesContext *ctx,
                                      AstStmtList program,
                                      const char *path,
                                      const char *name,
                                      const char *context,
                                      int is_modifier,
                                      int require_provider_filename) {
    for (size_t i = 0; i < program.count; i++) {
        AstStmt *stmt = program.items[i];
        if (stmt->kind != AST_STMT_LIBRARY) {
            continue;
        }
        if (require_provider_filename && !provider_file_matches_library(path, stmt->as.library.name)) {
            continue;
        }
        int provides = ctx->match_library_name
            ? (stmt->as.library.name && strcmp(stmt->as.library.name, name) == 0)
            : (is_modifier
               ? library_provides_modifier(stmt, name, context)
               : library_provides_function(stmt, name));
        if (provides) {
            provider_add(ctx, stmt->as.library.name, path);
        }
    }
}

static void scan_file_for_provider(AddUsesContext *ctx,
                                   const char *path,
                                   const char *name,
                                   const char *context,
                                   int is_modifier,
                                   int require_provider_filename) {
    if (!gb_source_ext_of(path) || strcmp(path, ctx->root_path) == 0) {
        return;
    }
    ParsedFile *file = parsed_file_get(ctx, path);
    if (file) {
        scan_program_for_provider(ctx, file->program, path, name, context, is_modifier, require_provider_filename);
    }
}

static void scan_dir_for_provider(AddUsesContext *ctx,
                                  const char *dir_path,
                                  const char *name,
                                  const char *context,
                                  int is_modifier,
                                  int require_provider_filename) {
    GbDir *dir = gb_opendir(dir_path);
    if (!dir) {
        return;
    }
    const char *entry = NULL;
    while ((entry = gb_readdir(dir)) != NULL) {
        if (strcmp(entry, ".") == 0 || strcmp(entry, "..") == 0) {
            continue;
        }
        char *path = join_path_main(dir_path, entry);
        struct stat st;
        if (stat(path, &st) == 0) {
            if (S_ISREG(st.st_mode)) {
                scan_file_for_provider(ctx, path, name, context, is_modifier, require_provider_filename);
            } else if (S_ISDIR(st.st_mode)) {
                scan_dir_for_provider(ctx, path, name, context, is_modifier, require_provider_filename);
            }
        }
        free(path);
    }
    gb_closedir(dir);
}

static void scan_gbasic_path_for_provider(AddUsesContext *ctx,
                                          const char *name,
                                          const char *context,
                                          int is_modifier,
                                          int require_provider_filename) {
    const char *gbasic_path = getenv("GBASIC_PATH");
    const char *start = gbasic_path;
    while (start && *start) {
        const char *end = strchr(start, GB_PATH_LIST_SEP);
        size_t len = end ? (size_t)(end - start) : strlen(start);
        if (len > 0) {
            char *dir = malloc(len + 1);
            if (!dir) {
                abort();
            }
            memcpy(dir, start, len);
            dir[len] = '\0';
            scan_dir_for_provider(ctx, dir, name, context, is_modifier, require_provider_filename);
            free(dir);
        }
        if (!end) {
            break;
        }
        start = end + 1;
    }

    /* The stdlib this binary shipped with, so --add-loads works in a relocated
     * tree exactly as the loader does. Same order as the loader's, and for the
     * same reason: a tool that suggests a `load` the interpreter would then fail
     * to resolve is worse than one that suggests nothing. */
    {
        const char *relative = gb_exe_relative_stdlib();
        if (relative) {
            scan_dir_for_provider(ctx, relative, name, context, is_modifier, require_provider_filename);
        }
    }

#ifdef GBASIC_DEFAULT_STDLIB
    /* Fallback so --add-loads suggests stdlib providers without GBASIC_PATH set. */
    if (GBASIC_DEFAULT_STDLIB[0] != '\0') {
        scan_dir_for_provider(ctx, GBASIC_DEFAULT_STDLIB, name, context, is_modifier, require_provider_filename);
    }
#endif
}

static void scan_library_dirs_for_provider(AddUsesContext *ctx,
                                           const char *base_dir,
                                           const char *name,
                                           const char *context,
                                           int is_modifier,
                                           int require_provider_filename) {
    char *libs_dir = join_path_main(base_dir, "libs");
    scan_dir_for_provider(ctx, libs_dir, name, context, is_modifier, require_provider_filename);
    free(libs_dir);
    scan_gbasic_path_for_provider(ctx, name, context, is_modifier, require_provider_filename);
}

static const char *resolve_provider(AddUsesContext *ctx,
                                    const char *name,
                                    const char *context,
                                    int is_modifier) {
    ctx->provider_count = 0;
    scan_program_for_provider(ctx, ctx->root_program, ctx->root_path, name, context, is_modifier, 0);

    char *base_dir = dirname_copy_main(ctx->root_path);
    if (ctx->provider_count == 0) {
        scan_library_dirs_for_provider(ctx, base_dir, name, context, is_modifier, 1);
    }
    if (ctx->provider_count == 0) {
        scan_dir_for_provider(ctx, base_dir, name, context, is_modifier, 1);
    }
    if (ctx->provider_count == 0) {
        scan_library_dirs_for_provider(ctx, base_dir, name, context, is_modifier, 0);
    }
    if (ctx->provider_count == 0) {
        scan_dir_for_provider(ctx, base_dir, name, context, is_modifier, 0);
    }
    free(base_dir);

    if (ctx->provider_count == 0) {
        fprintf(stderr, "warning: unresolved %s: %s\n", is_modifier ? "modifier" : "function", name);
        return NULL;
    }

    for (size_t i = 1; i < ctx->provider_count; i++) {
        fprintf(stderr,
                "warning: additional provider for %s '%s' ignored: library %s in %s\n",
                is_modifier ? "modifier" : "function",
                name,
                ctx->providers[i].library,
                ctx->providers[i].path);
    }
    return ctx->providers[0].library;
}

static void clear_providers(AddUsesContext *ctx) {
    for (size_t i = 0; i < ctx->provider_count; i++) {
        free(ctx->providers[i].library);
        free(ctx->providers[i].path);
    }
    free(ctx->providers);
    ctx->providers = NULL;
    ctx->provider_count = 0;
}

static void maybe_add_use(AddUsesContext *ctx, const char *library) {
    if (!library ||
        string_list_contains(&ctx->existing_uses, library) ||
        string_list_contains(&ctx->insert_uses, library)) {
        return;
    }
    string_list_add(&ctx->insert_uses, library);
}

/* Is there a `library <name>` block on the search path? Uses the same scan as
 * the unqualified case so both answers come from one walk of one set of
 * directories -- a second search would be a second thing that can disagree
 * about where a library lives. */
static int library_block_exists(AddUsesContext *ctx, const char *name) {
    ctx->provider_count = 0;
    ctx->match_library_name = 1;
    scan_program_for_provider(ctx, ctx->root_program, ctx->root_path, name, NULL, 0, 0);
    char *base_dir = dirname_copy_main(ctx->root_path);
    if (ctx->provider_count == 0) {
        scan_library_dirs_for_provider(ctx, base_dir, name, NULL, 0, 0);
    }
    if (ctx->provider_count == 0) {
        scan_dir_for_provider(ctx, base_dir, name, NULL, 0, 0);
    }
    free(base_dir);
    ctx->match_library_name = 0;
    int found = ctx->provider_count > 0;
    clear_providers(ctx);
    return found;
}

/* A library named by a qualified call. Added when it is a native module that
 * a `load` must name, or when a `library <name>` block can be found on the
 * search path -- and NOT otherwise, because an unknown qualifier is more
 * likely a typo or a record field than a library nobody installed, and a
 * confident `load wibble` on the first line is worse than silence. */
static void maybe_add_qualified(AddUsesContext *ctx, const char *library) {
    if (!library ||
        string_list_contains(&ctx->existing_uses, library) ||
        string_list_contains(&ctx->insert_uses, library)) {
        return;
    }
    if (eval_module_needs_load(library)) {
        string_list_add(&ctx->insert_uses, library);
        return;
    }
    if (eval_is_native_module(library)) {
        /* A native qualifier that answers without a `load` -- `money.rate`,
         * `process.run`, `timer.every`. Nothing to add and nothing wrong. */
        return;
    }
    if (library_block_exists(ctx, library)) {
        string_list_add(&ctx->insert_uses, library);
        return;
    }
    fprintf(stderr, "warning: unresolved library: %s\n", library);
}

static int local_modifier_contains(StringList *list, const char *name) {
    for (size_t i = 0; i < list->count; i++) {
        if (modifier_phrase_matches_main(name, list->items[i])) {
            return 1;
        }
    }
    return 0;
}

static void analyze_expr(AddUsesContext *ctx, AstExpr *expr);

static void analyze_modifier(AddUsesContext *ctx, AstModifierUse modifier, const char *context) {
    if (!modifier.name || modifier.library ||
        builtin_modifier(modifier.name, context) ||
        local_modifier_contains(strcmp(context, "assign") == 0
                                ? &ctx->local_assign_modifiers
                                : &ctx->local_compare_modifiers,
                                modifier.name)) {
        return;
    }
    const char *library = resolve_provider(ctx, modifier.name, context, 1);
    maybe_add_use(ctx, library);
    clear_providers(ctx);
}

static void analyze_expr(AddUsesContext *ctx, AstExpr *expr) {
    if (!expr) {
        return;
    }
    switch (expr->kind) {
    case AST_EXPR_ARRAY:
        for (size_t i = 0; i < expr->as.array.count; i++) analyze_expr(ctx, expr->as.array.items[i]);
        break;
    case AST_EXPR_RECORD:
        for (size_t i = 0; i < expr->as.record.count; i++) {
            analyze_expr(ctx, expr->as.record.items[i].value);
            analyze_expr(ctx, expr->as.record.items[i].reset_expr);
        }
        break;
    case AST_EXPR_INDEX:
        analyze_expr(ctx, expr->as.index.array);
        analyze_expr(ctx, expr->as.index.index);
        break;
    case AST_EXPR_FIELD:
        analyze_expr(ctx, expr->as.field.object);
        break;
    case AST_EXPR_CALL:
        for (size_t i = 0; i < expr->as.call.args.count; i++) analyze_expr(ctx, expr->as.call.args.items[i]);
        if (expr->as.call.receiver) {
            /* A method call on an expression receiver — the name is a method, not a
             * bare library function, so it never triggers a `load` suggestion. */
            analyze_expr(ctx, expr->as.call.receiver);
            break;
        }
        if (expr->as.call.library) {
            /* A QUALIFIED call names its library outright, so there is nothing
             * to search for -- and since the scope rules made a cross-library
             * call qualified BY REQUIREMENT, this is now the ordinary shape
             * rather than an alternative to the unqualified one below. Without
             * this branch `--add-loads` had nothing left to find: a file of
             * `stats.mean` and `sqlite.open` came back unchanged, which reads
             * exactly like "you already have every load you need". */
            maybe_add_qualified(ctx, expr->as.call.library);
        } else if (!builtin_function(expr->as.call.name) &&
            !string_list_contains(&ctx->local_functions, expr->as.call.name)) {
            const char *library = resolve_provider(ctx, expr->as.call.name, NULL, 0);
            maybe_add_use(ctx, library);
            clear_providers(ctx);
        }
        break;
    case AST_EXPR_BINARY:
        analyze_expr(ctx, expr->as.binary.left);
        analyze_expr(ctx, expr->as.binary.right);
        analyze_modifier(ctx, expr->as.binary.modifier, "compare");
        break;
    case AST_EXPR_UNARY:
        analyze_expr(ctx, expr->as.unary.expr);
        break;
    case AST_EXPR_CONDITIONAL:
        analyze_expr(ctx, expr->as.conditional.condition);
        analyze_expr(ctx, expr->as.conditional.then_value);
        analyze_expr(ctx, expr->as.conditional.else_value);
        break;
    case AST_EXPR_HELD:
    case AST_EXPR_COLUMN:
        break;
    case AST_EXPR_PROJECT:
        analyze_expr(ctx, expr->as.project.object);
        break;
    case AST_EXPR_MODIFIER_APPLY:
        analyze_expr(ctx, expr->as.modifier_apply.value);
        analyze_modifier(ctx, expr->as.modifier_apply.modifier, "assign");
        break;
    case AST_EXPR_NEW:
        analyze_expr(ctx, expr->as.derive.proto);
        analyze_expr(ctx, expr->as.derive.with);
        break;
    case AST_EXPR_SPAWN:
        /* The entry is always a local function; only its arguments can reference
         * library-provided helpers, so analyze those (not the entry name). */
        for (size_t i = 0; i < expr->as.call.args.count; i++) {
            analyze_expr(ctx, expr->as.call.args.items[i]);
        }
        break;
    case AST_EXPR_NUMBER:
    case AST_EXPR_STRING:
    case AST_EXPR_IDENT:
    case AST_EXPR_BOOL:
    case AST_EXPR_NULL:
    case AST_EXPR_UNKNOWN:
    case AST_EXPR_DURATION:
        break;
    }
}

static void analyze_stmt_list(AddUsesContext *ctx, AstStmtList list);
static void analyze_server_items(AddUsesContext *ctx, AstServerItemList items);
static void analyze_window_items(AddUsesContext *ctx, AstWindowItemList items);

static void analyze_stmt(AddUsesContext *ctx, AstStmt *stmt) {
    switch (stmt->kind) {
    case AST_STMT_ASSIGN:
        analyze_expr(ctx, stmt->as.assign.target);
        analyze_expr(ctx, stmt->as.assign.value);
        analyze_modifier(ctx, stmt->as.assign.modifier, "assign");
        break;
    case AST_STMT_PRINT:
        analyze_expr(ctx, stmt->as.print.expr);
        break;
    case AST_STMT_WAIT:
        analyze_expr(ctx, stmt->as.wait.condition);
        if (stmt->as.wait.limit) {
            analyze_expr(ctx, stmt->as.wait.limit);
        }
        break;
    case AST_STMT_EXPR:
        analyze_expr(ctx, stmt->as.expr_stmt);
        break;
    case AST_STMT_WITH_LOCK:
        analyze_expr(ctx, stmt->as.with_lock.file);
        analyze_stmt_list(ctx, stmt->as.with_lock.body);
        break;
    case AST_STMT_WITH_PRINCIPAL:
        analyze_expr(ctx, stmt->as.with_principal.value);
        analyze_stmt_list(ctx, stmt->as.with_principal.body);
        break;
    case AST_STMT_FOR_EACH:
        analyze_expr(ctx, stmt->as.for_each.iterable);
        analyze_stmt_list(ctx, stmt->as.for_each.body);
        break;
    /* THESE THREE HAD NO CASE, so a call in one was never seen (2026-11-15,
       found by -Wswitch): every statement kind is named here, with no
       `default:`, so the compiler says when a new one arrives unwalked */
    case AST_STMT_FOR_RANGE:
        analyze_expr(ctx, stmt->as.for_range.start);
        analyze_expr(ctx, stmt->as.for_range.limit);
        analyze_expr(ctx, stmt->as.for_range.step);
        analyze_stmt_list(ctx, stmt->as.for_range.body);
        break;
    case AST_STMT_DO_LOOP:
        analyze_stmt_list(ctx, stmt->as.do_loop.body);
        analyze_expr(ctx, stmt->as.do_loop.condition);
        break;
    case AST_STMT_UNWATCH:
        analyze_expr(ctx, stmt->as.unwatch_expr);
        break;
    case AST_STMT_RETURN:
        analyze_expr(ctx, stmt->as.return_expr);
        break;
    case AST_STMT_WATCH:
        analyze_stmt_list(ctx, stmt->as.watch.body);
        break;
    case AST_STMT_WITHOUT_WATCHERS:
        analyze_stmt_list(ctx, stmt->as.without_watchers);
        break;
    case AST_STMT_SERVER:
        /* PLAT-WEB-5: handler and hook bodies are ordinary statements and may
         * call into libraries; the block itself implies `load web`. */
        analyze_server_items(ctx, stmt->as.server.items);
        break;
    case AST_STMT_WINDOW:
        /* A window's HANDLER bodies are ordinary statements and may call into
         * libraries, exactly as a server block's do -- so `--add-loads` has to
         * walk them or it would miss an import a window needs. */
        analyze_window_items(ctx, stmt->as.window.items);
        break;
    case AST_STMT_SHAPE:
        /* a default, a reset and a method body may each call into a library */
        for (size_t i = 0; i < stmt->as.shape.fields.count; i++) {
            analyze_expr(ctx, stmt->as.shape.fields.items[i].value);
            analyze_expr(ctx, stmt->as.shape.fields.items[i].reset_expr);
        }
        for (size_t i = 0; i < stmt->as.shape.method_count; i++) {
            analyze_stmt(ctx, stmt->as.shape.methods[i]);
        }
        break;
    case AST_STMT_DATABASE:
    case AST_STMT_SQL:
        /* G-SQL's declarations are the `gsql` module's, and the load-time
         * check refuses a file holding one without `load gsql` -- so the tool
         * that suggests loads must suggest this one. */
        maybe_add_qualified(ctx, "gsql");
        break;
    case AST_STMT_ERROR:
        analyze_expr(ctx, stmt->as.error_message);
        break;
    case AST_STMT_IF:
        analyze_expr(ctx, stmt->as.if_stmt.condition);
        analyze_stmt_list(ctx, stmt->as.if_stmt.body);
        analyze_stmt_list(ctx, stmt->as.if_stmt.else_body);
        break;
    case AST_STMT_WHILE:
        analyze_expr(ctx, stmt->as.while_stmt.condition);
        analyze_stmt_list(ctx, stmt->as.while_stmt.body);
        break;
    case AST_STMT_CONSIDER:
        analyze_expr(ctx, stmt->as.consider.subject);
        for (size_t i = 0; i < stmt->as.consider.branches.count; i++) {
            analyze_expr(ctx, stmt->as.consider.branches.items[i].match);
            analyze_stmt_list(ctx, stmt->as.consider.branches.items[i].body);
        }
        analyze_stmt_list(ctx, stmt->as.consider.else_body);
        break;
    case AST_STMT_FUNCTION:
        analyze_stmt_list(ctx, stmt->as.function.body);
        break;
    case AST_STMT_USE:
    case AST_STMT_MODIFIER:
    case AST_STMT_PROGRAM:
    case AST_STMT_LIBRARY:
    case AST_STMT_LABEL:
    case AST_STMT_GOTO:
    case AST_STMT_GOSUB:
    case AST_STMT_BREAK:
    case AST_STMT_CONTINUE:
    case AST_STMT_ON_ERROR_GOTO:
    case AST_STMT_ON_ERROR_GOTO_NEXT:
    case AST_STMT_ON_ERROR_STOP:
    case AST_STMT_ON_WARNING:   /* a mode, nothing to walk */
        break;
    case AST_STMT_WARNING:      /* the parser builds none (warnings are the builtin); walked anyway */
        analyze_expr(ctx, stmt->as.error_message);
        break;
    }
}

static void analyze_window_items(AddUsesContext *ctx, AstWindowItemList items) {
    for (size_t i = 0; i < items.count; i++) {
        AstWindowItem *item = items.items[i];
        /* An option VALUE is an ordinary expression and may call a library
         * function, so it is walked the same way a record literal's is. */
        for (size_t j = 0; j < item->options.count; j++) {
            analyze_expr(ctx, item->options.items[j].value);
        }
        analyze_window_items(ctx, item->entries);
        analyze_stmt_list(ctx, item->body);
    }
}

static void analyze_server_items(AddUsesContext *ctx, AstServerItemList items) {
    for (size_t i = 0; i < items.count; i++) {
        AstServerItem *item = items.items[i];
        analyze_stmt_list(ctx, item->body);
        analyze_server_items(ctx, item->entries);
    }
}

static void analyze_stmt_list(AddUsesContext *ctx, AstStmtList list) {
    for (size_t i = 0; i < list.count; i++) {
        analyze_stmt(ctx, list.items[i]);
    }
}

static void collect_defs(AddUsesContext *ctx, AstStmtList list) {
    for (size_t i = 0; i < list.count; i++) {
        AstStmt *stmt = list.items[i];
        if (stmt->kind == AST_STMT_FUNCTION && stmt->as.function.name) {
            string_list_add(&ctx->local_functions, stmt->as.function.name);
        } else if (stmt->kind == AST_STMT_MODIFIER) {
            if (strcmp(stmt->as.modifier.context, "assign") == 0) {
                string_list_add(&ctx->local_assign_modifiers, stmt->as.modifier.name);
            } else if (strcmp(stmt->as.modifier.context, "compare") == 0) {
                string_list_add(&ctx->local_compare_modifiers, stmt->as.modifier.name);
            }
        } else if (stmt->kind == AST_STMT_USE) {
            string_list_add(&ctx->existing_uses, stmt->as.use_stmt.name);
            /* An alias is the name THIS FILE calls the library by, so it is
             * what a qualified call is written with. Recorded too, or a file
             * carrying `load stats as st` and calling `st.mean` would be told
             * to `load st`. */
            if (stmt->as.use_stmt.alias) {
                string_list_add(&ctx->existing_uses, stmt->as.use_stmt.alias);
            }
        }
    }
}

static AstStmt *find_program_block(AstStmtList program) {
    for (size_t i = 0; i < program.count; i++) {
        if (program.items[i]->kind == AST_STMT_PROGRAM) {
            return program.items[i];
        }
    }
    return NULL;
}

static size_t offset_after_line(const char *source, int line) {
    int current = 1;
    for (size_t i = 0; source[i]; i++) {
        if (current == line && source[i] == '\n') {
            return i + 1;
        }
        if (source[i] == '\n') {
            current++;
        }
    }
    return strlen(source);
}

static void output_with_loads(const char *source,
                              size_t offset,
                              const char *indent,
                              const char *keyword,
                              StringList *uses) {
    fwrite(source, 1, offset, stdout);
    for (size_t i = 0; i < uses->count; i++) {
        printf("%s%s %s\n", indent, keyword, uses->items[i]);
    }
    if (uses->count > 0) {
        printf("\n");
    }
    fputs(source + offset, stdout);
}

static int add_loads_mode(const char *path,
                          const char *source,
                          AstStmtList program,
                          const char *keyword) {
    AddUsesContext ctx = {0};
    ctx.root_path = path;
    ctx.root_program = program;

    AstStmt *program_block = find_program_block(program);
    AstStmtList body = program_block ? program_block->as.program.body : program;
    collect_defs(&ctx, body);
    analyze_stmt_list(&ctx, body);

    size_t offset = program_block ? offset_after_line(source, program_block->line) : 0;
    output_with_loads(source, offset, program_block ? "    " : "", keyword, &ctx.insert_uses);

    string_list_free(&ctx.local_functions);
    string_list_free(&ctx.local_assign_modifiers);
    string_list_free(&ctx.local_compare_modifiers);
    string_list_free(&ctx.existing_uses);
    string_list_free(&ctx.insert_uses);
    clear_providers(&ctx);
    for (size_t i = 0; i < ctx.file_count; i++) {
        free(ctx.files[i].path);
        ast_free_program(ctx.files[i].program);
    }
    free(ctx.files);
    return 0;
}

/* Run as a spawned actor: gbasic --actor ENTRY PROGRAM
 *   --actor-inbox FD --actor-self FD --actor-control FD
 * (set up by the parent's spawn, docs/multiprocessing_design.md §3). */
static int run_actor_mode(int argc, char **argv) {
    const char *entry = argv[2];
    const char *prog_path = argv[3];
    int inbox_fd = -1;
    int self_fd = -1;
    int control_fd = -1;

    for (int i = 4; i + 1 < argc; i += 2) {
#ifdef _WIN32
        /* Windows: the inbox is a PATH the child listens at, and the control
         * pipe an inherited HANDLE (gb_actor_launch); there is no self fd,
         * since self() is a handle to that same path. */
        if (strcmp(argv[i], "--actor-inbox") == 0) {
            eval_set_actor_inbox_path(argv[i + 1]);
            inbox_fd = 0;
            self_fd = 0;
        } else if (strcmp(argv[i], "--actor-control") == 0) {
            control_fd = gb_fd_from_inherited(argv[i + 1]);
        }
#else
        if (strcmp(argv[i], "--actor-inbox") == 0) {
            inbox_fd = atoi(argv[i + 1]);
        } else if (strcmp(argv[i], "--actor-self") == 0) {
            self_fd = atoi(argv[i + 1]);
        } else if (strcmp(argv[i], "--actor-control") == 0) {
            control_fd = atoi(argv[i + 1]);
        }
#endif
    }
    if (inbox_fd < 0 || self_fd < 0 || control_fd < 0) {
        fprintf(stderr, "actor: missing mailbox descriptors\n");
        return 2;
    }

    char *source = read_source(prog_path);
    if (!source) {
        return 1;
    }
    AstStmtList program = ast_stmt_list_empty();
    parse_set_source_path(prog_path);
    if (parse_source(source, &program) != 0) {
        free(source);
        return 1;
    }
    free(source);

    eval_set_source_path(prog_path);
    int status = eval_run_actor(program, entry, inbox_fd, self_fd, control_fd);
    ast_free_program(program);
    return status;
}

/* Print every collected diagnostic to stderr. In the default (legacy) format the
 * shared gb_diag_format guarantees these bytes match what the no-sink fallback
 * would have emitted immediately; with `as_json` set (--json-diagnostics) each is
 * emitted as one JSON line instead. */
static void drain_diagnostics_to(gb_diagnostics *diags, int as_json, FILE *out) {
    for (size_t i = 0; i < gb_diagnostics_count(diags); i++) {
        const gb_diag *d = gb_diagnostics_at(diags, i);
        if (as_json) {
            gb_diag_write_json(out, d);
        } else {
            gb_diag_format(out, d);
        }
    }
}

static void drain_diagnostics(gb_diagnostics *diags, int as_json) {
    drain_diagnostics_to(diags, as_json, stderr);
}

/* PLAT-STREAM: pull a standalone, mode-independent flag out of argv so the mode
 * dispatch below keeps seeing exactly the argument shapes it always has.
 *
 * Scanning stops at the FIRST argument that does not begin with '-' -- that is
 * the FILE, and in run mode everything after it belongs to the program, not to
 * the interpreter. `gbasic prog.bas --line-buffered` therefore passes the flag
 * through to the program untouched, as any other program argument would be.
 *
 * argc/argv are rewritten in place with the flag removed. */
static int extract_flag(int *argc, char **argv, const char *flag) {
    int found = 0;
    int write_index = 1;
    for (int i = 1; i < *argc; i++) {
        if (argv[i][0] != '-') {
            while (i < *argc) {
                argv[write_index++] = argv[i++];
            }
            break;
        }
        if (strcmp(argv[i], flag) == 0) {
            found = 1;
            continue;
        }
        argv[write_index++] = argv[i];
    }
    argv[write_index] = NULL;
    *argc = write_index;
    return found;
}

/* `gbasic --build FILE [-o OUT]` (include/gb_aot.h, docs/aot_design.md): an
 * executable of FILE. Parsed, and every library loaded, by --check's pass, so
 * nothing runs; each function's body and the program's are compiled into one
 * object; a C file carries the text of every file read, the parses' hashes and
 * each body's refs, and the system's compiler links the two with this
 * gbasic's runtime (libgbasic.a). */
static void build_c_string(FILE *out, const char *s) {
    fputc('"', out);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '"' || *p == '\\') {
            fprintf(out, "\\%c", *p);
        } else if (*p < 32 || *p >= 127) {
            fprintf(out, "\\%03o", *p);
        } else {
            fputc(*p, out);
        }
    }
    fputc('"', out);
}

static int build_file_bytes(FILE *out, size_t index, const char *path) {
    FILE *in = fopen(path, "rb");
    if (!in) {
        perror(path);
        return 0;
    }
    size_t cap = 1 << 16, n = 0;
    char *text = malloc(cap);
    if (!text) {
        abort();
    }
    for (size_t got; (got = fread(text + n, 1, cap - n, in)) > 0;) {
        n += got;
        if (n == cap) {
            cap *= 2;
            text = realloc(text, cap);
            if (!text) {
                abort();
            }
        }
    }
    fclose(in);
    fprintf(out, "static const unsigned char gb_aot_file_%zu[] = {", index);
    for (size_t i = 0; i < n; i++) {
        fprintf(out, "%s%u,", i % 24 ? "" : "\n    ", (unsigned char)text[i]);
    }
    fprintf(out, "\n    0 };\n");
    free(text);
    return 1;
}

/* the system's C compiler, which links: $CC, else cc */
static const char *build_cc(void) {
    const char *cc = getenv("CC");
    if (cc && *cc) {
        return cc;
    }
#ifdef _WIN32
    /* the build tools' clang (docs/aot_windows_design.md §8), which finds its
       own headers and the mingw-w64 runtime beside itself */
    static char tools_cc[4200];
    char tools[4096];
    if (gb_build_tools_dir(tools, sizeof tools) &&
        snprintf(tools_cc, sizeof tools_cc, "%s/bin/clang.exe", tools) < (int)sizeof tools_cc &&
        access(tools_cc, R_OK) == 0) {
        return tools_cc;
    }
#endif
    return "cc";
}

#ifdef _WIN32
/* A LINK LIBRARY NAMED BY ITS PATH ON THE MACHINE GBASIC WAS BUILT ON
 * (libcurl's, `-l` cannot name a file): where that path is not here, the
 * build tools' lib\ holds the same file by its name */
static const char *build_ldlib_here(const char *word) {
    static char here[64][4200];
    static size_t used;
    size_t n = strlen(word);
    int path = n > 2 && (word[0] == '/' || word[1] == ':');
    if (!path || n < 3 || strcmp(word + n - 2, ".a") != 0 || access(word, R_OK) == 0 || used == 64) {
        return word;
    }
    char tools[4096];
    const char *base = last_sep_main(word);
    if (!gb_build_tools_dir(tools, sizeof tools) || !base ||
        snprintf(here[used], sizeof here[used], "%s/lib%s", tools, base) >= (int)sizeof here[used] ||
        access(here[used], R_OK) != 0) {
        return word;
    }
    return here[used++];
}
#endif

/* A PACKAGED gbasic names the package that brings what --build needs (the
 * compiler, LLVM, each library's development files: tools/build-linux-package.sh
 * sets BUILD_HINT), after any failure that one would cure */
static void build_hint(const char *path) {
#ifdef GBASIC_BUILD_HINT
    fprintf(stderr, "%s: --build needs %s\n", path, GBASIC_BUILD_HINT);
#else
    (void)path;
#endif
}

#ifdef _WIN32
/* An argument as Windows' C runtime reads it back from a command line: as it
 * is when it holds no space, tab or quote; else in quotes, a quote escaped and
 * the backslashes before a quote (or the closing one) doubled */
static const char *build_quote_arg(const char *arg) {
    if (*arg && !strpbrk(arg, " \t\"")) {
        return arg;
    }
    size_t n = strlen(arg);
    char *out = malloc(2 * n + 3);
    if (!out) {
        abort();
    }
    size_t o = 0;
    out[o++] = '"';
    for (size_t i = 0;; i++) {
        size_t slashes = 0;
        while (arg[i] == '\\') {
            slashes++;
            i++;
        }
        if (arg[i] == '\0') {
            for (size_t k = 0; k < 2 * slashes; k++) {
                out[o++] = '\\';
            }
            break;
        }
        if (arg[i] == '"') {
            for (size_t k = 0; k < 2 * slashes + 1; k++) {
                out[o++] = '\\';
            }
        } else {
            for (size_t k = 0; k < slashes; k++) {
                out[o++] = '\\';
            }
        }
        out[o++] = arg[i];
    }
    out[o++] = '"';
    out[o] = '\0';
    return out;
}
#endif

/* the compiler run with these arguments, then GBASIC_AOT_LDLIBS's words when
 * `link`; no shell, so a path is passed as it is */
static int build_run(const char *const *args, int link, int noqt) {
    const char *argv[256];
    size_t n = 0;
    argv[n++] = build_cc();
    for (size_t i = 0; args[i] && n < 200; i++) {
        argv[n++] = args[i];
    }
    static char ldlibs_full[] = GBASIC_AOT_LDLIBS;
    static char ldlibs_noqt[] = GBASIC_AOT_LDLIBS_NOQT;
    char *ldlibs = noqt ? ldlibs_noqt : ldlibs_full;
    if (link) {
        for (char *w = strtok(ldlibs, " \t"); w && n < 255; w = strtok(NULL, " \t")) {
#ifdef _WIN32
            argv[n++] = build_ldlib_here(w);
#else
            argv[n++] = w;
#endif
        }
    }
    argv[n] = NULL;
    fflush(NULL);
#ifdef _WIN32
    /* no fork: the C runtime runs it and waits (docs/aot_windows_design.md §2).
       _spawnvp JOINS the arguments into one command line WITHOUT QUOTING, so
       each is quoted here as the child's C runtime splits them: the build
       tools installed under C:/Program Files/WindowsApps reached clang as
       `C:/Program` and `Files/...` (2026-12-10) */
    const char *quoted[256];
    for (size_t i = 0; i < n; i++) {
        quoted[i] = build_quote_arg(argv[i]);
    }
    quoted[n] = NULL;
    intptr_t rc = _spawnvp(_P_WAIT, argv[0], quoted);
    for (size_t i = 0; i < n; i++) {
        if (quoted[i] != argv[i]) {
            free((char *)quoted[i]);
        }
    }
    if (rc == -1) {
        int why = errno;
        char tools[4096];
        const char *cc = getenv("CC");
        if (why == ENOENT && !(cc && *cc) && !gb_build_tools_dir(tools, sizeof tools)) {
            /* Matthew's ruling (b), 2026-12-08: without the build tools'
               package, --build says how to get them */
            fprintf(stderr, "--build needs gBASIC's build tools, which are not installed: install the "
                            "\"gBASIC build tools\" package (gbasic-build-tools-%s-x64.msix) beside "
                            "gBASIC, or name a compiler in CC\n",
                    gb_runtime_version());
            return 0;
        }
        fprintf(stderr, "--build: %s: %s\n", argv[0], strerror(why));
        return 0;
    }
    return rc == 0;
#else
    pid_t pid = fork();
    if (pid < 0) {
        return 0;
    }
    if (pid == 0) {
        execvp(argv[0], (char *const *)argv);
        fprintf(stderr, "--build: %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return 0;
        }
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

#include "licenses.h"
#include "aot_image_text.h"

/* `gbasic --licenses` (Matthew, 2026-12-05): the notices that belong with
 * this gbasic and with every program `--build` makes with it, which carries
 * this runtime whole. Chosen by what THIS build compiled in -- the vendored
 * yescrypt only without libxcrypt, KDE's themes only with libxml2 -- and then
 * the notices of the libraries a release compiled in statically, which its
 * tarball installs beside the docs (tools/build-release-tarball.sh). A
 * library loaded from the system at run time is not redistributed and is not
 * here. */
static void licenses_banner(const char *title) {
    printf("===============================================================================\n");
    printf("%s\n", title);
    printf("===============================================================================\n\n");
}

static void licenses_section(const char *title, const char *const *lines) {
    licenses_banner(title);
    for (size_t i = 0; lines[i]; i++) {
        fputs(lines[i], stdout);
    }
    printf("\n");
}

/* a file's text, or NULL with nothing said */
static char *read_file_quiet(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    fclose(f);
    return read_file(path, NULL);
}

static int licenses_mode(void) {
    printf("The notices for this gbasic and for any program `gbasic --build` makes with\n"
           "it: such a program contains this runtime and the gBASIC libraries it loads,\n"
           "so ship this text with it.\n\n");
    licenses_section("gBASIC -- Apache License 2.0", lic_apache);
    licenses_section("NOTICE", lic_notice);
    licenses_section("Unicode data", lic_unicode);
#if HAVE_LIBXML2
    licenses_section("KDE syntax-highlighting themes", lic_kde_themes);
#endif
#if HAVE_YESCRYPT
    licenses_section("yescrypt", lic_yescrypt);
#endif
    char exe[4096];
    if (gb_exe_path(exe, sizeof exe)) {
        char *slash = strrchr(exe, '/');
        if (slash) {
            *slash = '\0';
            /* a release tarball's place for it, then the Windows package's
               (tools/build-msix.sh: bin\gbasic.exe, licenses\) */
            static const char *const places[] = { "../share/doc/gbasic", "../licenses" };
            char *text = NULL;
            for (size_t i = 0; !text && i < sizeof places / sizeof places[0]; i++) {
                char path[4200];
                snprintf(path, sizeof path, "%s/%s/THIRD-PARTY-NOTICES.txt", exe, places[i]);
                text = read_file_quiet(path);
            }
            if (text) {
                licenses_banner("Libraries compiled into this release");
                fputs(text, stdout);
                printf("\n");
                free(text);
            }
        }
    }
    return 0;
}

/* the build's state, filled by build_collect once --check's pass has
 * loaded the program and before the runtime lets it go */
static GbAotUnit *build_units;
static size_t build_count;
static char **build_files;
static size_t build_file_count;
static const char *build_why;
static int build_done;
/* THE SCRATCH DIRECTORY IS THE PLATFORM'S, not a hardcoded "/tmp". MEASURED
 * 2026-12-26 on a clean Windows machine with only the MSIX installed: a
 * `mkdtemp` on "/tmp/gbasic-build-XXXXXX" resolves to C:\tmp, which a Windows
 * install has no reason to have, so EVERY `--build` there refused with "no
 * scratch directory". The build VM had a C:\tmp and never showed it, and
 * Linux always has /tmp. `gb_make_temp_dir` is the seam the actor mailbox
 * already uses -- GetTempPathW on Windows, TMPDIR then /tmp on POSIX -- which
 * is why `spawn` worked from the same package that could not build. */
static char build_dir[4096];
static char build_object[4200];
static size_t build_skipped;
static char **build_resolutions;
static size_t build_resolution_count;

/* REACHED BY NAME. A library loaded for one function holds dozens more, and
 * each compiled body is large, so only functions the program can reach are
 * built: the main file's, then any function whose name a reached body's text
 * holds, until none is added. A body left out runs interpreted, as one the
 * compiler cannot build does, so a name reached some other way (a text naming
 * a handler) costs speed, never an answer. */
typedef struct {
    const char **at;
    size_t *len;
    size_t count, cap;
} BuildNames;

static size_t build_name_hash(const char *p, size_t n) {
    size_t h = 1469598103934665603ULL & (size_t)-1;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ (unsigned char)p[i]) * 1099511628211ULL;
    }
    return h;
}

/* 1 when added, 0 when there already */
static int build_names_add(BuildNames *s, const char *p, size_t n) {
    if (2 * (s->count + 1) > s->cap) {
        size_t cap = s->cap ? 2 * s->cap : 1024;
        const char **at = calloc(cap, sizeof *at);
        size_t *len = calloc(cap, sizeof *len);
        if (!at || !len) {
            abort();
        }
        for (size_t i = 0; i < s->cap; i++) {
            if (s->at[i]) {
                size_t k = build_name_hash(s->at[i], s->len[i]) & (cap - 1);
                while (at[k]) {
                    k = (k + 1) & (cap - 1);
                }
                at[k] = s->at[i];
                len[k] = s->len[i];
            }
        }
        free(s->at);
        free(s->len);
        s->at = at;
        s->len = len;
        s->cap = cap;
    }
    size_t k = build_name_hash(p, n) & (s->cap - 1);
    while (s->at[k]) {
        if (s->len[k] == n && memcmp(s->at[k], p, n) == 0) {
            return 0;
        }
        k = (k + 1) & (s->cap - 1);
    }
    s->at[k] = p;
    s->len[k] = n;
    s->count++;
    return 1;
}

static int build_names_has(const BuildNames *s, const char *p, size_t n) {
    if (!s->cap) {
        return 0;
    }
    size_t k = build_name_hash(p, n) & (s->cap - 1);
    while (s->at[k]) {
        if (s->len[k] == n && memcmp(s->at[k], p, n) == 0) {
            return 1;
        }
        k = (k + 1) & (s->cap - 1);
    }
    return 0;
}

/* every name in lines [from, to] of segment g (to 0: to its end), each part of
 * a dotted one */
static void build_names_of(BuildNames *s, unsigned g, int from, int to) {
    int first = 1;
    const char *text = ast_segment_text(g, &first);
    if (!text) {
        return;
    }
    Lexer lx;
    lexer_init_at(&lx, text, first);
    for (size_t guard = 0; guard < 10000000; guard++) {
        Token t = lexer_next(&lx);
        if (t.type == TOKEN_EOF || t.type == TOKEN_ERROR) {
            break;
        }
        if (t.line < from || (to && t.line > to)) {
            continue;
        }
        if (t.type == TOKEN_IDENT || t.type == TOKEN_QUALIFIED_IDENT) {
            const char *p = t.start, *end = t.start + t.length;
            while (p < end) {
                const char *dot = memchr(p, '.', (size_t)(end - p));
                const char *stop = dot ? dot : end;
                if (stop > p) {
                    build_names_add(s, p, (size_t)(stop - p));
                }
                p = stop + (dot ? 1 : 0);
            }
        }
    }
}

/* the part of a function's name a call can be spelt with: after the last dot */
static const char *build_short_name(const char *name, size_t *n) {
    const char *dot = strrchr(name, '.');
    const char *p = dot ? dot + 1 : name;
    *n = strlen(p);
    return p;
}

static size_t build_reached(GbAotUnit *units, size_t count) {
    BuildNames names = { 0 };
    char *reached = calloc(count, 1);
    if (!reached) {
        abort();
    }
    build_names_of(&names, 0, 1, 0);
    for (size_t i = 0; i < count; i++) {
        if (!units[i].fn || units[i].fn->aot_seg == 1 || !units[i].fn->as.function.name) {
            reached[i] = 1;
        }
    }
    for (int grew = 1; grew;) {
        grew = 0;
        for (size_t i = 0; i < count; i++) {
            if (reached[i] == 2) {
                continue;
            }
            if (!reached[i]) {
                size_t n;
                const char *p = build_short_name(units[i].fn->as.function.name, &n);
                if (!build_names_has(&names, p, n)) {
                    continue;
                }
            }
            reached[i] = 2;
            grew = 1;
            if (units[i].fn) {
                build_names_of(&names, units[i].fn->aot_seg - 1, units[i].fn->line,
                               units[i].fn->end_line ? units[i].fn->end_line : units[i].fn->line);
            }
        }
    }
    size_t kept = 0;
    for (size_t i = 0; i < count; i++) {
        if (reached[i]) {
            units[kept++] = units[i];
        } else {
            free((char *)units[i].name);
        }
    }
    free(reached);
    free(names.at);
    free(names.len);
    return kept;
}

static void build_data_add(const char *path) {
    char **grown = realloc(build_files, sizeof *grown * (build_file_count + 2));
    if (!grown) {
        abort();
    }
    build_files = grown;
    build_files[build_file_count++] = strdup(path);
    build_files[build_file_count] = NULL;
}

static void build_data_dir(const char *dir, int depth) {
    DIR *d = opendir(dir);
    if (!d || depth > 4) {
        if (d) {
            closedir(d);
        }
        return;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') {
            continue;
        }
        char path[4096];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0) {
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            build_data_dir(path, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            build_data_add(path);
        }
    }
    closedir(d);
}

static void build_collect(AstStmtList *program) {
    build_done = 1;
    /* EVERY FUNCTION A PARSE MADE, not only those registered by now: a
     * method declared inside a function's `if` is declared when reached */
    size_t fn_count = 0;
    for (size_t g = 0; g < ast_segment_count(); g++) {
        fn_count += ast_segment_nodes((unsigned)g);
    }
    GbAotUnit *units = calloc(fn_count + 1, sizeof *units);
    if (!units) {
        abort();
    }
    size_t count = 0;
    for (size_t g = 0; g < ast_segment_count(); g++) {
        for (size_t k = 0; k < ast_segment_nodes((unsigned)g); k++) {
            AstStmt *fn = ast_segment_stmt((unsigned)g, (unsigned)k);
            if (!fn || fn->kind != AST_STMT_FUNCTION) {
                continue;
            }
            units[count].name = strdup(fn->as.function.name ? fn->as.function.name : "(a function)");
            units[count].fn = fn;
            units[count].list = &fn->as.function.body;
            count++;
        }
    }
    AstStmt *block = NULL;
    for (size_t i = 0; i < program->count; i++) {
        if (program->items[i]->kind == AST_STMT_PROGRAM) {
            block = program->items[i];
        }
    }
    units[count].name = block ? "program" : "(top level)";
    units[count].list = block ? &block->as.program.body : program;
    units[count].top = block == NULL;
    count++;
    build_skipped = count;
    count = build_reached(units, count);
    build_skipped -= count;
    /* tests/run_aot.sh's control: a body left out on purpose, which a strict
     * run must refuse */
    const char *omit = getenv("GBASIC_AOT_TEST_OMIT");
    if (omit && *omit) {
        size_t kept = 0;
        for (size_t i = 0; i < count; i++) {
            if (strcmp(units[i].name, omit) != 0) {
                units[kept++] = units[i];
            }
        }
        count = kept;
    }
    for (size_t i = 0; i < count; i++) {
        units[i].located = units[i].top ||
                           ast_locate(units[i].list, &units[i].seg, &units[i].ord, &units[i].off);
    }
    build_units = units;
    build_count = count;
    build_file_count = eval_aot_file_count();
    build_files = calloc(build_file_count + 1, sizeof *build_files);
    if (!build_files) {
        abort();
    }
    for (size_t i = 0; i < build_file_count; i++) {
        build_files[i] = strdup(eval_aot_file_path(i));
    }
    /* A LIBRARY'S DATA: X.bas's directory X/ beside it, if it has one, carried
     * whole (web's Swagger UI, read at a server's start), each file under the
     * path the library names it by */
    size_t libraries = build_file_count;
    for (size_t i = 0; i < libraries; i++) {
        const char *lib = build_files[i];
        const char *ext = gb_source_ext_of(lib);
        if (ext) {
            char dir[4096];
            snprintf(dir, sizeof dir, "%.*s", (int)(strlen(lib) - strlen(ext)), lib);
            build_data_dir(dir, 0);
        }
    }
    const char *const *found = NULL;
    build_resolution_count = eval_aot_resolutions(&found);
    build_resolutions = calloc(3 * build_resolution_count + 1, sizeof *build_resolutions);
    if (!build_resolutions) {
        abort();
    }
    for (size_t i = 0; i < 3 * build_resolution_count; i++) {
        build_resolutions[i] = strdup(found[i]);
    }
    if (gb_make_temp_dir(NULL, "gbasic-build-", build_dir, sizeof build_dir) != 0) {
        build_why = "no scratch directory";
        return;
    }
    snprintf(build_object, sizeof build_object, "%s/bodies.o", build_dir);
    build_why = gb_aot_compile(units, count, build_object);
}

/* THE RUNTIME A BUILT PROGRAM LINKS, found as the stdlib is: a gbasic still
 * in the tree it was built in takes that tree's libgbasic.a (beside it), an
 * installed one $PREFIX/lib/gbasic/libgbasic.a beside its bin/, then the
 * install path compiled in. It must be THIS gbasic's: the bodies call its
 * runtime by layout. */
static int build_runtime(char *out, size_t size, const char *name) {
    char exe[4096];
    if (gb_exe_path(exe, sizeof exe)) {
        char *slash = strrchr(exe, '/');
        if (slash) {
            *slash = '\0';
            snprintf(out, size, "%s/%s", exe, name);
            if (access(out, R_OK) == 0) {
                return 1;
            }
            snprintf(out, size, "%s/../lib/gbasic/%s", exe, name);
            if (access(out, R_OK) == 0) {
                return 1;
            }
        }
    }
#ifdef _WIN32
    /* the build tools' package carries gBASIC's runtime (§8) */
    char tools[4096];
    if (gb_build_tools_dir(tools, sizeof tools) && snprintf(out, size, "%s/lib/gbasic/%s", tools, name) < (int)size &&
        access(out, R_OK) == 0) {
        return 1;
    }
#endif
#ifdef GBASIC_AOT_LIBDIR
    snprintf(out, size, "%s/%s", GBASIC_AOT_LIBDIR, name);
    if (access(out, R_OK) == 0) {
        return 1;
    }
#endif
    return 0;
}

/* WHETHER A PROGRAM OPENS A WINDOW (Matthew, 2026-12-09: "Qt only when used"):
 * a `window` declaration or a call qualified `ui.` in the program or any
 * library it loads, read by the lexer, so neither a string nor a comment
 * counts. A program with neither links the runtime without Qt. */
static int build_file_uses_ui(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return 1;   /* unreadable: the full runtime, which can do anything */
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *src = malloc(n > 0 ? (size_t)n + 1 : 1);
    if (!src) {
        abort();
    }
    size_t got = n > 0 ? fread(src, 1, (size_t)n, f) : 0;
    src[got] = '\0';
    fclose(f);
    Lexer lx;
    lexer_init_at(&lx, src, 1);
    int uses = 0;
    for (;;) {
        Token t = lexer_next(&lx);
        if (t.type == TOKEN_EOF || t.type == TOKEN_ERROR) {
            break;
        }
        if (t.type == TOKEN_WINDOW_OPEN ||
            (t.type == TOKEN_QUALIFIED_IDENT && t.length > 3 && strncmp(t.start, "ui.", 3) == 0)) {
            uses = 1;
            break;
        }
    }
    free(src);
    return uses;
}

#ifdef _WIN32
/* WHAT A PROGRAM THAT OPENS A WINDOW NEEDS BESIDE IT ON WINDOWS
 * (docs/aot_windows_design.md §2): Qt is the one library linked dynamically
 * (LGPL-3), so such a program is its .exe plus Qt's DLLs, the C++ runtime's,
 * and the DLLs those need, beside it, and Qt's plugins in the folders Qt looks
 * in beside an application (platforms\qwindows.dll first: without it no
 * window opens). Each DLL is found by reading the import tables of the .exe
 * and of every DLL placed, and copied from beside this gbasic.exe or from a
 * directory on PATH (MSYS2's bin); one in Windows' own System32, or an
 * api-ms-/ext-ms- name, is the system's and is not copied. No windows.h: the
 * file's own bytes and the C runtime are enough. */
typedef struct {
    char names[512][128];
    size_t count;
    size_t placed;
} BuildDlls;

static unsigned build_le16(const unsigned char *p) {
    return (unsigned)p[0] | (unsigned)p[1] << 8;
}

static unsigned long build_le32(const unsigned char *p) {
    return (unsigned long)p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 |
           (unsigned long)p[3] << 24;
}

static unsigned char *build_read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *b = n > 0 ? malloc((size_t)n) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    *len = b ? (size_t)n : 0;
    return b;
}

static int build_copy_file(const char *from, const char *to) {
    size_t len = 0;
    unsigned char *b = build_read_file(from, &len);
    if (!b) {
        return 0;
    }
    FILE *f = fopen(to, "wb");
    int ok = f && fwrite(b, 1, len, f) == len;
    if (f && fclose(f) != 0) {
        ok = 0;
    }
    free(b);
    return ok;
}

/* a relative virtual address as an offset in the file, by the section holding it */
static size_t build_pe_offset(const unsigned char *b, size_t len, size_t sections, unsigned nsect,
                              unsigned long rva) {
    for (unsigned i = 0; i < nsect; i++) {
        const unsigned char *s = b + sections + 40 * (size_t)i;
        if (sections + 40 * (size_t)i + 40 > len) {
            break;
        }
        unsigned long vsize = build_le32(s + 8), va = build_le32(s + 12);
        unsigned long raw = build_le32(s + 16), at = build_le32(s + 20);
        unsigned long span = vsize > raw ? vsize : raw;
        if (rva >= va && rva < va + span) {
            size_t off = (size_t)at + (rva - va);
            return off < len ? off : 0;
        }
    }
    return 0;
}

static void build_place_dll(BuildDlls *d, const char *name, const char *dest_dir);

/* every DLL a PE file imports, ordinarily or delay-loaded, placed */
static void build_place_imports(BuildDlls *d, const char *pe, const char *dest_dir) {
    size_t len = 0;
    unsigned char *b = build_read_file(pe, &len);
    if (!b || len < 0x40) {
        free(b);
        return;
    }
    size_t coff = build_le32(b + 0x3c);
    if (coff + 24 > len || memcmp(b + coff, "PE\0\0", 4) != 0) {
        free(b);
        return;
    }
    coff += 4;
    unsigned nsect = build_le16(b + coff + 2);
    size_t opt = coff + 20;
    size_t sections = opt + build_le16(b + coff + 16);
    unsigned magic = build_le16(b + opt);
    size_t dirs = opt + (magic == 0x20b ? 112 : 96);
    char found[64][128];
    size_t nfound = 0;
    /* data directory 1 is the import table (20 bytes a DLL, its name at 12);
       13 the delay-load table (32 bytes a DLL, its name at 4) */
    static const struct { unsigned dir, size, name; } tables[] = { { 1, 20, 12 }, { 13, 32, 4 } };
    for (size_t t = 0; t < 2; t++) {
        size_t at = dirs + 8 * (size_t)tables[t].dir;
        if (at + 8 > len) {
            continue;
        }
        size_t desc = build_pe_offset(b, len, sections, nsect, build_le32(b + at));
        for (; desc && desc + tables[t].size <= len && nfound < 64; desc += tables[t].size) {
            unsigned long name_rva = build_le32(b + desc + tables[t].name);
            if (name_rva == 0) {
                break;
            }
            size_t name = build_pe_offset(b, len, sections, nsect, name_rva);
            if (!name) {
                continue;
            }
            size_t n = 0;
            while (name + n < len && b[name + n] && n < 127) {
                n++;
            }
            memcpy(found[nfound], b + name, n);
            found[nfound++][n] = '\0';
        }
    }
    free(b);
    for (size_t i = 0; i < nfound; i++) {
        build_place_dll(d, found[i], dest_dir);
    }
}

/* a path made from parts, or 0 where it would not fit: a path cut short
   names another file */
static int build_path(char *out, size_t size, const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(out, size, format, ap);
    va_end(ap);
    return n >= 0 && (size_t)n < size;
}

static int build_exists(const char *path) {
    return access(path, R_OK) == 0;
}

/* where a DLL that is not Windows' own comes from: beside this gbasic.exe,
   then each directory on PATH */
static int build_find_dll(const char *name, char *out, size_t size) {
    char exe[4096];
    if (gb_exe_path(exe, sizeof exe)) {
        char *slash = strrchr(exe, '/');
        if (slash) {
            *slash = '\0';
            if (build_path(out, size, "%s/%s", exe, name) && build_exists(out)) {
                return 1;
            }
        }
    }
    const char *path = getenv("PATH");
    while (path && *path) {
        const char *end = strchr(path, ';');
        size_t n = end ? (size_t)(end - path) : strlen(path);
        if (n > 0 && n < 4000) {
            if (build_path(out, size, "%.*s/%s", (int)n, path, name) && build_exists(out)) {
                return 1;
            }
        }
        path = end ? end + 1 : NULL;
    }
    return 0;
}

static void build_place_dll(BuildDlls *d, const char *name, const char *dest_dir) {
    for (size_t i = 0; i < d->count; i++) {
        if (_stricmp(d->names[i], name) == 0) {
            return;
        }
    }
    if (d->count == sizeof d->names / sizeof d->names[0]) {
        return;
    }
    if (!build_path(d->names[d->count], sizeof d->names[0], "%s", name)) {
        return;
    }
    d->count++;
    if (_strnicmp(name, "api-ms-", 7) == 0 || _strnicmp(name, "ext-ms-", 7) == 0) {
        return;
    }
    char path[4200];
    const char *root = getenv("SystemRoot");
    if (!build_path(path, sizeof path, "%s/System32/%s", root ? root : "C:/Windows", name) || build_exists(path)) {
        return;   /* Windows' own */
    }
    if (!build_find_dll(name, path, sizeof path)) {
        return;   /* the program will say which when it starts */
    }
    char dest[4200];
    if (build_path(dest, sizeof dest, "%s/%s", dest_dir, name) && _stricmp(path, dest) != 0 &&
        build_copy_file(path, dest)) {
        d->placed++;
    }
    build_place_imports(d, path, dest_dir);
}

/* Qt's plugins this program can need, each beside it in the folder Qt looks
   in, and what each needs: from beside this gbasic.exe (an installed one, laid
   out as windeployqt lays out an application), else Qt's own plugin folder
   this gbasic was built against */
static void build_place_qt(BuildDlls *d, const char *dest_dir) {
    static const char *const plugins[] = {
        "platforms/qwindows.dll", "styles/qmodernwindowsstyle.dll", "imageformats/qsvg.dll",
        "imageformats/qjpeg.dll", "imageformats/qgif.dll", "imageformats/qico.dll",
        "iconengines/qsvgicon.dll",
    };
    char from[4200], dir[4200], exe[4096];
    const char *root = NULL;
    if (gb_exe_path(exe, sizeof exe) && strrchr(exe, '/')) {
        *strrchr(exe, '/') = '\0';
        if (build_path(from, sizeof from, "%s/platforms/qwindows.dll", exe) && build_exists(from)) {
            root = exe;
        }
    }
#ifdef GBASIC_QT_PLUGIN_DIR
    if (!root) {
        root = GBASIC_QT_PLUGIN_DIR;
    }
#endif
    if (!root) {
        return;
    }
    for (size_t i = 0; i < sizeof plugins / sizeof plugins[0]; i++) {
        char dest[4200];
        if (!build_path(from, sizeof from, "%s/%s", root, plugins[i]) || !build_exists(from) ||
            !build_path(dir, sizeof dir, "%s/%.*s", dest_dir, (int)(strchr(plugins[i], '/') - plugins[i]),
                        plugins[i]) ||
            !build_path(dest, sizeof dest, "%s/%s", dest_dir, plugins[i])) {
            continue;
        }
        _mkdir(dir);
        if (build_copy_file(from, dest)) {
            d->placed++;
        }
        build_place_imports(d, from, dest_dir);
    }
}

/* the DLLs and plugins a built program needs, beside it; how many were placed */
static size_t build_place_beside(const char *out_path) {
    char dest_dir[4200], exe[4200];
    /* the linker adds .exe to a name with no extension, so `-o app` made
       app.exe and `-o app.v2` made app.v2: the file is whichever is there */
    if (!build_path(dest_dir, sizeof dest_dir, "%s", out_path) ||
        !build_path(exe, sizeof exe, "%s", out_path)) {
        return 0;
    }
    if (access(exe, R_OK) != 0 && !build_path(exe, sizeof exe, "%s.exe", out_path)) {
        return 0;
    }
    for (char *p = dest_dir; *p; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
    char *slash = strrchr(dest_dir, '/');
    if (slash) {
        *slash = '\0';
    } else {
        snprintf(dest_dir, sizeof dest_dir, ".");
    }
    BuildDlls *d = calloc(1, sizeof *d);
    if (!d) {
        abort();
    }
    build_place_imports(d, exe, dest_dir);
    build_place_qt(d, dest_dir);
    size_t placed = d->placed;
    free(d);
    return placed;
}
#endif

static int build_mode(int argc, char **argv) {
    const char *path = NULL;
    const char *out_path = NULL;
    int keep = 0;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (strcmp(argv[i], "--keep") == 0) {
            keep = 1;
        } else if (!path && argv[i][0] != '-') {
            path = argv[i];
        } else {
            fprintf(stderr, "usage: %s --build FILE [-o OUT]\n", argv[0]);
            return 2;
        }
    }
    if (!path) {
        fprintf(stderr, "usage: %s --build FILE [-o OUT]\n", argv[0]);
        return 2;
    }
    const char *unavailable = gb_aot_unavailable();
    if (unavailable) {
        fprintf(stderr, "%s: not built: %s\n", path, unavailable);
        build_hint(path);
        return 1;
    }
    char default_out[4096];
    if (!out_path) {
        snprintf(default_out, sizeof default_out, "%s", path);
        char *dot = strrchr(default_out, '.');
        const char *slash = last_sep_main(default_out);
        if (dot && (!slash || dot > slash)) {
            *dot = '\0';
        }
        out_path = default_out;
    }

    ast_record_nodes(2);
    /* The sink first: a file refused for its BYTES reports through it like any
     * other diagnostic, and --build's own drain below is what prints it. */
    gb_diagnostics diags;
    gb_diagnostics_init(&diags);
    gb_set_active_sink(&diags);
    char *source = read_source(path);
    gb_set_active_sink(NULL);
    if (!source) {
        drain_diagnostics(&diags, 0);
        gb_diagnostics_free(&diags);
        return 1;
    }
    AstStmtList program = ast_stmt_list_empty();
    if (gb_parse(source, path, &program, &diags) != 0) {
        drain_diagnostics(&diags, 0);
        gb_diagnostics_free(&diags);
        ast_free_program(program);
        free(source);
        return 1;
    }
    eval_set_source_path(path);
    eval_set_check_only(1);
    eval_after_check = build_collect;
    gb_set_active_sink(&diags);
    int status = eval_program(program);
    gb_set_active_sink(NULL);
    for (size_t i = 0; i < gb_diagnostics_count(&diags); i++) {
        if (gb_diagnostics_at(&diags, i)->severity == GB_SEVERITY_ERROR) {
            status = 1;
        }
    }
    drain_diagnostics(&diags, 0);
    gb_diagnostics_free(&diags);
    if (status != 0) {
        fprintf(stderr, "%s: not built\n", path);
        return 1;
    }

    if (!build_done) {
        fprintf(stderr, "%s: not built: the program was not loaded\n", path);
        return 1;
    }
    if (build_why) {
        fprintf(stderr, "%s: not built: %s\n", path, build_why);
        build_hint(path);
        return 1;
    }
    GbAotUnit *units = build_units;
    size_t count = build_count;
    char c_file[4200], c_object[4200];
    snprintf(c_file, sizeof c_file, "%s/image.c", build_dir);
    snprintf(c_object, sizeof c_object, "%s/image.o", build_dir);
    const char *dir = build_dir;
    const char *object = build_object;

    FILE *out = fopen(c_file, "w");
    if (!out) {
        perror(c_file);
        return 1;
    }
    fprintf(out, "/* written by gbasic --build from %s */\n", path);
    for (size_t i = 0; aot_image_header[i]; i++) {
        fputs(aot_image_header[i], out);
    }
    fprintf(out, "\n");
    /* the files: the program, then every library it loaded */
    size_t files = 0;
    if (!build_file_bytes(out, files++, path)) {
        return 1;
    }
    for (size_t i = 0; i < build_file_count; i++) {
        if (!build_file_bytes(out, files++, build_files[i])) {
            return 1;
        }
    }
    fprintf(out, "static const GbAotFile gb_aot_files[] = {\n");
    for (size_t i = 0; i < files; i++) {
        const char *p = i == 0 ? path : build_files[i - 1];
        fprintf(out, "    { ");
        build_c_string(out, p);
        fprintf(out, ", gb_aot_file_%zu, sizeof gb_aot_file_%zu - 1 },\n", i, i);
    }
    fprintf(out, "};\n\nstatic const GbAotSegment gb_aot_segments[] = {\n");
    for (size_t i = 0; i < ast_segment_count(); i++) {
        fprintf(out, "    { %lluULL, %zu },\n", ast_segment_hash((unsigned)i),
                ast_segment_nodes((unsigned)i));
    }
    fprintf(out, "    { 0, 0 }\n};\n\n");
    size_t built = 0;
    for (size_t i = 0; i < count; i++) {
        GbAotUnit *u = &units[i];
        if (u->failed) {
            continue;
        }
        built++;
        fprintf(out, "void %s(void *);\nvoid *%s_table[%zu];\n", u->symbol, u->symbol,
                u->ref_count ? u->ref_count : 1);
        fprintf(out, "static const GbAotRef %s_refs[] = {\n", u->symbol);
        for (size_t k = 0; k < u->ref_count; k++) {
            fprintf(out, "    { %u, %u, %u, %zu },\n", u->refs[k].kind, u->refs[k].seg,
                    u->refs[k].ord, u->refs[k].off);
        }
        fprintf(out, "    { 0, 0, 0, 0 }\n};\n");
    }
    fprintf(out, "\nstatic const GbAotBody gb_aot_bodies[] = {\n");
    for (size_t i = 0; i < count; i++) {
        GbAotUnit *u = &units[i];
        if (u->failed) {
            fprintf(stderr, "%s: %s is interpreted: not built ahead of time\n", path, u->name);
            continue;
        }
        if (!u->located) {
            fprintf(stderr, "%s: %s is interpreted: its list has no node\n", path, u->name);
            continue;
        }
        fprintf(out, "    { ");
        build_c_string(out, u->name);
        fprintf(out, ", %u, %u, %zu, %d, %s, %s_table, %s_refs, %zu, %zu },\n", u->seg, u->ord, u->off,
                u->top, u->symbol, u->symbol, u->symbol, u->ref_count, u->held);
    }
    fprintf(out, "    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }\n};\n\n");
    fprintf(out, "static const GbAotResolution gb_aot_resolutions[] = {\n");
    for (size_t i = 0; i < build_resolution_count; i++) {
        fprintf(out, "    { ");
        build_c_string(out, build_resolutions[3 * i]);
        fprintf(out, ", ");
        build_c_string(out, build_resolutions[3 * i + 1]);
        fprintf(out, ", ");
        build_c_string(out, build_resolutions[3 * i + 2]);
        fprintf(out, " },\n");
    }
    fprintf(out, "    { 0, 0, 0 }\n};\n\n");
    fprintf(out, "static const GbAotImage gb_aot_image = {\n    \"1.0.0-rc6\", \"%s\", ", GBASIC_REVISION);
    build_c_string(out, path);
    char build_cwd[4096];
    if (!getcwd(build_cwd, sizeof build_cwd)) {
        snprintf(build_cwd, sizeof build_cwd, ".");
    }
    fprintf(out, ",\n    gb_aot_files, %zu, gb_aot_segments, %zu, gb_aot_bodies, %zu,\n"
                 "    gb_aot_resolutions, %zu, ",
            files, ast_segment_count(), count, build_resolution_count);
    build_c_string(out, build_cwd);
    fprintf(out, "\n};\n\n");
    fprintf(out, "int main(int argc, char **argv) {\n    return gb_aot_main(&gb_aot_image, argc, argv);\n}\n");
    fclose(out);

    const char *compile[] = { "-O1", "-c", "-o", c_object, c_file, NULL };
    if (!build_run(compile, 0, 0)) {
        fprintf(stderr, "%s: not built: compiling its image failed\n", path);
        build_hint(path);
        return 1;
    }
    /* the runtime without Qt for a program that opens no window, where this
       gbasic has one beside it; otherwise the full one */
    int uses_ui = build_file_uses_ui(path);
    for (size_t i = 0; !uses_ui && i < build_file_count; i++) {
        uses_ui = gb_source_ext_of(build_files[i]) != NULL && build_file_uses_ui(build_files[i]);
    }
    char runtime[4200];
    int noqt = !uses_ui && build_runtime(runtime, sizeof runtime, "libgbasic-noqt.a");
    if (!noqt && !build_runtime(runtime, sizeof runtime, "libgbasic.a")) {
        fprintf(stderr, "%s: not built: this gbasic's runtime (libgbasic.a) is not installed beside it\n", path);
        return 1;
    }
    if (getenv("GBASIC_AOT_DEBUG")) {
        fprintf(stderr, "aot: %s, linked with %s\n", uses_ui ? "a window or ui." : "no window", runtime);
    }
#ifdef _WIN32
    /* the UTF-8 code page and long paths (src/program.manifest), from beside
       the runtime; a gbasic with none links the program without it, as before */
    char manifest[4200];
    const char *link_args[] = { "-o", out_path, c_object, object, runtime, NULL, NULL };
    if (build_runtime(manifest, sizeof manifest, "gbasic-program.res.o")) {
        link_args[5] = manifest;
    }
#else
    const char *link_args[] = { "-o", out_path, c_object, object, runtime, NULL };
#endif
    if (!build_run(link_args, 1, noqt)) {
        fprintf(stderr, "%s: not built: linking failed\n", path);
        build_hint(path);
        return 1;
    }
    if (!keep) {
        remove(object);
        remove(c_file);
        remove(c_object);
        rmdir(dir);
    } else {
        fprintf(stderr, "kept %s\n", dir);
    }
    fprintf(stderr, "built %s: %zu of %zu bodies compiled, %zu functions the program never names left interpreted\n",
            out_path, built, count, build_skipped);
#ifdef _WIN32
    if (!noqt) {
        size_t placed = build_place_beside(out_path);
        if (placed) {
            fprintf(stderr, "placed beside it %zu libraries and plugins it needs (Qt's), to go wherever it goes\n", placed);
        }
    }
#endif
    for (size_t i = 0; i < count; i++) {
        free(units[i].refs);
    }
    free(units);
    ast_free_program(program);
    free(source);
    return 0;
}

int main(int argc, char **argv) {
#ifndef _WIN32   /* Windows' stdlib.h declares it, as *__p__environ() */
    extern char **environ;
#endif
    char stack_mark = 0;
    gb_stack_base_note(&stack_mark, argv, environ);
    /* the same two pieces `--version` prints, below; a runner checks the two agree */
    gb_runtime_identity_set("1.0.0-rc6", GBASIC_REVISION);
    int ast_only = 0;
    int tokens_only = 0;
    int json_diagnostics = 0;
    int check_only = 0;
    int gsql_shell = 0;
    const char *add_loads_keyword = NULL;
    const char *path = NULL;
    char *const *program_args = NULL;
    size_t program_arg_count = 0;

    /* Before ANY output, including an actor's: on Windows stdout starts in text
     * mode and would turn every "\n" into "\r\n". See include/platform.h. */
    gb_stdio_binary();
    /* Before any output too: a diagnostic on a broken stderr must not kill
     * the program (include/platform.h). */
    gb_pipe_guard_install();
    /* a polite stop from a supervisor with no console (include/platform.h) */
    gb_stop_event_watch();
    /* what `process.info(pid).command` answers for our own pid (include/eval.h) */
    eval_set_process_command(argc, argv);

    if (argc >= 4 && strcmp(argv[1], "--actor") == 0) {
        return run_actor_mode(argc, argv);
    }

    /* A G-SQL owner, started by a client as its child (docs/gsql_owner_design.md
     * §6): `--gsql-owner DB FD create|open`. */
    if (argc >= 2 && strcmp(argv[1], "--gsql-owner") == 0) {
        return gb_gsql_owner_main(argc - 2, argv + 2);
    }

    if (argc >= 2 && strcmp(argv[1], "--build") == 0) {
        return build_mode(argc, argv);
    }
    if (argc == 2 && strcmp(argv[1], "--licenses") == 0) {
        return licenses_mode();
    }

    /* When stdout is a pipe, stdio buffers it in ~4 KB blocks, so a program that
     * prints slowly appears silent to whatever is reading it until it exits. Line
     * buffering flushes at every completed line instead. Every `print` this
     * runtime emits ends in a newline, and the one partial line it can produce (an
     * `input` prompt) is already fflushed explicitly, so this makes the whole
     * output surface prompt. Must run before any output. */
    if (extract_flag(&argc, argv, "--line-buffered")) {
        gb_stdout_line_buffered();   /* Windows cannot line-buffer: platform.h */
    }

    /* `--ui=NAME`: which `ui` backend draws the windows, as GBASIC_UI says
     * (docs/tui_design.md §4: a GUI when a display is reachable, the terminal
     * otherwise, and this or the variable to force one). Before the program,
     * for the same reason as the flags beside it, and only before FILE. */
    for (int i = 1; i < argc && argv[i][0] == '-'; i++) {
        if (strncmp(argv[i], "--ui=", 5) == 0) {
            if (!argv[i][5]) {
                fprintf(stderr, "--ui= needs a backend's name, as --ui=tui or --ui=qt\n");
                return 2;
            }
            gb_setenv("GBASIC_UI", argv[i] + 5);
            memmove(argv + i, argv + i + 1, sizeof(char *) * (size_t)(argc - i));
            argc--;
            break;
        }
    }

    /* `--full-trace`: show every frame inside a library instead of collapsing
     * the run to one line. A presentation switch -- the frames are in
     * `error.trace` either way -- so it is a flag rather than a language
     * construct, beside --json-diagnostics and --line-buffered. */
    if (extract_flag(&argc, argv, "--full-trace")) {
        eval_set_full_trace(1);
    }

    /* `--profile` and `--profile=FILE` (docs/profiler_design.md): count where
     * the program spends its statements. Before FILE only, as the flags
     * beside it; a program's own `--profile` argument stays its own. */
    int profile_on = extract_flag(&argc, argv, "--profile");
    const char *profile_path = NULL;
    for (int i = 1; i < argc && argv[i][0] == '-'; i++) {
        if (strncmp(argv[i], "--profile=", 10) == 0) {
            profile_path = argv[i] + 10;
            size_t n = strlen(profile_path);
            if (!n) {
                fprintf(stderr, "--profile= needs a file to write, as --profile=run.txt\n");
                return 2;
            }
            profile_on = 1;
            memmove(argv + i, argv + i + 1, sizeof(char *) * (size_t)(argc - i));
            argc--;
            break;
        }
    }

    /* The prompt, which is also what `gbasic` with no arguments does: a
     * language whose bare name prints a usage message has nothing to try. It is
     * dispatched here, above the mode table, because a prompt takes no FILE and
     * every shape below is built around having one. */
    /* `--kernel`: the prompt's session as a protocol, for a notebook
     * (src/kernel.c); it takes no FILE either */
    if (extract_flag(&argc, argv, "--kernel")) {
        if (argc > 1 || profile_on) {
            fprintf(stderr, "usage: %s --kernel (requests on stdin, one JSON object a line; docs/kernel_design.md)\n",
                    argv[0]);
            return 2;
        }
        return kernel_main();
    }
    int repl_mode = extract_flag(&argc, argv, "--repl");
    if (repl_mode || argc == 1) {
        if (profile_on) {
            fprintf(stderr, "--profile runs a program file, not the prompt: gbasic --profile FILE\n");
            return 2;
        }
        if (argc >= 2 && strcmp(argv[1], "--json-diagnostics") == 0) {
            json_diagnostics = 1;
        } else if (argc > 1) {
            fprintf(stderr, "usage: %s [--line-buffered] [--json-diagnostics] --repl\n", argv[0]);
            return 2;
        }
        return repl_main(json_diagnostics);
    }

    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        print_help(argv[0]);
        return 0;
    } else if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        /* GBASIC_REVISION is "" for a release tag, else "+<rev>" (the
         * Makefile says how) */
        printf("gBASIC (Good BASIC) 1.0.0-rc6%s\n", GBASIC_REVISION);
        return 0;
    } else if (argc == 2 && strcmp(argv[1], "--capabilities") == 0) {
        /* WHAT THIS INTERPRETER CAN TOUCH: one name per line, tab, its labels,
         * "-" for none. Exists so a capability scanner in another project
         * DERIVES the surface instead of hardcoding it -- the day gBASIC gains a
         * module a hardcoded scanner does not know, every scan after it is
         * silently incomplete. docs/library_trust_design.md §1.3. */
        gb_print_capabilities(stdout);
        return 0;
    } else if (argc == 3 && strcmp(argv[1], "--doc") == 0) {
        /* THE BINARY ANSWERS FOR ITSELF (2026-11-25): a builtin's or module
         * verb's entry from the reference this build was made with, or a
         * library function's signature and comment from the file a `load`
         * would read -- so an author, an AI writing gBASIC most of all, asks
         * rather than guesses a signature. */
        return gb_doc_main(argv[2], stdout);
    } else if (argc == 3 && strcmp(argv[1], "--explain") == 0) {
        /* what a diagnostic, error or warning code means (docs/ai/ERRORS.md) */
        return gb_explain_main(argv[2], stdout);
    } else if (argc == 2 && strcmp(argv[1], "--rules") == 0) {
        /* the rules card this build was made with (docs/ai/RULES.md) */
        return gb_rules_main(stdout);
    } else if (argc == 2 && strcmp(argv[1], "--modules") == 0) {
        /* WHAT THIS BUILD HAS: each part a build can leave out, tab, "built"
         * or "left out", tab, what it needs. --capabilities lists every
         * module whatever the build has, so it cannot answer this. */
        gb_print_modules(stdout);
        return 0;
    } else if (argc == 3 && strcmp(argv[1], "--ast") == 0) {
        ast_only = 1;
        path = argv[2];
    } else if (argc == 3 && strcmp(argv[1], "--tokens") == 0) {
        tokens_only = 1;
        path = argv[2];
    } else if (argc == 3 && strcmp(argv[1], "--add-loads") == 0) {
        add_loads_keyword = "load";
        path = argv[2];
    } else if (argc == 3 && strcmp(argv[1], "--add-uses") == 0) {
        add_loads_keyword = "use";
        path = argv[2];
    } else if (argc == 3 && strcmp(argv[1], "--check") == 0) {
        /* --check runs nothing, so there are no program arguments to take */
        check_only = 1;
        json_diagnostics = 1;
        gb_deprecated_set_scan(1);
        path = argv[2];
    } else if (argc >= 3 && strcmp(argv[1], "--gsql") == 0) {
        /* A SQL prompt on a database (stdlib/gsql_shell.bas), run as a small
         * program. Who may use the database is the operating system's: its
         * directory is 0700, so only the user that owns it reaches its owner's
         * socket. The program's path is put in the stdlib directory, so the
         * library "beside the loading file" is the stdlib's own and a
         * gsql_shell.bas in the current directory is not run in its place. */
        gsql_shell = 1;
        program_args = &argv[2];
        program_arg_count = (size_t)(argc - 2);
    } else if (argc >= 3 && strcmp(argv[1], "--json-diagnostics") == 0) {
        /* This mode RUNS the program (it falls through to eval_program below,
         * unlike --ast/--tokens/--add-loads which only inspect it), so program
         * arguments are meaningful here and are bound exactly as in run mode.
         * They were rejected until PLAT-DEBT 2 purely because the dispatch
         * matched argc == 3; the plumbing was already in place. */
        json_diagnostics = 1;
        path = argv[2];
        program_args = &argv[3];
        program_arg_count = (size_t)(argc - 3);
    } else if (argc >= 2 && argv[1][0] != '-') {
        /* Run mode: FILE followed by zero or more program arguments. The args
         * after the script path bind to a `program NAME(param)` block's
         * parameter (see eval_set_program_args). */
        path = argv[1];
        program_args = &argv[2];
        program_arg_count = (size_t)(argc - 2);
    } else {
        /* Two shapes, because only the modes that RUN the program can use
         * program arguments. The inspect-only modes reject them rather than
         * accepting and ignoring them, which would be a silent wrong answer. */
        fprintf(stderr, "usage: %s [--line-buffered] [--json-diagnostics] FILE [args...]\n", argv[0]);
        fprintf(stderr, "       %s [--line-buffered] [--ast|--tokens|--add-loads|--add-uses] FILE\n", argv[0]);
        fprintf(stderr, "try '%s --help'\n", argv[0]);
        return 2;
    }

    /* THE SINK IS INSTALLED BEFORE THE FILE IS READ, because reading it can
     * now produce a diagnostic of its own: a zero byte inside the bytes is
     * refused there (read_source), and under --check or --json-diagnostics
     * that refusal belongs on the JSON stream like every other one. */
    gb_diagnostics diags;
    gb_diagnostics_init(&diags);

    char *source;
    static char shell_path[4096];
    if (gsql_shell) {
        const char *dir = getenv("GBASIC_PATH");
        if (!dir || !*dir || strchr(dir, ':')) {
            dir = gb_exe_relative_stdlib();
        }
#ifdef GBASIC_DEFAULT_STDLIB
        if (!dir) {
            dir = GBASIC_DEFAULT_STDLIB;
        }
#endif
        snprintf(shell_path, sizeof shell_path, "%s/gsql_shell.command", dir ? dir : ".");
        path = shell_path;
        static const char wrapper[] = "load gsql_shell\nprogram main(args)\n    exit(gsql_shell.run(args))\nend program\n";
        source = malloc(sizeof wrapper);
        if (!source) {
            abort();
        }
        memcpy(source, wrapper, sizeof wrapper);
    } else {
        gb_set_active_sink(&diags);
        source = read_source(path);
        gb_set_active_sink(NULL);
    }
    if (!source) {
        /* Reported into the sink installed above, and drained in the mode this
         * run asked for: a damaged file under --check or --json-diagnostics is
         * a JSON line on the stream, never a bare line in the middle of it. */
        drain_diagnostics_to(&diags, json_diagnostics, check_only ? stdout : stderr);
        gb_diagnostics_free(&diags);
        return 1;
    }

    if (tokens_only) {
        print_tokens(source);
        free(source);
        gb_diagnostics_free(&diags);
        return 0;
    }

    AstStmtList program = ast_stmt_list_empty();
    if (gb_parse(source, path, &program, &diags) != 0) {
        /* A failed LOAD-TIME VALIDATION (PLAT-WEB-5 server blocks) still hands
         * back the parsed AST; a failed parse hands back an empty list. Free
         * either, so a refused program is not also a leaked one. */
        ast_free_program(program);
        drain_diagnostics_to(&diags, json_diagnostics, check_only ? stdout : stderr);
        gb_diagnostics_free(&diags);
        free(source);
        return 1;
    }

    int exit_status = 0;
    if (check_only) {
        eval_set_source_path(path);
        eval_set_json_diagnostics(1);
        eval_set_check_only(1);
        gb_set_active_sink(&diags);
        exit_status = eval_program(program);
        gb_set_active_sink(NULL);
        drain_diagnostics_to(&diags, 1, stdout);
        for (size_t i = 0; i < gb_diagnostics_count(&diags); i++) {
            if (gb_diagnostics_at(&diags, i)->severity == GB_SEVERITY_ERROR) {
                exit_status = 1;
            }
        }
    } else if (ast_only) {
        ast_dump(program);
    } else if (add_loads_keyword) {
        exit_status = add_loads_mode(path, source, program, add_loads_keyword);
    } else {
        eval_set_source_path(path);
        eval_set_program_args(program_args, program_arg_count);
        /* the prompt's editor for a library gbasic runs as a command */
        GbLineEditor editor = { line_edit, line_history_add, line_history_load, line_history_save };
        gb_set_line_editor(&editor);
        /* Install the sink so a STOP-mode runtime error is collected rather than
         * printed mid-run, then drained below in the exact legacy format. The
         * error is terminal, so it stays the last line on stderr. */
        eval_set_json_diagnostics(json_diagnostics);
        gb_set_active_sink(&diags);
        if (profile_on) {
            const char *refused = eval_set_profile(profile_path);
            if (refused) {
                fprintf(stderr, "--profile: %s\n", refused);
                gb_set_active_sink(NULL);
                gb_diagnostics_free(&diags);
                ast_free_program(program);
                free(source);
                return 2;
            }
        }
        exit_status = eval_program(program);
        gb_set_active_sink(NULL);
        drain_diagnostics(&diags, json_diagnostics);
        eval_profile_report();
    }

    gb_diagnostics_free(&diags);
    ast_free_program(program);
    free(source);
    return exit_status;
}
