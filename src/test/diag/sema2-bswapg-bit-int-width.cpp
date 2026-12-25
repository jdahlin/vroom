/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_bit_int]: __builtin_bswapg of a _BitInt whose bytes do not
   pair, however its type is named */
using Odd = unsigned _BitInt(72);

void swap(unsigned _BitInt(16) pairs, unsigned _BitInt(8) byte,
          unsigned _BitInt(1) bit, unsigned _BitInt(128) wide)
{
    (void)__builtin_bswapg(pairs);
    (void)__builtin_bswapg(byte);
    (void)__builtin_bswapg(bit);
    (void)__builtin_bswapg(wide);
}

void written(unsigned _BitInt(24) value)
{
    (void)__builtin_bswapg(value);
}

void named(Odd value)
{
    (void)__builtin_bswapg(value);
}

template <class T> T dependent(T value)
{
    return __builtin_bswapg(value);
}
template Odd dependent<Odd>(Odd);
