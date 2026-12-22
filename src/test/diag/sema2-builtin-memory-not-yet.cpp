/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang]: clang evaluates these in constant expressions; sema2 reads
   through no address yet */
static_assert(__builtin_strlen("ab") == 2);
static_assert(__builtin_constant_p(__builtin_memcmp("a", "a", 1)));
