/* diag-flags: --target=x86_64-linux-gnu */
/* diag-mode: -c */
/* clang gives the 11th integer argument r11 and the 12th rax, which v++ does not; it has no variadic form either */
#define NONE __attribute__((preserve_none))
NONE long eleven(long, long, long, long, long, long, long, long, long, long,
                 long);
NONE long variadic(long, ...);
long h(long a) { return eleven(a, a, a, a, a, a, a, a, a, a, a); }
long i(long a) { return variadic(a, a); }
