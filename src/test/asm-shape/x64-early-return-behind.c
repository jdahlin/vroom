/* A way that had nothing to do and returns a constant stands behind the code that has the frame, and runs without it.
 *
 * Why: what needs no frame stood in front of the prologue, whatever the branches said, so the usual way jumped over
 * each early return.  CPython's json benchmark took a tenth more conditional jumps than GCC's build of it.
 *
 * change: a return of a number, of an address; the caller's rows are back for it
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * FLAGS: -fasynchronous-unwind-tables
 * MATCH: copy: \tje\t(.|\n)*remember_state\n\tpushq(.|\n)*call(.|\n)*popq(.|\n)*retq(.|\n)*restore_state\n(.|\n)*retq
 * NO-MATCH: copy: retq(.|\n)*\tpushq
 * NO-MATCH: copy: restore_state(.|\n)*popq
 * MATCH: make: \tje\t(.|\n)*\tpushq(.|\n)*call(.|\n)*retq(.|\n)*retq
 * NO-MATCH: make: retq(.|\n)*\tpushq
 *
 * MATCH: sum: \tjle\t(.|\n)*\tpushq(.|\n)*call(.|\n)*retq(.|\n)*retq
 * NO-MATCH: sum: retq(.|\n)*\tpushq
 *
 * keep: every return is a constant, which says nothing of the ways; a way that stores has done something
 * MATCH: answer: retq(.|\n)*call
 * MATCH: put: retq(.|\n)*call
 */
extern char small[][32];
void *allocate(long);
void note(const void *);
long copy(char *to, const char *from, long n)
{
    if (n == 0)
        return 0;
    note(to);
    note(from);
    return n + to[0];
}
void *make(long n, unsigned size)
{
    if (n == 0)
        return small[7];
    void *p = allocate(n * size);
    note(p);
    return p;
}
int answer(long n)
{
    if (n == 0)
        return 1;
    note(0);
    note(small);
    return 2;
}
long put(long *to, long n)
{
    if (n == 0) {
        *to = 5;
        return 0;
    }
    note(to);
    note(small);
    return *to + n;
}
/* the optimizer has the return behind the loop already: it stays there */
long sum(const long *p, long n)
{
    long s = 0;
    for (long i = 0; i < n; i++) {
        note(p + i);
        s += p[i];
    }
    return s;
}
