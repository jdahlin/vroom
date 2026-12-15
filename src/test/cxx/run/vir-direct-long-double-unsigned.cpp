// [conv.fpint] long double to and from unsigned long long over 2**63 (x87's
// conversions are signed)
/* cxx-run-vflags: -fvir-cxx=only */
__attribute__((noinline)) unsigned long long to_integer(long double x)
{
    return static_cast<unsigned long long>(x);
}
__attribute__((noinline)) long double to_long_double(unsigned long long x)
{
    return static_cast<long double>(x);
}

int main()
{
    static const unsigned long long values[] = {
        0, 1, 12345, 0x7fffffffffffffffULL, 0x8000000000000000ULL,
        0x8000000000000400ULL, 0xfffffffffffff800ULL};
    for (unsigned long long v : values) {
        long double x = to_long_double(v);
        if (to_integer(x) != static_cast<unsigned long long>(
                                 static_cast<long double>(v)))
            return 1;
        if (sizeof(long double) > 8 && v < (1ULL << 63) && to_integer(x) != v) // (exact where long double has 64 bits)
            return 2;
    }
    if (to_integer(9223372036854775808.0L) != 0x8000000000000000ULL)
        return 3;
    return to_long_double(0xffffffffffffffffULL) != 18446744073709551615.0L;
}
