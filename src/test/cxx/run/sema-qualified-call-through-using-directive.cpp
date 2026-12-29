/* [namespace.qual]/2: the functions of a dependent call written qualified
   are found at the instantiation as at the definition: in the namespace the
   directive nominates, not in the one around the directive's.
   Boost.MPL's assertion_failed, beside Boost.Assert's */
namespace outer
{
int f(int) { return 1; }
int g(...) { return 2; }
}
namespace implementation
{
struct Tag {
};
template <bool> int f(Tag) { return 3; }
template <class T> int g(T) { return 4; }
}
namespace outer::inner
{
using namespace implementation;
}

template <class T> struct Calls {
    static int specialized() { return outer::inner::f<false>(T()); }
    static int plain() { return outer::inner::g(T()); }
};

int main()
{
    if (Calls<implementation::Tag>::specialized() != 3)
        return 1;
    if (Calls<implementation::Tag>::plain() != 4)
        return 2;
    return 0;
}
