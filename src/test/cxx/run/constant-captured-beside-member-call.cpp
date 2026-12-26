/* vtest-expect exit=0
   [expr.prim.lambda.capture]/7: in an instantiation, a constexpr variable of
   the enclosing lambda-expression that a reference binds to is captured, also
   where another argument is a call of a member of a dependent object (Dawn's
   TRACE_EVENT in a template) */
struct Base {
    int value;
    int plain() const { return value; }
};
template <class T> struct Pointer {
    T *held;
    T *operator->() const { return held; }
};
template <class F> int called(F f) { return f(1); }
template <class C, class... A>
int sum(int i, const C &c, const A &...rest)
{
    return ((i + c) + ... + rest);
}

template <class P> struct Event {
    Pointer<P> smart;
    P *plain;
    int run()
    {
        return [&]() {
            constexpr int k = 10;
            return called([&](int i) { return sum(i, k, smart->plain()); }) +
                   called([&](int i) { return sum(i, k, plain->plain()); });
        }();
    }
};

int main()
{
    Base object{100};
    Event<Base> event{{&object}, &object};
    return event.run() != 222;
}
