/* [expr.prim.lambda.capture]/7: X::f() in a lambda-expression needs `this`
   only where overload resolution chooses a non-static member: a static one is
   called without a capture (tst_qobject.cpp's QObject::connect), and a
   capture-default captures nothing for it. */
struct Base {
    int n = 5;
    static int call(int, int)
    {
        return 1;
    }
    int call(int)
    {
        return n;
    }
    int call(const char *) const
    {
        return n + 1;
    }
};
struct Derived : Base {
    int no_capture()
    {
        auto l = [](int r) { return Base::call(r, 1); };
        return l(1);
    }
    int init_capture()
    {
        auto l = [s = 3](int r) { return Base::call(r, s); };
        static_assert(sizeof(l) == sizeof(int));
        return l(1);
    }
    int generic()
    {
        return [](auto r) { return Base::call(r, 2); }(1);
    }
    int default_unused()
    {
        auto l = [&](int r) { return Base::call(r, 2); };
        static_assert(sizeof(l) == 1);
        return l(1);
    }
    int default_used()
    {
        auto l = [&](int r) { return Base::call(r, 2) + Base::call(r); };
        static_assert(sizeof(l) == sizeof(void *));
        return l(1);
    }
};
template <class B> struct Of : B {
    int dependent()
    {
        return [](int r) { return B::call(r, 2); }(1);
    }
    int dependent_generic()
    {
        return [](auto r) { return B::call(r, 2); }(1);
    }
    int dependent_used()
    {
        return [&](int r) { return B::call(r) + B::call(r, 2); }(1);
    }
};

int main()
{
    Derived d;
    if (d.no_capture() != 1 || d.init_capture() != 1 || d.generic() != 1)
        return 1;
    if (d.default_unused() != 1 || d.default_used() != 6)
        return 2;
    Of<Base> o;
    if (o.dependent() != 1 || o.dependent_generic() != 1)
        return 3;
    return o.dependent_used() == 6 ? 0 : 4;
}
