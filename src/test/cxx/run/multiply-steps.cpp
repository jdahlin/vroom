/* cxx-run-flags: -std=c++20 */
/* Products by every constant up to 260, which two of lea, shl, add and sub may make
   (vir/pass/multiply-steps.cpp), against repeated addition. */
extern "C" int printf(const char *, ...);

using u32 = unsigned;
using u64 = unsigned long long;

static int wrong;

template <u32 K> [[gnu::noinline]] static u64 times(u64 x) { return x * K; }
template <u32 K> [[gnu::noinline]] static u32 times_narrow(u32 x)
{
    return x * K;
}
template <u32 K> [[gnu::noinline]] static u64 times_kept(u64 x)
{
    return x * K ^ x;
}
template <u32 K> static void products()
{
    static const u64 numbers[] = {0,           1,
                                  7,           0xfffffffd,
                                  0x80000001u, 0x123456789abcdef,
                                  ~0ull};
    for (const u64 x : numbers) {
        u64 s = 0;
        volatile u32 rounds = K;
        for (u32 i = 0; i < rounds; i++)
            s += x;
        if (times<K>(x) != s || times_kept<K>(x) != (s ^ x) ||
            times_narrow<K>(static_cast<u32>(x)) != static_cast<u32>(s)) {
            printf("times %u\n", K);
            wrong++;
        }
    }
    if constexpr (K > 0)
        products<K - 1>();
}

int main()
{
    products<260>();
    printf("wrong: %d\n", wrong);
    return wrong != 0;
}
