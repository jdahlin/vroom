// [temp.names]/8, [expr.call]/1: a static data member template of a dependent class is called through: its value is the
// function (Boost.OpenMethod's method::next).
template <class R> struct Method {
    using Pointer = int (*)(int &);
    template <auto Function> static Pointer next;
    template <auto Function> static int base(int &n) { return n * 10; }
};
template <class R>
template <auto Function>
typename Method<R>::Pointer Method<R>::next = base<Function>;

template <class R> int overrider(int &n)
{
    return Method<R>::template next<overrider<R>>(n) + 1;
}

// the class is known before the argument is
template <class R> struct Outer {
    template <class T> static int inner(int &n)
    {
        return Method<R>::template next<overrider<T>>(n) + 2;
    }
};

int main()
{
    int n = 4;
    return overrider<char>(n) != 41 || Outer<int>::inner<long>(n) != 42;
}
