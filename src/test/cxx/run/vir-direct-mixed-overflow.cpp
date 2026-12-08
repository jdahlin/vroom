// [ext:gnu_library_builtins] __builtin_{add,sub,mul}_overflow with operands
// of different signedness, one of them 64 bits
/* cxx-run-vflags: -fvir-cxx=only */
using u64 = unsigned long long;
using i64 = long long;

static volatile u64 values[] = {0,
                                1,
                                2,
                                3,
                                0x7fffffffULL,
                                0x80000000ULL,
                                0x7fffffffffffffffULL,
                                0x8000000000000000ULL,
                                0x8000000000000001ULL,
                                0xfffffffffffffffeULL,
                                0xffffffffffffffffULL,
                                0x100000000ULL};

static u64 hash = 1;
static void note(u64 v)
{
    hash = hash * 1099511628211ULL ^ v;
}

template <class A, class B, class R> static void one(u64 x, u64 y)
{
    R r;
    note(__builtin_add_overflow(static_cast<A>(x), static_cast<B>(y), &r));
    note(static_cast<u64>(r));
    note(__builtin_sub_overflow(static_cast<A>(x), static_cast<B>(y), &r));
    note(static_cast<u64>(r));
    note(__builtin_mul_overflow(static_cast<A>(x), static_cast<B>(y), &r));
    note(static_cast<u64>(r));
}

template <class A, class B> static void results(u64 x, u64 y)
{
    one<A, B, u64>(x, y);
    one<A, B, i64>(x, y);
    one<A, B, int>(x, y);
    one<A, B, unsigned>(x, y);
    one<A, B, signed char>(x, y);
}

extern "C" int printf(const char *, ...);

int main()
{
    for (u64 x : values)
        for (u64 y : values) {
            results<u64, int>(x, y);
            results<int, u64>(x, y);
            results<i64, u64>(x, y);
            results<u64, i64>(x, y);
            results<i64, unsigned>(x, y);
            results<u64, u64>(x, y);
            results<i64, i64>(x, y);
        }
    printf("%llx\n", hash);
    return 0;
}
