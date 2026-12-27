// Once refused by the direct builder: packed boolean vectors (their lanes,
// reductions and bit casts), volatile objects of 16 bytes, atomics narrower
// than an int, and a constant long double through an ellipsis.
//% flags -fvir-cxx=only
//% xfail when=os:darwin bug=T-darwin-vtest
extern "C" int printf(const char *, ...);
typedef int v8i __attribute__((ext_vector_type(8)));
typedef bool v8b __attribute__((ext_vector_type(8)));

static __attribute__((noinline)) int bits(v8i a)
{
    v8b m = __builtin_convertvector(a, v8b);
    int made = __builtin_bit_cast(unsigned char, m);
    made |= __builtin_reduce_xor(__builtin_convertvector(a, v8b)) << 8;
    made |= m[1] << 9;
    made |= m[2] << 10;
    return made;
}

static _Atomic char narrow;
static _Atomic short shorter;

int main()
{
    v8i a = {0, 3, 0, 1, 0, 0, 9, 0};
    printf("%x\n", bits(a));
    narrow = 100;
    narrow += 100;
    shorter = 7;
    shorter -= 9;
    printf("%d %d\n", static_cast<int>(narrow), static_cast<int>(shorter));
    volatile long double v = 1.5L;
    volatile __int128 w = 5;
    long double x = v;
    constexpr long double k = 2.25L;
    printf("%.2Lf %.2Lf %d\n", x, k, static_cast<int>(w));
}
