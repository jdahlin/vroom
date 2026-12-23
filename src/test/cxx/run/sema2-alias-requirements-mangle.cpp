/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [abi:mangle.template-arg]: what a constrained alias template's use
   requires is in no name, and no substitution candidate */
template <class T>
    requires(sizeof(T) == 4)
using A = T;
template <class T>
    requires requires { typename A<T>; }
int f(T)
{
    return 1;
}
template <class T>
    requires requires(A<T> a) { a; }
int g(T)
{
    return 2;
}
template <class T>
    requires requires { sizeof(A<T>); }
int h(T)
{
    return 3;
}
template <class T>
    requires(sizeof(A<T>) == 4)
int k(T)
{
    return 4;
}
int (*p)(int) = &f<int>;
int (*q)(int) = &g<int>;
int (*r)(int) = &h<int>;
int (*s)(int) = &k<int>;
int main()
{
    return !(p(0) + q(0) + r(0) + s(0) == 10);
}
