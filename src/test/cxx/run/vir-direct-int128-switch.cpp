// A switch on __int128: cases, ranges and negative values, with high words
// that no case has.
extern "C" int printf(const char *, ...);

__attribute__((noinline)) int sw(__int128 v)
{
    switch (v) {
    case -3: return 1;
    case 0: return 2;
    case 5 ... 9: return 3;
    case -20 ... -10: return 4;
    default: return 0;
    }
}

__attribute__((noinline)) int swu(unsigned __int128 v)
{
    switch (v) {
    case 1: return 1;
    case 100 ... 200: return 2;
    case 0xffffffffffffffffULL: return 3;
    default: return 0;
    }
}

int main()
{
    __int128 high = (__int128)1 << 64;
    const long long values[] = {-21, -20, -10, -9, -3, -2, 0, 1, 5, 9, 10,
                                100, 200, 201, -1};
    for (long long x : values) {
        __int128 v = x;
        printf("%d %d %d %d\n", sw(v), sw(v + high), swu(v),
               swu((unsigned __int128)(v + high)));
    }
}
