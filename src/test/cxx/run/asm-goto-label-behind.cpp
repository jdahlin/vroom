/* An asm goto whose label stands directly behind it: the way that jumps and the way that falls
   through meet there, each through a block of its own. */
#if defined(__aarch64__)
#define JUMP "b %l0"
#elif defined(__x86_64__)
#define JUMP "jmp %l0"
#endif

#ifdef JUMP
[[gnu::noinline]] static int jumps(int x)
{
    asm goto(JUMP : : : : out);
out:
    return x + 1;
}

[[gnu::noinline]] static int falls_through(int x)
{
    asm goto("" : : : : out);
out:
    return x + 2;
}

/* two labels at one place */
[[gnu::noinline]] static int two_labels(int x)
{
    asm goto(JUMP : : : : other, out);
other:
out:
    return x + 3;
}

/* the join of an if, and the head of a loop, directly behind it */
[[gnu::noinline]] static int in_if(int x)
{
    if (x > 3)
        asm goto(JUMP : : : : out);
out:
    return x + 4;
}

[[gnu::noinline]] static int in_front_of_loop(int x)
{
    int sum = 0;
    asm goto("" : : : : out);
    while (x > 0) {
        sum += x--;
        asm goto(JUMP : : : : next);
    next:;
    }
out:
    return sum;
}

int main()
{
    if (jumps(1) != 2)
        return 1;
    if (falls_through(1) != 3)
        return 2;
    if (two_labels(1) != 4)
        return 3;
    if (in_if(1) != 5 || in_if(5) != 9)
        return 4;
    if (in_front_of_loop(4) != 10)
        return 5;
}
#else
int main()
{
}
#endif
