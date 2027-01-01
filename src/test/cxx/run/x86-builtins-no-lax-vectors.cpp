/* cxx-run-requires: cpu=x86_64, feature=ssse3, os!=windows */
/* cxx-run-flags: -mssse3 -fno-lax-vector-conversions */
/* [ext:clang_builtin_functions]: a builtin that takes vectors of char, with
   -fno-lax-vector-conversions: the analysis has checked the call, and the code
   generator does not do it again with the lanes' widths alone (Skia) */
extern "C" int printf(const char *, ...);
typedef char c16 __attribute__((vector_size(16)));
typedef long long l2 __attribute__((vector_size(16)));

__attribute__((noinline)) l2 shuffled(l2 a, l2 order)
{
    return (l2)__builtin_ia32_pshufb128((c16)a, (c16)order);
}

int main()
{
    const c16 letters = {'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h',
                         'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p'};
    const c16 back = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0};
    const c16 r = (c16)shuffled((l2)letters, (l2)back);
    for (int i = 0; i < 16; i++)
        printf("%c", r[i]);
    printf("\n");
}
