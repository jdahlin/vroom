// [ext:clang_bit_int] __builtin_popcountg of an integer converted to
// unsigned _BitInt(64), as libc++'s std::bitset<64>::count has it
/* cxx-run-vflags: -fvir-cxx=only */
__attribute__((noinline)) int ones(unsigned long long x)
{
    return __builtin_popcountg(static_cast<unsigned _BitInt(64)>(x));
}

__attribute__((noinline)) int sign_extended(int x)
{
    return __builtin_popcountg(static_cast<unsigned _BitInt(8)>(x));
}

int main()
{
    if (sign_extended(-1) != 8)
        return 2;
    if (ones(0) != 0 || ones(~0ULL) != 64 || ones(0x8000000000000101ULL) != 3)
        return 1;
    return 0;
}
