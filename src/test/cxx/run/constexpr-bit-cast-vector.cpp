// __builtin_bit_cast between a vector and an integer or another vector, in a
// constant expression and at run time (clang's constexpr-builtin-bit-cast.cpp
// test_vector): a vector is its lanes' bytes.
typedef unsigned uint2 __attribute__((vector_size(2 * sizeof(unsigned))));
typedef unsigned char byte8 __attribute__((vector_size(8)));

constexpr uint2 v = {0x0C05FEFEu, 0xCAFEBABEu};
static_assert(__builtin_bit_cast(unsigned long long, v) ==
              0xCAFEBABE0C05FEFEull);
constexpr unsigned long long n = 0xCAFEBABE0C05FEFEull;

template <class To, class From> constexpr To round_trip(const From &f)
{
    return __builtin_bit_cast(To, __builtin_bit_cast(From, f));
}
static_assert(__builtin_bit_cast(uint2, n)[1] == 0xCAFEBABEu);
static_assert(round_trip<unsigned long long>(__builtin_bit_cast(byte8, n)) == n);

int main()
{
    constexpr unsigned long long m = 0xCAFEBABE0C05FEFEull;
    uint2 w = __builtin_bit_cast(uint2, m);
    if (w[0] != 0x0C05FEFEu || w[1] != 0xCAFEBABEu)
        return 1;
    return 0;
}
