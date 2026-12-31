/* gridcore present: fixed lists that are full (gap-patterns.md G2: a full list
 * dropped entries without a word: the interface rectangles, a frame's effects).
 * Each drop site calls pr_cap_full with the list's name; the first drop of
 * each name prints one line "capacity: NAME full" (stderr), and the counts can
 * be read back. No heap. */
#ifndef PR_CAP_H
#define PR_CAP_H

void pr_cap_full(const char *name);

#endif
