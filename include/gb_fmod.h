#ifndef GB_FMOD_H
#define GB_FMOD_H

/* fmod WITHOUT libm's fmod (docs/aot_design.md §6). glibc 2.38 gave fmod a
 * new symbol version, and an unversioned reference binds to the newest one
 * on the machine that LINKS: a program `gbasic --build` linked on a newer
 * system needed GLIBC_2.38 for this one symbol (measured: ubuntu:22.04
 * refused it, nothing else did) even when the runtime was compiled on an
 * older one. remainder() has had one version since glibc 2.2.5.
 *
 * Exact, as fmod is: remainder's result r is exact and |r| <= |y|/2; when its
 * sign is not x's, fmod is r + copysign(y, x), a value of magnitude
 * |y| - |r| that fmod's definition makes representable, so the rounded sum
 * is it. tests/run_aot.sh holds it to libm's fmod over random and edge
 * values. */
#include <math.h>

static inline double gb_fmod(double x, double y) {
    double r = remainder(x, y);
    if (r != 0.0 && signbit(r) != signbit(x)) {
        r += copysign(y, x);
    }
    if (r == 0.0) {
        r = copysign(0.0, x);
    }
    return r;
}

#endif
