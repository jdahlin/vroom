/* [dcl.ambig.res]/1: T x(f(a)); is a declaration of a function only where f
   may name a type.  A friend that argument-dependent lookup alone finds is
   none: the parentheses are x's initializer (QSpan's as_bytes). */
template <class T> struct Span {
    T held;
    Span(T x) : held(x)
    {
    }
    Span(const Span &) = default;
    Span(const Span &x, int more) : held(x.held + more)
    {
    }
    friend Span as_bytes(Span x)
    {
        return Span(x.held + 1);
    }
};

int d = 1;
Span<int> global(as_bytes(Span<int>{d}));

template <class T> int in_template(T x)
{
    Span<T> given(x);
    const Span<T> a(as_bytes(given));
    const Span<T> b(as_bytes(Span{x}));
    const Span<T> c(as_bytes(as_bytes(given)), 3);
    return a.held + b.held + c.held;
}

int main()
{
    const Span<int> a(as_bytes(Span{d}));
    const Span<int> b(as_bytes(Span<int>(d)));
    Span<int> e(a);
    Span<int> c(as_bytes(e)), f(as_bytes(c), 2);
    int g(as_bytes(e).held);
    if (global.held != 2 || a.held != 2 || b.held != 2)
        return 1;
    if (c.held != 3 || f.held != 6 || g != 3)
        return 2;
    return in_template(1) == 10 ? 0 : 3;
}
