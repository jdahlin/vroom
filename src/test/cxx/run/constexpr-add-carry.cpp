// [ext:clang_builtins] __builtin_addc and __builtin_subc in constant
// expressions: the sum or difference modulo 2^N, the carry or borrow
// written through the last argument
#include <stdio.h>

template <typename T> struct Carried {
    T value, carry;
};
constexpr Carried<unsigned char> addcb(unsigned char l, unsigned char r,
                                       unsigned char in)
{
    unsigned char out = 0;
    unsigned char sum = __builtin_addcb(l, r, in, &out);
    return {sum, out};
}
constexpr Carried<unsigned long long> subcll(unsigned long long l,
                                             unsigned long long r,
                                             unsigned long long in)
{
    unsigned long long out = 0;
    unsigned long long d = __builtin_subcll(l, r, in, &out);
    return {d, out};
}
static_assert(addcb(120, 10, 0).value == 130 && !addcb(120, 10, 0).carry, "");
static_assert(addcb(250, 10, 0).value == 4 && addcb(250, 10, 0).carry, "");
static_assert(addcb(255, 0, 1).value == 0 && addcb(255, 0, 1).carry, "");
static_assert(subcll(0, 0, 1).value == ~0ull && subcll(0, 0, 1).carry, "");
static_assert(subcll(5, 3, 1).value == 1 && !subcll(5, 3, 1).carry, "");

int main(int argc, char **)
{
    unsigned out = 0;
    unsigned s = __builtin_addc(~0u, static_cast<unsigned>(argc), 0u, &out);
    constexpr auto k = addcb(250, 10, 1);
    printf("%u %u %d %d\n", s, out, k.value, k.carry);
    return 0;
}
