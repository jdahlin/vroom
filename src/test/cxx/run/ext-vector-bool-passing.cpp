//% skip when=os:windows why=a vector of bool is not passed to a function there yet (#2323)
/* [impl.clang] vectors of bool as arguments and results: some travel a lane at
   a time, in registers and then on the stack, others widened or in memory */
template <unsigned N> using Bits = bool __attribute__((ext_vector_type(N)));
template <unsigned N> using Bytes = char __attribute__((ext_vector_type(N)));

template <unsigned N>
__attribute__((noinline)) Bits<N> flip(Bits<N> a, int mark, Bits<N> b)
{
    Bits<N> r = a ^ b;
    if (mark != 19)
        r = r ^ a;
    return r;
}

/* (the registers are used up) */
template <unsigned N>
__attribute__((noinline)) Bits<N> late(long a, long b, long c, long d, long e,
                                       long f, long g, long h, Bits<N> x,
                                       int mark)
{
    if (a + b + c + d + e + f + g + h != 36 || mark != 7)
        x = x ^ x;
    return x;
}

template <unsigned N> bool right()
{
    Bytes<N> first, second;
    for (unsigned i = 0; i < N; i++) {
        first[i] = i % 3 == 0;
        second[i] = i % 5 < 2;
    }
    const Bits<N> a = __builtin_convertvector(first, Bits<N>);
    const Bits<N> b = __builtin_convertvector(second, Bits<N>);
    const Bytes<N> made =
        __builtin_convertvector(flip<N>(a, 19, b), Bytes<N>);
    const Bytes<N> same = __builtin_convertvector(
        late<N>(1, 2, 3, 4, 5, 6, 7, 8, a, 7), Bytes<N>);
    for (unsigned i = 0; i < N; i++)
        if ((made[i] & 1) != ((i % 3 == 0) != (i % 5 < 2)) || (same[i] & 1) != (i % 3 == 0))
            return false;
    return true;
}

int main()
{
    if (!right<1>() || !right<2>() || !right<3>() || !right<4>())
        return 1;
    if (!right<5>() || !right<7>() || !right<8>() || !right<9>())
        return 2;
    if (!right<16>() || !right<31>() || !right<40>() || !right<64>())
        return 3;
    if (!right<65>() || !right<100>() || !right<128>() || !right<200>())
        return 4;
    return 0;
}
