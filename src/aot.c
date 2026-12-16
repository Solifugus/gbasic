/* A BUILT PROGRAM'S RUNTIME (include/gb_aot.h, docs/aot_design.md): its
 * main, the source files it carries, and each compiled body bound to the
 * nodes of this process's parse on its first call. No LLVM here: the bodies
 * were compiled by `gbasic --build`, and this file only finds them. */
#include "gb_aot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diagnostics.h"
#include "eval.h"
#include "gbasic.h"
#include "platform.h"

static const GbAotImage *aot_image;
/* what a slot holds once its list is to be interpreted */
static char aot_interpreted;

int gb_aot_active(void) {
    return aot_image != NULL;
}

char *gb_aot_source(const char *path) {
    if (!aot_image) {
        return NULL;
    }
    for (size_t i = 0; i < aot_image->file_count; i++) {
        const GbAotFile *f = &aot_image->files[i];
        if (strcmp(f->path, path) == 0) {
            char *text = malloc(f->length + 1);
            if (!text) {
                abort();
            }
            memcpy(text, f->bytes, f->length);
            text[f->length] = '\0';
            return text;
        }
    }
    return NULL;
}

const char *gb_aot_resolved(const char *base, const char *name) {
    if (!aot_image) {
        return NULL;
    }
    for (size_t i = 0; i < aot_image->resolution_count; i++) {
        const GbAotResolution *r = &aot_image->resolutions[i];
        if (strcmp(r->base, base) == 0 && strcmp(r->name, name) == 0) {
            return r->path;
        }
    }
    return NULL;
}

const char *gb_aot_build_dir(void) {
    return aot_image && aot_image->build_dir ? aot_image->build_dir : ".";
}

/* BY THE FILE, NOT THE SPELLING: a program asks for join_path(here(), ...)
 * (absolute), a library for a path relative to the build's directory, either
 * with `./` or `..` in it; both sides are made absolute against the build's
 * directory and normalized before they are compared */
char *gb_aot_data(const char *path, long *size) {
    if (!aot_image) {
        return NULL;
    }
    char *want = gb_path_normal_absolute(gb_aot_build_dir(), path);
    for (size_t i = 0; i < aot_image->file_count; i++) {
        const GbAotFile *f = &aot_image->files[i];
        char *have = gb_path_normal_absolute(gb_aot_build_dir(), f->path);
        int same = strcmp(have, want) == 0;
        free(have);
        if (same) {
            free(want);
            char *bytes = malloc(f->length + 1);
            if (!bytes) {
                abort();
            }
            memcpy(bytes, f->bytes, f->length);
            bytes[f->length] = '\0';
            *size = (long)f->length;
            return bytes;
        }
    }
    free(want);
    return NULL;
}

/* This process's segment for the build's segment `b`: the first parse of the
 * same text that made as many nodes, or -1 when there is none (yet). */
static long aot_segment_here(unsigned b) {
    if (b >= aot_image->segment_count) {
        return -1;
    }
    const GbAotSegment *s = &aot_image->segments[b];
    for (size_t r = 0; r < ast_segment_count(); r++) {
        if (ast_segment_hash((unsigned)r) == s->hash) {
            return ast_segment_nodes((unsigned)r) == s->nodes ? (long)r : -1;
        }
    }
    return -1;
}

/* the build's segment for this process's segment `r`, or -1 */
static long aot_segment_built(unsigned r) {
    unsigned long long h = ast_segment_hash(r);
    for (size_t b = 0; b < aot_image->segment_count; b++) {
        if (aot_image->segments[b].hash == h) {
            return aot_segment_here((unsigned)b) == (long)r ? (long)b : -1;
        }
    }
    return -1;
}

static void **aot_kept;
static size_t aot_kept_count;

static void aot_free_kept(void) {
    for (size_t i = 0; i < aot_kept_count; i++) {
        free(aot_kept[i]);
    }
    free(aot_kept);
    aot_kept = NULL;
    aot_kept_count = 0;
}

static int aot_bind(const GbAotBody *body, AstStmt *fn, AstStmtList *list) {
    const char **keys = NULL;
    size_t moving = 0, held = 0;
    if (fn && gbrt_slots_allowed()) {
        held = gbrt_slot_names(fn, &keys, &moving);
    }
    if (held != body->held) {
        free(keys);
        return 0;
    }
    GbLayout layout;
    gbrt_layout(&layout);
    for (size_t i = 0; i < body->ref_count; i++) {
        const GbAotRef *r = &body->refs[i];
        void *p = NULL;
        switch (r->kind) {
        case GB_AOT_NODE: {
            long here = aot_segment_here(r->seg);
            char *node = here < 0 ? NULL : ast_segment_node((unsigned)here, r->ord);
            if (!node) {
                free(keys);
                return 0;
            }
            p = node + r->off;
            break;
        }
        case GB_AOT_KEYS:
            if (!keys) {
                return 0;
            }
            p = (char *)keys + r->off;
            break;
        case GB_AOT_RUNTIME: {
            /* as jit_aot_address lists them */
            void *runtime[] = { layout.line, layout.column, layout.error_generation,
                                layout.raise_in_flight, layout.runtime_stopped,
                                layout.watcher_count, gbrt_error_generation() };
            if (r->ord >= sizeof runtime / sizeof runtime[0]) {
                free(keys);
                return 0;
            }
            p = runtime[r->ord];
            break;
        }
        case GB_AOT_TOP:
            p = list;
            break;
        default:
            free(keys);
            return 0;
        }
        body->table[i] = p;
    }
    /* the held names are read by the compiled code for the process's life,
     * and freed at its end, as src/jit.c frees the JIT's */
    if (keys) {
        void **grown = realloc(aot_kept, sizeof *grown * (aot_kept_count + 1));
        if (!grown) {
            abort();
        }
        aot_kept = grown;
        aot_kept[aot_kept_count++] = (void *)keys;
        if (aot_kept_count == 1) {
            atexit(aot_free_kept);
        }
    }
    return 1;
}

/* A BODY THAT RUNS INTERPRETED in a built program: said under
 * GBASIC_AOT_DEBUG, and under GBASIC_AOT_STRICT the program ends at once
 * (status 70), so a gate (tests/run_aot.sh) cannot pass on a fallback. */
static void aot_fallback(const char *name, int line) {
    const char *strict = getenv("GBASIC_AOT_STRICT");
    if (strict && *strict && strcmp(strict, "0") != 0) {
        fflush(stdout);
        fprintf(stderr, "aot: %s (line %d) has no compiled code and would run interpreted\n",
                name ? name : "a function", line);
        exit(70);
    }
    if (getenv("GBASIC_AOT_DEBUG")) {
        fprintf(stderr, "aot: %s (line %d): no compiled code, interpreted\n",
                name ? name : "a function", line);
    }
}

uintptr_t gb_aot_entry(AstStmt *fn, AstStmtList *list, void **slot) {
    if (*slot) {
        return *slot == (void *)&aot_interpreted ? 0 : (uintptr_t)*slot;
    }
    *slot = &aot_interpreted;
    unsigned seg = 0, ord = 0;
    size_t off = 0;
    int top = 0;
    if (!ast_locate(list, &seg, &ord, &off)) {
        top = 1;
    }
    long built = top ? -1 : aot_segment_built(seg);
    for (size_t i = 0; i < aot_image->body_count; i++) {
        const GbAotBody *b = &aot_image->bodies[i];
        if (!b->entry) {
            continue;
        }
        if (top ? !b->top : (b->top || (long)b->seg != built || b->ord != ord || b->off != off)) {
            continue;
        }
        if (!aot_bind(b, fn, list)) {
            aot_fallback(b->name, fn ? fn->line : 0);
            return 0;
        }
        if (getenv("GBASIC_AOT_DEBUG")) {
            fprintf(stderr, "aot: %s: compiled\n", b->name);
        }
        *slot = (void *)(uintptr_t)b->entry;
        return (uintptr_t)b->entry;
    }
    aot_fallback(fn ? fn->as.function.name : "the program", fn ? fn->line : 0);
    return 0;
}

/* set, and neither empty nor "0" */
static int aot_env_on(const char *name) {
    const char *v = getenv(name);
    return v && *v && strcmp(v, "0") != 0;
}

int parse_source(const char *source, AstStmtList *out_program);
void parse_set_source_path(const char *path);

/* `--actor ENTRY PATH --actor-inbox N --actor-self N --actor-control N`, as
 * gbasic's own (src/main.c run_actor_mode): spawn starts this executable
 * again, and the actor runs the carried text, its bodies compiled too. */
static int aot_actor(int argc, char **argv) {
    const char *entry = argv[2];
    const char *prog_path = argv[3];
    int inbox_fd = -1, self_fd = -1, control_fd = -1;
    for (int i = 4; i + 1 < argc; i += 2) {
#ifdef _WIN32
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
    char *source = gb_aot_source(prog_path);
    if (!source) {
        fprintf(stderr, "actor: %s is not in this program\n", prog_path);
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

static void aot_drain(gb_diagnostics *diags, int json) {
    for (size_t i = 0; i < gb_diagnostics_count(diags); i++) {
        if (json) {
            gb_diag_write_json(stderr, gb_diagnostics_at(diags, i));
        } else {
            gb_diag_format(stderr, gb_diagnostics_at(diags, i));
        }
    }
}

int gb_aot_main(const GbAotImage *image, int argc, char **argv) {
#ifndef _WIN32   /* Windows' stdlib.h declares it, as *__p__environ() */
    extern char **environ;
#endif
    char stack_mark = 0;
    gb_stack_base_note(&stack_mark, argv, environ);
    gb_stdio_binary();
    gb_pipe_guard_install();
    int internal = argc >= 2 && strcmp(argv[0], GB_AOT_INTERNAL_ARGV0) == 0;
    if (internal && strcmp(argv[1], "--gsql-owner") == 0) {
        return gb_gsql_owner_main(argc - 2, argv + 2);
    }
    aot_image = image;
    ast_record_nodes(1);
    gb_runtime_identity_set(image->version, image->revision);
    if (internal && argc >= 4 && strcmp(argv[1], "--actor") == 0) {
        return aot_actor(argc, argv);
    }
    /* what gbasic's flags set, from the environment (include/gb_aot.h) */
    int json = aot_env_on("GBASIC_JSON_DIAGNOSTICS");
    if (aot_env_on("GBASIC_LINE_BUFFERED")) {
        gb_stdout_line_buffered();
    }
    if (aot_env_on("GBASIC_FULL_TRACE")) {
        eval_set_full_trace(1);
    }
    char *source = gb_aot_source(image->main_path);
    if (!source) {
        fprintf(stderr, "%s: the program's text is missing\n", argv[0]);
        return 2;
    }
    gb_diagnostics diags;
    gb_diagnostics_init(&diags);
    AstStmtList program = ast_stmt_list_empty();
    if (gb_parse(source, image->main_path, &program, &diags) != 0) {
        aot_drain(&diags, json);
        gb_diagnostics_free(&diags);
        ast_free_program(program);
        free(source);
        return 1;
    }
    eval_set_source_path(image->main_path);
    eval_set_program_args(argv + 1, (size_t)(argc - 1));
    /* and the whole command line, for process.info's own-pid answer: a built
     * program has its own entry point, so it must say this itself */
    eval_set_process_command(argc, argv);
    eval_set_json_diagnostics(json);
    gb_set_active_sink(&diags);
    int status = eval_program(program);
    gb_set_active_sink(NULL);
    aot_drain(&diags, json);
    gb_diagnostics_free(&diags);
    ast_free_program(program);
    free(source);
    return status;
}
