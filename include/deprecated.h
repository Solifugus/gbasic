#ifndef GBASIC_DEPRECATED_H
#define GBASIC_DEPRECATED_H

#include <stddef.h>

/* WHAT 1.x KEEPS AND 2.0 TAKES AWAY (docs/compatibility_1_0.md §6 question
 * 3, ruled 2026-12-02): a name that still works, warns 2130 once a site and
 * names what to write instead. Every 1.x release stays backward compatible,
 * so nothing is removed before 2.0, and Matthew hopes the list stays empty;
 * the mechanism is built before 1.0 so it is there the first day it is
 * wanted. docs/reference.md's "Deprecated" section lists the same names
 * (tests/run_deprecated.sh holds the two to each other). */
typedef struct {
    const char *name;         /* as a program writes it: `mid`, `csv.parse` */
    const char *replacement;  /* what to write instead */
    int certain;              /* a rename taking the same arguments, so
                                 --check may offer the replacement as a fix */
} GbDeprecated;

/* How many there are, or -1 before the list is read: a call site asks
 * `gb_deprecated_count != 0` before anything else, so a build with none pays
 * one comparison a call. */
extern int gb_deprecated_count;

/* The entry for a call written `name` (len bytes, qualified or not), or NULL.
 * The first call reads GBASIC_TEST_DEPRECATE, which adds entries for the
 * tests while the list is empty: "old=new" a certain rename, "old~new" one
 * with only advice, several separated by commas. */
const GbDeprecated *gb_deprecated_find(const char *name, size_t len);

/* Entry i of the whole list (the built-in ones, then the test's), for
 * `gbasic --doc deprecated`; NULL past the end. */
const GbDeprecated *gb_deprecated_at(int i);

/* --check's scan (src/frontend.c) reports each deprecated call in a file it
 * reads, with its fix; a run warns at the call instead. Set by main. */
void gb_deprecated_set_scan(int on);
int  gb_deprecated_scan(void);

#endif
