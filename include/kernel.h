#ifndef GBASIC_KERNEL_H
#define GBASIC_KERNEL_H

/* `gbasic --kernel` (src/kernel.c, docs/kernel_design.md): the prompt's
 * session as a protocol, newline-delimited JSON requests on stdin and replies
 * on stdout, for a notebook that runs one section at a time. Returns the
 * process exit status: 0, or what a chunk's `exit(n)` asked for. */
int kernel_main(void);

#endif
