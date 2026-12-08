/* -g: each line's row stays on its own instruction when a branch reads a compare's flags across
 * the additions after it.
 *
 * Why: the compare's setcc record is then deleted (arch/x64/vir/folds.cpp, x64_vir_condition_lower)
 * and the additions move down one record; the line rows were not moved with them, so the row of
 * line 6 marked the instruction of line 7 and so on (wrong stepping and breakpoints).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -g
 * MATCH: f: \.loc\t0 19 \d+\n(?:\.Ldbg_\w+:\n)*\tleaq\t3\(%rdx\)
 * MATCH: f: \.loc\t0 20 \d+\n(?:\.Ldbg_\w+:\n)*\tleaq\t5\(%rcx\)
 * MATCH: f: \.loc\t0 21 \d+\n(?:\.Ldbg_\w+:\n)*\tleaq\t\(%rdi,%rdx,1\)
 */
long f(const unsigned char *s, const unsigned char *m, long a, long b, long *o)
{
    long r = 0;
    for (;;) {
        int eq = *s == *m;
        a += 3;
        b += 5;
        s += a;
        m += b;
        if (!eq)
            break;
        r = a + b;
        if (r > 100)
            break;
    }
    o[0] = a;
    return r;
}
