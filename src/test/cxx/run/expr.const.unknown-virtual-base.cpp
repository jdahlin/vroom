// cxx-run-args: -std=c++23
// [expr.const]: a reference whose object is not known has a virtual base class at a place that is not known either.  A
// lambda that names a const int asks whether its initializer is a constant ([basic.def.odr]/5), and this is none.
struct Root {
    int f = 7;
    int flags() const
    {
        return f;
    }
};
struct Base : Root {
};
struct Derived : virtual Base {
};
static int get(Derived &o)
{
    const int f = o.flags();
    const auto low = [&] { return f & 3; };
    return low();
}
int main()
{
    Derived d;
    return get(d) == 3 ? 0 : 1;
}
