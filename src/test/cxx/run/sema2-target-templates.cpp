/* cxx-run-requires: cpu=x86_64, feature=ssse3 */
/* [ext:gnu_attributes] target of a template is its specializations' */
extern "C" int printf(const char *, ...);
typedef char v16 __attribute__((vector_size(16)));
template <int N> __attribute__((target("ssse3"))) int f(v16 a)
{
    return __builtin_ia32_pshufb128(a, a)[N];
}
template <class T> struct S {
    __attribute__((target("ssse3"))) static int g(v16 a)
    {
        return __builtin_ia32_pshufb128(a, a)[1];
    }
};
int main()
{
    v16 a = {1, 2, 3, 4, 5};
    printf("%d %d\n", f<1>(a), S<int>::g(a));
}
