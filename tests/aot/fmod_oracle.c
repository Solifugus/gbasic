/* tests/run_aot.sh's glibc tier: gb_fmod (include/gb_fmod.h) held to libm's
 * fmod, bit for bit, over edge values and two million random pairs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "gb_fmod.h"
static double pick(uint64_t *s) {
    *s ^= *s << 13; *s ^= *s >> 7; *s ^= *s << 17;
    double v; uint64_t b = *s; memcpy(&v, &b, 8); return v;
}
int main(void) {
    double edge[] = { 0.0, -0.0, 1.0, -1.0, 0.5, 3.0, -7.25, 1e308, -1e-308, 5e-324, INFINITY, -INFINITY, NAN, 1e16, 123456789.125, 0.1 };
    size_t n = sizeof edge / sizeof edge[0], bad = 0, done = 0;
    uint64_t s = 88172645463325252ULL;
    for (size_t i = 0; i < n; i++) for (size_t j = 0; j < n; j++) {
        double a = fmod(edge[i], edge[j]), b = gb_fmod(edge[i], edge[j]); done++;
        if (memcmp(&a, &b, 8) != 0 && !(isnan(a) && isnan(b))) { bad++; if (bad < 5) printf("%g %g: %a %a\n", edge[i], edge[j], a, b); }
    }
    for (int k = 0; k < 2000000; k++) {
        double x = pick(&s), y = pick(&s); if (k % 3 == 0) y = (double)(int)(pick(&s) == pick(&s)) + ((k % 7) + 1) * 0.37;
        double a = fmod(x, y), b = gb_fmod(x, y); done++;
        if (memcmp(&a, &b, 8) != 0 && !(isnan(a) && isnan(b))) { bad++; if (bad < 5) printf("%a %a: %a %a\n", x, y, a, b); }
    }
    printf("%zu compared, %zu differ\n", done, bad);
    return bad != 0;
}
