/* vcc-flags: -std=c23 */
#define L(x,n) __builtin_stdc_rotate_left(x,n)
#define R(x,n) __builtin_stdc_rotate_right(x,n)
/* a negative count turns the other way, whatever the width */
_Static_assert(L((unsigned _BitInt(37))1, -1) == (unsigned _BitInt(37))1 << 36,
               "odd width");
int main(void) {
    volatile unsigned _BitInt(7) narrow = 65;
    if (L(narrow, 1) != 3 || R(narrow, 1) != 96) return 1;
    volatile unsigned _BitInt(1) one = 1;
    if (L(1u, one) != 2) return 2;
    volatile unsigned _BitInt(37) odd = 1;
    volatile int back = -1;
    if (L(odd, back) != (unsigned _BitInt(37))1 << 36) return 3;
    if (R(odd, back) != 2 || R(odd, back - 37) != 2) return 4;
#if __BITINT_MAXWIDTH__ >= 200 /* (WebAssembly's are 128 bits at most) */
    volatile unsigned _BitInt(200) wide = 1;
    if (L(wide, back) != (unsigned _BitInt(200))1 << 199) return 5;
#endif
    return 0;
}
