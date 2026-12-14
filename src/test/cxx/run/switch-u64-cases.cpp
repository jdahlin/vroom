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

int main()
{
    if (pick(1) || pick(~0ULL) || pick(5) || pick(0x100000004ULL))
        return 1;
    if (pick(0x100000000ULL) != 1 || pick(0x100000005ULL) != 5)
        return 2;
    return 0;
}
