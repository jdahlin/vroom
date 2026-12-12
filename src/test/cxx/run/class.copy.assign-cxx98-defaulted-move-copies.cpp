// before C++11, a defaulted move assignment copies its subobjects by their
// copy assignment operators (clang's), not a member template's T&&
/* cxx-run-flags: -std=c++98 -Wno-c++11-extensions */
struct A {
    int v, copies;
    A() : v(0), copies(0) {}
    A &operator=(const A &o)
    {
        v = o.v;
        copies++;
        return *this;
    }
    template <typename T> A &operator=(T &&)
    {
        v = -1;
        return *this;
    }
};
struct B : A {
    int w;
    B &operator=(B &&);
};
B &B::operator=(B &&) = default;
B make()
{
    B b;
    b.v = 5;
    b.w = 6;
    return b;
}

int main()
{
    B x;
    x = make();
    if (x.v != 5 || x.w != 6 || x.copies != 1)
        return 1;
    return 0;
}
