/* [class.conv.fct]/4, [class.member.lookup]: a conversion function
   template of a derived class hides the base's that converts to the same
   type, so converting the derived object is not ambiguous or inaccessible
   through a private base (gmock's DoAllAction over its base DoAllAction). */
template <class F> struct Act;

template <class R, class... A> struct Act<R(A...)> {
    int from;
    Act() : from(0) {}
    explicit Act(int f) : from(f) {}
};

struct Base {
    template <class R, class... A> operator Act<R(A...)>() const
    {
        return Act<R(A...)>(1);
    }
    template <class T> operator T *() const { return 0; }
};

struct Derived : private Base {
    template <class R, class... A> operator Act<R(A...)>() const
    {
        return Act<R(A...)>(2);
    }
};

static_assert(__is_convertible(const Derived &, Act<void(int)>), "");

int main()
{
    Derived d;
    Act<void(int, char)> a = d;
    if (a.from != 2)
        return 1;
    Base b;
    Act<int()> c = b;
    if (c.from != 1)
        return 2;
    return 0;
}
