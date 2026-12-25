//% flags -fexceptions
/* What is stored in front of an asm goto is read behind its label, though the way that falls
   through stores something else over it: a local kept in memory for a handler. */
#if defined(__aarch64__)
#define JUMP "b %l0"
#elif defined(__x86_64__)
#define JUMP "jmp %l0"
#endif

[[gnu::noinline]] static void may_throw(int v)
{
    if (v == 7)
        throw v;
}

/* the jump is taken: x is the product */
[[gnu::noinline]] static int jumps(int a, int b)
{
    int x = a;
    try {
        may_throw(a);
        x = a * b;
#ifdef JUMP
        asm goto(JUMP : : : "memory" : out);
        x = a + b;
    out:
#endif
        may_throw(b);
    } catch (int) {
        return -x;
    }
    return x;
}

/* it is not: x is the sum */
[[gnu::noinline]] static int falls_through(int a, int b)
{
    int x = a;
    try {
        may_throw(a);
        x = a * b;
#ifdef JUMP
        asm goto("" : : : "memory" : out);
#endif
        x = a + b;
#ifdef JUMP
    out:
#endif
        may_throw(b);
    } catch (int) {
        return -x;
    }
    return x;
}

/* both ways lead to one place */
[[gnu::noinline]] static unsigned joined(int a, int b, unsigned u)
{
    unsigned kept = u;
    if (a < b) {
        kept ^= static_cast<unsigned>(b) * 3;
#ifdef JUMP
        asm goto(JUMP : : : "memory" : out);
        kept ^= 0xff00;
    out:;
#endif
    }
    try {
        may_throw(b);
    } catch (int) {
        return ~kept;
    }
    return kept + static_cast<unsigned>(a);
}

int main()
{
    if (jumps(3, 5) != 15 || jumps(3, 7) != -21 || jumps(7, 3) != -7)
        return 1;
    if (falls_through(3, 5) != 8 || falls_through(3, 7) != -10)
        return 2;
    if (joined(1, 5, 7) != (7u ^ 15u) + 1 || joined(1, 7, 7) != ~(7u ^ 21u) ||
        joined(5, 1, 7) != 12)
        return 3;
    return 0;
}
