/* [temp.arg.explicit]/9: the elements specified for a pack are not deduced
   again by a second parameter that expands it (GCC's variadic159.C);
   [temp.deduct.call]/6.2: a member of an overload set of another return type
   is no match (auto-fn60.C) */
// std: c++20
struct A {
    int foo(const int &a)
    {
        return a + 1;
    }
    int foo(float)
    {
        return 0;
    }
};
template <typename... Args> int bar(int (A::*f)(Args...), Args... args)
{
    A a;
    return (a.*f)(args...);
}
int two(const int &a, int b)
{
    return a * b;
}
template <typename... Args> int call(int (*f)(Args...), Args... args)
{
    return f(args...);
}

int called;
template <typename T> void g(void (*f)(T))
{
    f(T(4));
}
template <typename> auto id(int a)
{
    called = a;
}
template <typename> auto id(char)
{
    return 0;
}
void k(int a)
{
    called += a;
}
int k(char)
{
    return 0;
}

int main()
{
    const int &i = 6;
    if (bar<const int &>(&A::foo, i) != 7 || call<const int &>(&two, i, 5) != 30)
        return 1;
    g(id<int>);
    if (called != 4)
        return 2;
    g(k);
    return called == 8 ? 0 : 3;
}
