/* [expr.prim.this]/2: `this` is usable in a trailing requires-clause, so an
   unqualified member's name there is of the function's cv-qualified object
   (Boost.STLInterfaces' view_interface) */
template <class T> struct Sized {
    int data();
    char data() const;
    short size() const;
    int which()
        requires(sizeof(data()) == sizeof(int))
    {
        return 1;
    }
    int which() const
        requires(sizeof(size()) == sizeof(short))
    {
        return 2;
    }
};
/* a concept's own expressions have no object: B::f() names none */
struct Base {
    void f();
};
template <class T>
concept CallsF = requires { T::f(); };
template <class T> struct Derived : Base {
    static constexpr bool here = requires { sizeof(T); };
    int g()
        requires(!CallsF<Base>)
    {
        return 3;
    }
};
int main()
{
    Sized<int> s;
    const Sized<int> &c = s;
    if (s.which() != 1 || c.which() != 2)
        return 1;
    return Derived<int>().g() != 3;
}
