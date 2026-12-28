/*% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32 */
/* A count of leading or trailing zeros that a loop repeats is computed in front of it, where its operand may be 0
   (the loop then runs no round): x86-64 had no code for such a count. */
unsigned leading(unsigned v, const unsigned *p, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++)
        if (p[i])
            sum += p[i] * (unsigned)__builtin_clz(v);
    return sum;
}
unsigned long trailing(unsigned long v, const unsigned long *p, int n)
{
    unsigned long sum = 0;
    for (int i = 0; i < n; i++)
        if (p[i])
            sum += p[i] * (unsigned long)(__builtin_ctzl(v) + __builtin_clzl(v));
    return sum;
}
int main(void)
{
    static const unsigned p[3] = {1, 0, 2};
    static const unsigned long q[3] = {1, 0, 2}, none[3];
    if (leading(0x10000u, p, 3) != 15 * 3 || leading(1, p, 3) != 31 * 3 || leading(0, p, 0) != 0)
        return 1;
    if (trailing(8, q, 3) != (3 + 60) * 3 || trailing(0, none, 3) != 0)
        return 2;
    return 0;
}
