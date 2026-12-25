/* cxx-run-flags: -std=c++20 -fsema2 */
// [ext:clang_builtin_functions] __builtin_reduce_max and _min of vectors of
// floating-point lanes: the greatest and least lane that is a number
typedef float F4 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));
typedef float F8 __attribute__((vector_size(32)));

__attribute__((noinline)) float greatest(F4 v)
{
    return __builtin_reduce_max(v);
}
__attribute__((noinline)) float least(F4 v)
{
    return __builtin_reduce_min(v);
}
__attribute__((noinline)) double greatest(D2 v)
{
    return __builtin_reduce_max(v);
}
__attribute__((noinline)) double least(D2 v)
{
    return __builtin_reduce_min(v);
}
template <class T> __attribute__((noinline)) float range(const T &v)
{
    return __builtin_reduce_max(v) - __builtin_reduce_min(v);
}

int main()
{
    const float nan = __builtin_nanf("");
    if (greatest(F4{1, -7, 5, 2}) != 5 || least(F4{1, -7, 5, 2}) != -7)
        return 1;
    if (greatest(D2{-2, -3}) != -2 || least(D2{-2, -3}) != -3)
        return 2;
    if (greatest(F4{nan, 1, 2, nan}) != 2 || least(F4{nan, 1, 2, nan}) != 1)
        return 3;
    if (greatest(F4{3, nan, nan, 1}) != 3 || least(F4{3, nan, nan, 1}) != 1)
        return 4;
    if (range(F8{1, 2, 3, 4, 5, 6, 7, 9}) != 8)
        return 5;
    F4 none{nan, nan, nan, nan};
    return greatest(none) == greatest(none);
}
