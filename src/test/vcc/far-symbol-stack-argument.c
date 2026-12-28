/*% skip when=arch:wasm32 why=an address past the 4 GiB there are (wasm-ld aborts on it) */
/* A symbol's address with an addend past 32 bits where the only free register
 * is the one it is made in (a stack argument), and one made while an asm
 * operand is already in the lowering's scratch register. */
typedef unsigned long u;
static char near[16];

__attribute__((noinline)) static u last(u a, u b, u c, u d, u e, u f, u g, u h, u i)
{
    return i + a + b + c + d + e + f + g + h;
}
__attribute__((noinline)) static u stack_argument(void)
{
    return last(0, 0, 0, 0, 0, 0, 0, 0, (u)&near[0x90000000ul]);
}
__attribute__((noinline)) static u below(void)
{
    return last(0, 0, 0, 0, 0, 0, 0, 0, (u)near - 0x90000000ul);
}
#if defined(__x86_64__)
__attribute__((noinline)) static u beside_r11(void)
{
    register u r __asm__("r11") = 5;
    u o;
    __asm__("leaq (%1,%2), %0" : "=r"(o) : "r"(r), "r"((u)&near[0xa0000000ul]));
    return o;
}
#endif

int main(void)
{
    u at = (u)near;
    __asm__("" : "+r"(at));
    if (stack_argument() - at != 0x90000000ul)
        return 1;
    if (at - below() != 0x90000000ul)
        return 2;
#if defined(__x86_64__)
    if (beside_r11() - at != 0xa0000005ul)
        return 3;
#endif
    return 0;
}
