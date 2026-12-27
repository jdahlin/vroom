//% flags -fexceptions
/* The outputs of an asm goto are read where it falls through and at each of its two labels, "+&r"
   operands among them, beside locals that a handler keeps in memory. */
#if defined(__aarch64__) || defined(__x86_64__)

[[gnu::noinline]] static void may_throw(int v)
{
    if (v == 7)
        throw v;
}

/* made = way + 40, kept += 5; then the way: 0 falls through, 1 first, 2 second */
#if defined(__aarch64__)
#define GO(made, kept, way)                                                    \
    __asm__ goto("add %w[m], %w[w], #40\n\tadd %w[k], %w[k], #5\n\t"           \
                 "cmp %w[w], #1\n\tb.eq %l[first]\n\tb.gt %l[second]"          \
                 : [m] "=&r"(made), [k] "+&r"(kept)                            \
                 : [w] "r"(way)                                                \
                 : "cc", "memory"                                              \
                 : first, second)
#else
#define GO(made, kept, way)                                                    \
    __asm__ goto("leal 40(%q[w]), %k[m]\n\taddl $5, %k[k]\n\t"                 \
                 "cmpl $1, %k[w]\n\tje %l[first]\n\tjg %l[second]"             \
                 : [m] "=&r"(made), [k] "+&r"(kept)                            \
                 : [w] "r"(way)                                                \
                 : "cc", "memory"                                              \
                 : first, second)
#endif

/* the outputs live in registers */
[[gnu::noinline]] static int in_registers(int way, int kept)
{
    int made = 0;

    GO(made, kept, way);
    return made * 1000 + kept;
first:
    return made * 1000 + kept * 2;
second:
    return made * 1000 + kept * 3;
}

/* in memory for the handler, stored in front of the asm and behind it on each way */
[[gnu::noinline]] static int for_a_handler(int way, int kept, int last)
{
    int made = 1, seen = 10;

    try {
        may_throw(kept);
        made = kept * 2;
        seen = kept + 100;
        GO(made, kept, way);
        seen = kept + 200;
        may_throw(last);
        return seen * 1000 + made;
    first:
        may_throw(last);
        seen += 1;
        may_throw(last + 1);
        return seen * 1000 + made;
    second:
        made += seen;
        may_throw(last);
    } catch (int) {
        return -(seen * 1000 + made + kept);
    }
    return seen * 1000 + made + kept;
}

/* two ways lead to one place, the outputs and a value of before with them */
[[gnu::noinline]] static int joined(int way, int kept, int before)
{
    int made = 3;

    before ^= kept;
    GO(made, kept, way);
    before ^= 0xff;
first:
second:
    return before * 10000 + made * 100 + kept;
}

int main()
{
    if (in_registers(0, 2) != 40007 || in_registers(1, 2) != 41014 ||
        in_registers(2, 2) != 42021)
        return 1;
    if (for_a_handler(0, 2, 1) != 207040 || for_a_handler(1, 2, 1) != 103041 ||
        for_a_handler(2, 2, 1) != 102000 + 42 + 102 + 7)
        return 2;
    if (for_a_handler(0, 2, 7) != -(207000 + 40 + 7) ||
        for_a_handler(1, 2, 7) != -(102000 + 41 + 7) ||
        for_a_handler(1, 2, 6) != -(103000 + 41 + 7) ||
        for_a_handler(2, 2, 7) != -(102000 + 42 + 102 + 7))
        return 3;
    if (for_a_handler(0, 7, 1) != -(10000 + 1 + 7))
        return 4;
    if (joined(0, 2, 4) != (6 ^ 0xff) * 10000 + 4007 ||
        joined(1, 2, 4) != 64107 || joined(2, 2, 4) != 64207)
        return 5;
    return 0;
}
#else
int main()
{
}
#endif
