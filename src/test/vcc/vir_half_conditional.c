/*% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* A conditional of half type (_Float16, __bf16): its value is the half's
   bits, kept through the conditional's 2-byte slot (VIR: "a float store of
   this size" before). */
#include <stdio.h>
#include <string.h>
#if defined(__aarch64__) || defined(__x86_64__)
__attribute__((noinline)) static void pick(unsigned s, long a, unsigned long b,
                                           _Float16 *o)
{
    *o = s ? (_Float16)a : (_Float16)b;
}
__attribute__((noinline)) static __bf16 pick_bf(unsigned s, __bf16 a, __bf16 b)
{
    return s ? a : b;
}
#endif
int main(void)
{
#if defined(__aarch64__) || defined(__x86_64__)
    _Float16 h;
    unsigned short u;
    pick(1, -3, 5, &h);
    memcpy(&u, &h, 2);
    printf("%04x\n", u);
    pick(0, -3, 70000, &h);
    memcpy(&u, &h, 2);
    printf("%04x\n", u);
    __bf16 b = pick_bf(0, (__bf16)1.5f, (__bf16)-2.25f);
    memcpy(&u, &b, 2);
    printf("%04x\n", u);
#endif
    return 0;
}
