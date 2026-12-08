/* -gdwarf-3: a constant has no location list entry.
 *
 * Why: DW_OP_stack_value is DWARF 4's, and without it the number would be read as the
 * variable's address (PLAN-debuginfo D5d).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -gdwarf-3
 * MATCH: f: \.section\t\.debug_loc,
 * NO-MATCH: f: \.byte\t17, 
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
