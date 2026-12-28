//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
// [ext:clang_bit_int] __builtin_popcountg of an integer converted to
// unsigned _BitInt(64), as libc++'s std::bitset<64>::count has it
//% flags -fvir-cxx=only
__attribute__((noinline)) int ones(unsigned long x)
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
    if (ones(0) != 0 || ones(~0UL) != 64 || ones(0x8000000000000101UL) != 3)
        return 1;
    return 0;
}
