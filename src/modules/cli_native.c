/* `_cli`: the prompt's line reader for a program gbasic itself runs as a
 * command (`gbasic --gsql PATH`, stdlib/gsql_shell.bas), called only by such a
 * library, as `_frame` is frame.bas's. Not a public builtin: what a program
 * reads a line with is `input()`.
 *
 * The editor and its history are the prompt's own (src/lineedit.c), reached
 * through hooks main.c sets, because lineedit.o is the CLI's and not in
 * libgbasic.a: an embedder that sets none gets a plain read. Included by
 * eval.c. */

static GbLineEditor cli_editor;
static char *cli_history_loaded;   /* the path whose history is in the editor */

void gb_set_line_editor(const GbLineEditor *editor) {
    if (editor) {
        cli_editor = *editor;
    } else {
        memset(&cli_editor, 0, sizeof cli_editor);
    }
}

/* a person at a terminal, as the prompt decides it: the editor needs a real
 * one both ways, and GBASIC_REPL_PROMPT=1 forces prompts (never editing) so
 * the prompting can be tested without a pseudo-terminal */
static int cli_editing(void) {
    return cli_editor.edit && isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
}

static int cli_interactive(void) {
    const char *force = getenv("GBASIC_REPL_PROMPT");
    return (isatty(STDIN_FILENO) && isatty(STDOUT_FILENO)) || (force && strcmp(force, "1") == 0);
}

/* _cli.read_line(prompt, history): the line without its newline (a CR before
 * it removed too), or unknown at end of input; a blank line is "". With an
 * editor, the line goes into the history kept at `history` ("" for none),
 * loaded the first time and saved after each line (but .quit, .exit, .q). */
static Value cli_read_line(Value prompt, Value history) {
    if (prompt.kind != VALUE_STRING || history.kind != VALUE_STRING) {
        value_free(prompt);
        value_free(history);
        raise_fmt(1003, "cli", "_cli.read_line expects a prompt and a history path, both text");
        return value_null();
    }
    char *line = NULL;
    if (cli_editing()) {
        const char *path = history.as.string;
        if (*path && (!cli_history_loaded || strcmp(cli_history_loaded, path) != 0) && cli_editor.history_load) {
            cli_editor.history_load(path);
            free(cli_history_loaded);
            cli_history_loaded = copy_string(path);
        }
        fflush(stdout);
        line = cli_editor.edit(prompt.as.string);
        /* not the line that ends a session, as the prompt keeps out `quit`:
           pressing Up and finding it under your finger is the one recall
           nobody wants */
        int ends = line && (strcmp(line, ".quit") == 0 || strcmp(line, ".exit") == 0 || strcmp(line, ".q") == 0);
        if (line && !ends && *path && cli_editor.history_add && cli_editor.history_save) {
            cli_editor.history_add(line);
            cli_editor.history_save(path);
        }
    } else {
        if (cli_interactive()) {
            fputs(prompt.as.string, stdout);
        }
        fflush(stdout);
        /* fgets a piece at a time, not getline, which Windows' C library lacks */
        size_t n = 0, cap = 256;
        line = malloc(cap);
        if (!line) {
            abort();
        }
        int got = 0;
        while (fgets(line + n, (int)(cap - n), stdin)) {
            got = 1;
            n += strlen(line + n);
            if (n > 0 && line[n - 1] == '\n') {
                break;
            }
            cap *= 2;
            char *grown = realloc(line, cap);
            if (!grown) {
                abort();
            }
            line = grown;
        }
        if (!got) {
            free(line);
            line = NULL;
        } else {
            while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
                line[--n] = '\0';
            }
        }
    }
    value_free(prompt);
    value_free(history);
    if (!line) {
        return value_unknown();
    }
    Value out = value_string(line);
    free(line);
    return out;
}

static Value cli_native_eval_call(AstExpr *expr) {
    size_t argc = expr->as.call.args.count;
    if (CALL_IS(expr, interactive) && argc == 0) {
        return value_bool(cli_interactive());
    }
    if (CALL_IS(expr, read_line) && argc == 2) {
        Value prompt = eval_expr(expr->as.call.args.items[0]);
        if (error_action_pending()) {
            value_free(prompt);
            return value_null();
        }
        Value history = eval_expr(expr->as.call.args.items[1]);
        if (error_action_pending()) {
            value_free(prompt);
            value_free(history);
            return value_null();
        }
        return cli_read_line(prompt, history);
    }
    char message[200];
    module_unknown_verb(message, sizeof message, "_cli", expr->as.call.name);
    raise_fmt(1003, "cli", "%s", message);
    return value_null();
}
