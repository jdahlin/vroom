/* cxx-run-flags: -std=c++20 -w -fno-sema2 */
// [ext:pretty_function] the written return type of a function template, a
// deduced one by its type and `<dependent type>` for a bare dependent decltype.
static const char *const expected[] = {
    "<dependent type> a1(F) [F = int]",
    "<dependent type> a2(F) [F = int]",
    "const F *a3(F) [F = int]",
    "F &a4(F) [F = int]",
    "typename I<F>::t a5(F) [F = int]",
    "int a6(F) [F = int]",
    "int a7(F) [F = int]",
    "I<F> a8(F) [F = int]",
    "decltype(auto) a9(F) [F = int]",
    "void b1(F) [F = int]",
    "decltype(F(1)) *b2(F) [F = int]",
    "const decltype(F(1)) *b3(F) [F = int]",
    "T Z<int>::c1() [T = int]",
    "decltype(a) *Z<int>::c2(T) [T = int]",
    "Z<T> Z<int>::c3() [T = int]",
    "Z<T> *Z<int>::c4() [T = int]",
    "int Z<int>::c5() [T = int]",
    "decltype(auto) Z<int>::c6() [T = int]",
    "static <dependent type> Z<int>::c7(T) [T = int]",
};
static unsigned at, failed;
static void check(const char *name)
{
    if (at >= sizeof expected / sizeof *expected ||
        __builtin_strcmp(name, expected[at]))
        failed = 1;
    at++;
}
#define P check(__PRETTY_FUNCTION__)
template<class F> decltype(F(1)) a1(F){P; return 0;}
template<class F> auto a2(F)->decltype(F(1)){P; return 0;}
template<class F> auto a3(F)->const F*{P; return 0;}
template<class F> auto a4(F f)->F&{P; static F x=f; return x;}
template<class F> struct I{using t=F;};
template<class F> auto a5(F)->typename I<F>::t{P; return 0;}
template<class F> auto a6(F)->decltype(1){P; return 0;}
template<class F> decltype(1) a7(F){P; return 0;}
template<class F> auto a8(F)->I<F>{P; return {};}
template<class F> auto a9(F)->decltype(auto){P; return 0;}
template<class F> auto b1(F)->void{P;}
template<class F> auto b2(F)->decltype(F(1))*{P;return 0;}
template<class F> const decltype(F(1))* b3(F){P;return 0;}
template<class T> struct Z{ auto c1()->T{P;return 0;} auto c2(T a)->decltype(a)*{P;return 0;} auto c3()->Z{P;return {};} auto c4()->Z*{P;return 0;} auto c5()->int{P;return 0;} auto c6()->decltype(auto){P;return 1;} static auto c7(T a)->decltype(a+1){P;return a;} };
int main()
{
    a1(1);a2(1);a3(1);a4(1);a5(1);a6(1);a7(1);a8(1);a9(1);b1(1);b2(1);b3(1); Z<int> z; z.c1();z.c2(1);z.c3();z.c4();z.c5();z.c6();z.c7(1);
    return failed || at != sizeof expected / sizeof *expected;
}
