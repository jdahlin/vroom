/*% skip when=os:emscripten why=WebAssembly has no _BitInt of more than 128 bits (clang refuses it) */
/* __builtin_*_overflow with a _Bool result stores the lowest bit of the exact one, whatever the operands are. */
#define CHECKED(NAME, TYPE)                                                    \
    __attribute__((noinline)) static int NAME(TYPE a, TYPE b)                  \
    {                                                                          \
        _Bool sum, difference, product;                                        \
        int over = __builtin_add_overflow(a, b, &sum);                         \
        over |= __builtin_sub_overflow(a, b, &difference) << 1;                \
        over |= __builtin_mul_overflow(a, b, &product) << 2;                   \
        return over << 3 | sum << 2 | difference << 1 | product;               \
    }

CHECKED(of_int, int)
CHECKED(of_long, unsigned long long)
CHECKED(of_wide, __int128)
CHECKED(of_bits, _BitInt(37))
CHECKED(of_big, _BitInt(200))

int main(void)
{
    /* 2 + 0, 2 - 0, 2 * 0; 3 + 2, 3 - 2, 3 * 2; 1 + 1, 1 - 1, 1 * 1 */
    if (of_int(2, 0) != 030 || of_int(3, 2) != 056 || of_int(1, 1) != 011)
        return 1;
    if (of_long(2, 0) != 030 || of_long(3, 2) != 056 || of_long(1, 1) != 011)
        return 2;
    if (of_wide(2, 0) != 030 || of_wide(3, 2) != 056 || of_wide(1, 1) != 011)
        return 3;
    if (of_bits(2, 0) != 030 || of_bits(3, 2) != 056 || of_bits(1, 1) != 011)
        return 4;
    if (of_big(2, 0) != 030 || of_big(3, 2) != 056 || of_big(1, 1) != 011)
        return 5;
    return 0;
}
