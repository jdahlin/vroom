/* [basic.lookup.qual]/1: before a ::, a name that depends on a template
   parameter is a type's, whatever data member hides it (GCC's typename25.C) */
// std: c++20
struct Base {
    typedef int type;
};
struct Holder {
    struct b : Base {
        typedef b self;
        static int m;
    };
    int b;
};
int Holder::b::m = 9;

template <class T> int f()
{
    typename T::b::type value = 1;
    return value + T::b::m;
}
template <class T> struct Derived : T::b::self {
    using typename T::b::type;
    type held = 4;
};

int main()
{
    if (f<Holder>() != 10)
        return 1;
    return Derived<Holder>().held == 4 ? 0 : 2;
}
