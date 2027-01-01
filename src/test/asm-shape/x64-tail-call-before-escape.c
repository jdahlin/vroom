/* A call in front of everything that lets a slot's address out is a jump, whatever the function does on its other ways
 * (virbuild_tail_call_reason, LLVM's TailCallElim).
 *
 * Why: one escape anywhere made every call of the function a call.  CPython's json encoder asks on one way how deep the
 * stack is, and returned through itself from each integer and string it wrote on the others.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: fast: jmp\twork
 * MATCH: nested: jmp\twork
 *
 * keep, never: the callee may know the address, by a way that joins, by an earlier round of the loop, or the frame's own
 * NO-MATCH: joined: jmp\twork
 * NO-MATCH: again: jmp\twork
 * NO-MATCH: framed: jmp\twork
 */
int work(long);
int parse(const char *, long *);
int deep(long);
void keep(void *);

int fast(const char *text, long n)
{
    if (text) {
        long parsed;
        if (parse(text, &parsed))
            return -1;
        return work(parsed);
    }
    return work(n);
}
int nested(long n, char *limit)
{
    if (n < 10)
        return work(n);
    if ((char *)__builtin_frame_address(0) < limit)
        return -1;
    int r = deep(n);
    limit[0]--;
    return r;
}
int joined(const char *text, long n)
{
    long kept = n;
    if (text)
        keep(&kept);
    return work(n);
}
int again(long n)
{
    long kept = n;
    for (;;) {
        if (deep(n) == 3)
            return work(n);
        keep(&kept);
    }
}
int framed(long n)
{
    keep(__builtin_frame_address(0));
    return work(n);
}
