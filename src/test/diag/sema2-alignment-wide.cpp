/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang]: an alignment of 128 bits is judged as the number it is, not
   by its low word */
typedef __int128 I;
void align(int x, I wide, void *p)
{
    (void)__builtin_align_up(wide, (I)1 << 100);
    (void)__builtin_align_up(wide, ((I)1 << 64) + 1);
    (void)__builtin_align_up(x, (I)-1);
    (void)__builtin_is_aligned(x, ((I)1 << 70) + 8);
    (void)__builtin_assume_aligned(p, ((I)1 << 64) + 8);
    (void)__builtin_assume_aligned(p, (I)8);
}
