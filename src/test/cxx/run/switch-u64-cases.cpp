// A switch on a 64-bit unsigned selector with case values above 2^32.
__attribute__((noinline)) int pick(unsigned long long x)
{
    switch (x) {
    case 0x100000000ULL: return 1;
    case 0x100000001ULL: return 2;
    case 0x100000002ULL: return 3;
    case 0x100000003ULL: return 4;
    case 0x100000005ULL: return 5;
    }
    return 0;
}

int wide_main();
int main()
{
    if (int w = wide_main())
        return 10 + w;
    if (pick(1) || pick(~0ULL) || pick(5) || pick(0x100000004ULL))
        return 1;
    if (pick(0x100000000ULL) != 1 || pick(0x100000005ULL) != 5)
        return 2;
    return 0;
}

// A case range as wide as 2^63 or more is no immediate: the selector below
// the range, in it and above it all dispatch right.
__attribute__((noinline)) int wide(unsigned long long x)
{
    switch (x) {
    case 1ULL ... 0x8000000000000001ULL: return 1;
    case 0x9000000000000000ULL ... 0xffffffffffffff00ULL: return 2;
    }
    return 0;
}

int wide_main()
{
    if (wide(0) != 0 || wide(1) != 1 || wide(0x4000000000000000ULL) != 1)
        return 1;
    if (wide(0x8000000000000001ULL) != 1 || wide(0x8000000000000002ULL) != 0)
        return 2;
    if (wide(0x9000000000000000ULL) != 2 || wide(~0ULL) != 0)
        return 3;
    return 0;
}
