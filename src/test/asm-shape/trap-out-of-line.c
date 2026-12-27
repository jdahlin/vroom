/* The trap of a failed check stands behind the rest of the function, and a check already made is
 * not made again.
 *
 * Why: `if (i >= n) __builtin_trap();` had the trap in its place, so that each check that held was
 * a taken jump over it.  In Skia's SkPathIter::next, a switch between the bounds checks of
 * libc++'s spans, those jumps filled the history that the switch's indirect jump is predicted
 * from: four times clang's mispredictions, and 40 % more cycles.  cold-blocks marks what only traps,
 * the layout puts it last.
 *
 * TARGET: x86_64-linux-gnu
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * MATCH: checked: ret(.|\n)*(ud2|brk)
 * NO-MATCH: checked: jmp|jb|b\.lo
 * MATCH: in_loop: ret(.|\n)*(ud2|brk)
 * MATCH: reports: ret(.|\n)*fatal(.|\n)*(ud2|brk)
 * NO-MATCH: reports: rbx|rbp|x19
 * NO-MATCH: twice: ud2|brk
 */
void fatal(int) __attribute__((noreturn));

int checked(const int *p, unsigned long i, unsigned long n)
{
    if (i >= n)
        __builtin_trap();
    return p[i];
}
int in_loop(const int *p, unsigned long i, unsigned long n)
{
    int sum = 0;

    for (; i; i--) {
        if (i >= n)
            __builtin_trap();
        sum += p[i];
    }
    return sum;
}
int reports(const int *p, unsigned long i, unsigned long n)
{
    if (i >= n)
        fatal(3);
    return p[i];
}
int twice(const int *p, unsigned long i, unsigned long n)
{
    if (i >= n)
        return 0;
    if (i >= n)
        __builtin_trap();
    return p[i];
}
