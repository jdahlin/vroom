// [over.match.best]/2.4 with [class.copy.ctor]/8: the implicitly-declared
// move constructor of a class that copies its bytes is a candidate beside a
// perfect-forwarding constructor template, and wins T{std::move(t)} as a
// non-template; the template would slice the object to its base (V8's wasm
// decoder Value moved by FastZoneVector::Grow lost its op)
inline void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }
template <class T> T &&mv(T &x) { return static_cast<T &&>(x); }
template <class T, class... A>
concept constructible = requires(A &&...a) { T(static_cast<A &&>(a)...); };
struct Base {
    int type = 1;
    Base(int t) : type(t) {}
};
struct Value : Base {
    int op = -1;
    template <class... A>
        requires constructible<Base, A...>
    explicit Value(A &&...a) : Base(static_cast<A &&>(a)...) {}
};
int main()
{
    Value v(7);
    v.op = 24;
    Value w{mv(v)};
    alignas(Value) char buf[sizeof(Value)];
    Value *p = new (buf) Value{mv(v)};
    Value y(mv(v));
    // a non-const lvalue: the template's Value& is the better match
    Value x{v};
    if (w.op != 24 || p->op != 24 || y.op != 24 || w.type != 7)
        return 1;
    if (x.op != -1 || x.type != 7)
        return 2;
    return 0;
}
