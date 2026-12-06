#ifndef GB_AOT_IMAGE_H
#define GB_AOT_IMAGE_H

/* WHAT A BUILT PROGRAM CARRIES (include/gb_aot.h, docs/aot_design.md): the
 * tables `gbasic --build` writes into the C file it compiles beside the
 * bodies. Self-contained -- nothing but <stddef.h> -- because its text is
 * copied into that file (src/main.c), so building needs no gBASIC headers
 * installed: only the C compiler and libgbasic.a. */

#include <stddef.h>

enum {
    GB_AOT_NODE,        /* a node (or a field inside one) of a segment */
    GB_AOT_KEYS,        /* the body's held names, `off` bytes in */
    GB_AOT_RUNTIME,     /* a counter of the runtime's: GbLayout's pointer `ord` */
    GB_AOT_TOP          /* the top-level list the run passes (no program block) */
};

typedef struct {
    unsigned kind;
    unsigned seg;
    unsigned ord;
    size_t off;
} GbAotRef;

/* A compiled body, found by where its list is: (seg, ord, off) of the list
 * inside its node, or `top` for the file's own top level. */
typedef struct {
    const char *name;
    unsigned seg;
    unsigned ord;
    size_t off;
    int top;
    void (*entry)(void *);
    void **table;
    const GbAotRef *refs;
    size_t ref_count;
    size_t held;          /* the held names the build counted */
} GbAotBody;

/* A parse the build made, by its text's hash and its count of nodes. */
typedef struct {
    unsigned long long hash;
    size_t nodes;
} GbAotSegment;

/* A file the program read as source: its path as the build resolved it. */
typedef struct {
    const char *path;
    const unsigned char *bytes;
    size_t length;
} GbAotFile;

/* Where a `load NAME` from a file in `base` was found. */
typedef struct {
    const char *base;
    const char *name;
    const char *path;
} GbAotResolution;

typedef struct {
    const char *version;          /* the gbasic it was built by, whose runtime it links */
    const char *revision;
    const char *main_path;
    const GbAotFile *files;
    size_t file_count;
    const GbAotSegment *segments;
    size_t segment_count;
    const GbAotBody *bodies;
    size_t body_count;
    const GbAotResolution *resolutions;
    size_t resolution_count;
    const char *build_dir;        /* the working directory the build ran in */
} GbAotImage;

int gb_aot_main(const GbAotImage *image, int argc, char **argv);

#endif
