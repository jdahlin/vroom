/* [class.abstract]/2: a class template whose dependent base overrides what
   another base leaves pure is no abstract class in its own member (GCC's
   virtual5.C); [basic.def.odr]/4: a lambda-expression names, without a
   capture, a reference an instantiation binds to a static object (local11.C);
   [dcl.constexpr]/1: a constexpr static data member of reference type declared
   again; [expr.type.conv]/2: T() of an array type (sfinae15.C) */
// std: c++20
struct Base {
    virtual int foo() = 0;
};
template <typename T> struct Overrides : virtual Base {
    int foo()
    {
        return 3;
    }
};
struct Leaves : virtual Base {
};
template <typename T> struct Derived : Overrides<T>, Leaves {
    int bar()
    {
        Derived d;
        return d.foo();
    }
};

int counted;
template <typename T> void count()
{
    T c = counted;
    auto up = [] { c++; };
    up();
    up();
}

struct Constant {
    static constexpr const int &value = 3;
};
constexpr const int &Constant::value;

template <typename T, typename = decltype(T())> char made(int);
template <typename> double made(...);
static_assert(sizeof(made<int>(0)) == 1);
static_assert(sizeof(made<int[2]>(0)) != 1);

int main()
{
    if (Derived<int>().bar() != 3)
        return 1;
    count<int &>();
    if (counted != 2)
        return 2;
    return Constant::value == 3 ? 0 : 3;
}
