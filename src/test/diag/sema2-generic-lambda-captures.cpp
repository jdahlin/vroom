/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.prim.lambda.capture]/7, /8: what a generic lambda-expression's body
   names that its instantiation alone knows to be an odr-use, or a call on the
   object, and cannot capture */
int pick(int, double);
int pick(const int &, int);

template <class T> void in_template(T t)
{
    const int x = 1;
    auto outer = [](auto a) {
        return [=](auto b) { return pick(x, b); };
    };
    outer(t)(1.0);
    outer(t)(1);
}
void constants()
{
    const int x = 1;
    auto none = [](auto a) { return pick(x, a); };
    none(1.0);
    none(1);
    in_template(1);
}

struct Object {
    void f(int);
    static void f(double);
    void g(int);

    /* (every candidate is called on the object) */
    template <class T> void only(T t)
    {
        auto never_called = [](auto a) { g(a); };
    }
    template <class T> void members(T t)
    {
        auto mixed = [](auto a) { f(a); };
        mixed(1.0);
        mixed(t);
    }
    void around()
    {
        /* (the outer one's argument decides: at its instantiation) */
        auto outer = [=, this](auto a) {
            return [](auto b) { return [=](int) { f(decltype(a){}); }; };
        };
        outer(1.0);
        outer(1);
    }
};
template void Object::members(double);
template void Object::members(int);

struct Called {
    template <class F> Called(F f)
    {
        f(1);
    }
};
template <class T> struct Initialized {
    void f(int);
    static void f(double);
    T called = [](auto a) { f(a); };
};
Initialized<Called> initialized;

struct Unrelated {
    void f(int);
    static void f(double);
};
/* (no `this`: the non-static one is chosen) */
void not_a_member()
{
    [](auto a) { Unrelated::f(a); }(1);
}
