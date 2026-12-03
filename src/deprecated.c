/* The deprecated names (include/deprecated.h): one list, read by a run's
 * calls (warning 2130), by --check's scan, and by --doc. */
#include "deprecated.h"

#include <stdlib.h>
#include <string.h>

/* THE LIST. Empty for 1.0. An entry is added only when a name is due to go
 * in 2.0, with docs/reference.md's "Deprecated" section in the same commit. */
static const GbDeprecated builtin_list[] = {
    { NULL, NULL, 0 }
};

#define TEST_MAX 16

static GbDeprecated test_list[TEST_MAX];
static char *test_text = NULL;
static int test_count = 0;
static int scan_on = 0;

int gb_deprecated_count = -1;

static void deprecated_load(void) {
    int n = 0;
    while (builtin_list[n].name) {
        n++;
    }
    const char *env = getenv("GBASIC_TEST_DEPRECATE");
    if (env && *env && !test_text) {
        size_t n_env = strlen(env) + 1;
        test_text = malloc(n_env);
        if (!test_text) {
            abort();
        }
        memcpy(test_text, env, n_env);
        char *p = test_text;
        while (p && *p && test_count < TEST_MAX) {
            char *comma = strchr(p, ',');
            if (comma) {
                *comma = '\0';
            }
            char *sep = strpbrk(p, "=~");
            if (sep && sep > p && sep[1]) {
                test_list[test_count].certain = *sep == '=';
                *sep = '\0';
                test_list[test_count].name = p;
                test_list[test_count].replacement = sep + 1;
                test_count++;
            }
            p = comma ? comma + 1 : NULL;
        }
    }
    gb_deprecated_count = n + test_count;
}

const GbDeprecated *gb_deprecated_at(int i) {
    if (gb_deprecated_count < 0) {
        deprecated_load();
    }
    if (i < 0 || i >= gb_deprecated_count) {
        return NULL;
    }
    int builtin = gb_deprecated_count - test_count;
    return i < builtin ? &builtin_list[i] : &test_list[i - builtin];
}

const GbDeprecated *gb_deprecated_find(const char *name, size_t len) {
    const GbDeprecated *d;
    for (int i = 0; (d = gb_deprecated_at(i)) != NULL; i++) {
        if (strlen(d->name) == len && memcmp(d->name, name, len) == 0) {
            return d;
        }
    }
    return NULL;
}

void gb_deprecated_set_scan(int on) {
    scan_on = on;
}

int gb_deprecated_scan(void) {
    return scan_on;
}
