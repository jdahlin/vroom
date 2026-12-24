/* cxx-run-flags: -std=c++20 -fsema2 */
// [namespace.memdef]/3, [temp.dep.candidate]/1: a friend that its namespace
// declares only after a template's definition is found by argument-dependent
// lookup where the template is instantiated, once, beside overloads that
// unqualified lookup found from the definition.
namespace n
{
struct A {
    friend int f(A, int);
    int value;
};
int f(int, int);
template <class T> int call(T t)
{
    return f(t, 1) + f(t, t);
}
int f(A, A)
{
    return 2;
}
int f(A a, int i)
{
    return a.value + i;
}
int g(A a)
{
    return f(a, 3);
}
} // namespace n

int main()
{
    n::A a{4};
    return n::call(a) + n::g(a) - 14;
}
