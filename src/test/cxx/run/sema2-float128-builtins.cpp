/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* [ext:clang_builtin_functions]: the __float128 math builtins are the
   library's functions of their names, or folded */
static __float128 volatile four = 4, three = 3;

int main()
{
    if (__builtin_fabsf128(-four) != 4)
        return 1;
    if (__builtin_copysignf128(three, -four) != -3)
        return 2;
    static_assert(sizeof(__builtin_nanf128("")) == 16);
    static_assert(sizeof(__builtin_cbrtf128(0)) == 16);
    return 0;
}
