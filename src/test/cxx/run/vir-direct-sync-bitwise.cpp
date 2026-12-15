// [ext:gnu_library_builtins] the legacy __sync bitwise atomics (and, or, xor,
// nand), in both orders, on every integer size
extern "C" int printf(const char *, ...);

template <typename T>
static long long all(T start, T operand)
{
    T v = start;
    long long sum = 0;
    auto L = [](T x) { return static_cast<long long>(x); };
    sum += L(__sync_fetch_and_and(&v, operand));
    sum += 3 * L(v);
    v = start;
    sum += 5 * L(__sync_and_and_fetch(&v, operand));
    v = start;
    long long before = L(__sync_fetch_and_or(&v, operand));
    sum += 7 * before + L(v);
    v = start;
    sum += 11 * L(__sync_or_and_fetch(&v, operand));
    v = start;
    before = L(__sync_fetch_and_xor(&v, operand));
    sum += 13 * before + 2 * L(v);
    v = start;
    sum += 17 * L(__sync_xor_and_fetch(&v, operand));
    v = start;
    before = L(__sync_fetch_and_nand(&v, operand));
    sum += 19 * before + 4 * L(v);
    v = start;
    sum += 23 * L(__sync_nand_and_fetch(&v, operand));
    return sum;
}

int main()
{
    printf("%lld %lld %lld %lld\n", all<signed char>(-100, 0x35),
           all<unsigned short>(0xf0f0, 0x0ff3), all<int>(0x7a5a5a5a, -77),
           all<unsigned long long>(0x123456789abcdefULL, 0xff00ff00ff00ffULL));
}
