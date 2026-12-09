/* cxx-run-flags: -ftrivial-auto-var-init=zero */
/* cxx-run-vflags: -fvir-cxx=only -fvir-verify */
/* locals without an initializer start as zeros, on arm64 too */
extern "C" int printf(const char *, ...);

[[gnu::noinline]] static void use(void *p)
{
    asm volatile("" : : "r"(p) : "memory");
}

[[gnu::noinline]] static void dirty()
{
    volatile unsigned char s[512];
    for (int i = 0; i < 512; i++)
        s[i] = 0xa5;
}

struct Constructed {
    int set, unset;
    Constructed() : set(1)
    {
    }
};

[[gnu::noinline]] static long zeros()
{
    int one;
    long list[8];
    Constructed c;
    use(&one);
    use(list);
    use(&c);
    return one + list[5] + c.set + c.unset;
}

[[gnu::noinline]] static long variable(int n)
{
    long list[n];
    use(list);
    return list[n - 1];
}

int main()
{
    dirty();
    printf("%ld\n", zeros());
    dirty();
    printf("%ld\n", variable(20));
    return 0;
}
