#ifndef GBASIC_EVAL_H
#define GBASIC_EVAL_H

#include <stdio.h>

#include "ast.h"

int eval_program(AstStmtList program);
void eval_set_source_path(const char *path);
/* `--full-trace`: list every frame inside a library rather than collapsing the
 * run to one line. Presentation only; `error.trace` carries every frame
 * regardless. */
void eval_set_full_trace(int on);
/* `--profile` (docs/profiler_design.md): count every statement's runs and every
 * function's calls, and sample where the time goes (GBASIC_PROFILE_HZ a second,
 * 0 for counts only). NULL reports to standard error, the first rows of each
 * table; a path receives every row. Answers NULL, or why GBASIC_PROFILE_HZ
 * cannot be used. eval_profile_report prints it, after the run's diagnostics,
 * and only in the process that asked. */
const char *eval_set_profile(const char *out_path);
void eval_profile_report(void);
/* Frames are omitted from the diagnostic message in JSON mode, so an editor's
 * `message` field keeps meaning one sentence. */
void eval_set_json_diagnostics(int on);
/* --check: eval_program registers declarations and imports loads, then
 * returns without running a statement. */
void eval_set_check_only(int on);

/* The file a child process re-execs to BE this program -- what `spawn` hands an
 * actor, and what `process.self` reports as the script. Defaults to the source
 * path; the prompt points it at its session cache, which is a real file holding
 * exactly what has been typed. Separate from the source path because that is
 * also the DIAGNOSTIC name and the base a relative `load` resolves against. */
void gb_set_reexec_path(const char *path);

/* Command-line arguments that follow the script path. When the program declares
 * a `program NAME(param)` block, its first parameter binds to these as a 0-based
 * array of strings. `items` must remain valid for the program's lifetime (argv
 * does). Call before eval_program; unset (count 0) if never called. */
void eval_set_program_args(char *const *items, size_t count);

/* THIS PROCESS'S OWN COMMAND LINE, for `process.info(pid).command` when the pid
 * is our own. Separate from eval_set_program_args, which is the PROGRAM's
 * arguments (what `args` holds): this is every word the operating system was
 * handed, argv[0] and any flags included. Called once from each entry point --
 * main() and gb_aot_main() -- and the array is not copied, since argv lives as
 * long as the process. Matthew ruled on 2026-12-15 that self is guaranteed on
 * every supported platform (docs/windows_port_status.md §50.6). */
void eval_set_process_command(int argc, char *const *argv);

/* True for a native module qualifier that a `load` must name before its
 * dispatch works (`sqlite`, `pg`, `xml`, ...), false for one that answers
 * without one (`money`, `process`, `timer`, ...). Used by --add-loads. */
int eval_module_needs_load(const char *name);

/* True for ANY qualifier the evaluator intercepts by string before user
 * function resolution -- including the ones that need no `load`. */
int eval_is_native_module(const char *name);

/* The capability surface (docs/library_trust_design.md §1.3), emitted by
 * `--capabilities` so a scanner elsewhere DERIVES the list rather than
 * hardcoding it. gb_capability_at walks it for tests/run_capabilities.sh. */
void gb_print_capabilities(FILE *out);
void gb_print_modules(FILE *out);
const char *gb_capability_at(size_t index, const char **caps);

/* Run this process as a spawned actor: register the program's top-level
 * definitions, adopt the inherited mailbox/control fds, and run `entry`
 * (docs/multiprocessing_design.md §3). Returns a process exit status. */
int eval_run_actor(AstStmtList program, const char *entry,
                   int inbox_fd, int self_fd, int control_fd);

#ifdef _WIN32
/* Windows names an inbox rather than handing it over: the spawned child
 * listens at the path its parent chose (src/actor.c). Set before
 * eval_run_actor, which then ignores inbox_fd and self_fd. */
void eval_set_actor_inbox_path(const char *path);
#endif

/* ---- REPL session -----------------------------------------------------------
 *
 * `eval_program` opens an environment, runs one root and releases everything.
 * A prompt needs the middle of that repeated: open once, run many chunks
 * against ONE environment, close once. The session OWNS every chunk's AST until
 * it closes (a function declared on one line is called on the next, and the
 * registration stores the AST node, not a copy), so the caller must NOT free a
 * chunk it has handed to gb_session_run.
 *
 * gb_session_run returns 0 when the chunk ran to the end, non-zero when it
 * raised, stopped or escaped a loop -- reported on stderr exactly as a script's
 * failure is. Either way the next chunk starts clean: a prompt whose next line
 * is dead because the previous one failed is not a prompt. */
void gb_session_open(void);
int  gb_session_run(AstStmtList chunk);
/* Whether the chunk just run ANSWERED rather than acted: a single expression
 * statement that produced a value, which the session printed. A call returning
 * `nothing` is not an answer and is not reported as one. */
/* Ask the chunk currently running to stop, as Ctrl-C does at a prompt. Safe to
 * call from a signal handler: it sets one flag, and the evaluator unwinds
 * through the ordinary raise path so locks are released and frames unwound. */
void gb_session_interrupt(void);
/* The kernel's wait between chunks (docs/kernel_design.md, increment 2). Once
 * deferred, a chunk that starts a server or timer returns at its end rather
 * than serving until the work runs out; gb_session_serve_until(fd) serves
 * until `fd` is readable or nothing is left (0), or a handler raised or
 * stopped (1, reported through the sink, the session going on). */
void gb_session_defer_loop(int on);
int  gb_session_loop_has_work(void);
int  gb_session_serve_until(int fd);
int  gb_session_echoed(void);
/* Whether the chunk just run ACTED: did something the session can still see
 * afterwards. A chunk that both acted and answered is part of the program --
 * `merely` is the load-bearing word in the resident program's rule, and only
 * the runtime can answer it. */
int  gb_session_acted(void);
int  gb_session_exit_code(void);
void gb_session_close(void);

/* The session's global names and their values, one per line -- the REPL's
 * `vars`. Rendered in display mode, so it cannot raise. */
void gb_session_list_vars(FILE *out);
/* The same, one call each: name, kind, and the text `print` shows (len bytes). */
void gb_session_each_var(void (*fn)(const char *name, const char *kind, const char *text, size_t len, void *ctx),
                         void *ctx);

/* The libraries the session's program loaded, as `load NAME from "PATH"`
 * lines usable from a file anywhere (a kernel's actor file). Malloc'd. */
char *gb_session_loads_source(void);

/* The stdlib directory that shipped with THIS binary, derived from
 * /proc/self/exe against the install layout (<prefix>/bin/gbasic beside
 * <prefix>/share/gbasic/stdlib), or NULL when there is none.
 *
 * Exists so an extracted tarball can be run where it was unpacked: the
 * compiled-in GBASIC_DEFAULT_STDLIB is an ABSOLUTE path, so without this a
 * relocated tree resolves no library at all. Consulted AFTER GBASIC_PATH and
 * BEFORE the compiled-in default -- a relocated copy must prefer the stdlib it
 * shipped with over a system install of a different version. */
const char *gb_exe_relative_stdlib(void);
/* Which gBASIC this is, for `runtime()` (book gap G36): set once by main(),
 * from the same version and revision `--version` prints. */
void gb_runtime_identity_set(const char *version, const char *revision);
const char *gb_runtime_version(void);
/* `gbasic --build`: every function registered, and every file loaded */
size_t eval_aot_functions(AstStmt ***out);
size_t eval_aot_file_count(void);
/* each `load NAME` the run resolved by searching: base directory, name, path */
size_t eval_aot_resolutions(const char *const **out);
/* called once --check's pass is done, with everything still loaded */
extern void (*eval_after_check)(AstStmtList *program);
const char *eval_aot_file_path(size_t i);
/* Where this process's stack starts, so a deep recursion can ask how much of
 * it is used rather than assume a size per frame: set once by main() from a
 * local of its own and the argument and environment strings above it (which
 * count against the stack limit too). Unset -- gBASIC embedded in another
 * program -- the measurement stands aside and the depth caps alone apply. */
void gb_stack_base_note(const void *local, char **argv, char **envp);

/* `gbasic --gsql-owner DB FD create|open`: the G-SQL owner process a client
 * starts (docs/gsql_owner_design.md §6), serving the SQL layer with this
 * interpreter as its host (docs/gsql_sql_design.md §2). Returns an exit
 * status. */
int gb_gsql_owner_main(int argc, char **argv);

/* The prompt's line editor, which a library gbasic runs as a command
 * (`gbasic --gsql`, its `_cli.read_line`) reads through: main.c sets it from
 * src/lineedit.c, which libgbasic.a does not hold, so an embedder that sets
 * none gets a plain read. */
typedef struct {
    char *(*edit)(const char *prompt);
    void (*history_add)(const char *line);
    void (*history_load)(const char *path);
    void (*history_save)(const char *path);
} GbLineEditor;
void gb_set_line_editor(const GbLineEditor *editor);

#endif
