/* diag-vxx-flags: -std=c++20 --target=x86_64-linux-gnu */
/* sema2: [impl.clang]: the names __builtin_cpu_supports and __builtin_cpu_is
   take: an unknown feature is a warning, an unknown CPU an error, in a
   template that is never used too */
void f()
{
    int a = __builtin_cpu_supports("no-such-cpu");
    int b = __builtin_cpu_supports("avx2");
}
void g()
{
    int c = __builtin_cpu_is("no-such-cpu");
}
template <class T> void t()
{
    __builtin_cpu_supports("bogus");
    __builtin_cpu_is("intel");
    __builtin_cpu_is("bogus");
}
