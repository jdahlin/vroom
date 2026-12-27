// Class template argument deduction through a constructor whose parameter
// names the class's injected-class-name as a template argument (libc++'s
// basic_format_context(O, basic_format_args<basic_format_context>)).
template <class C> struct args {
    int n = 4;
};
template <class T> struct opt {
    int v = 0;
};
struct loc {};
template <class O, class C> struct ctx;
template <class O, class C> ctx<O, C> create(O o, args<ctx<O, C>> a, opt<loc> &&l = {});
template <class O, class C> struct ctx {
    O o;
    args<ctx> a;
    template <class O2, class C2> friend ctx<O2, C2> create(O2, args<ctx<O2, C2>>, opt<loc> &&);

  private:
    explicit ctx(O o_, args<ctx> a_, opt<loc> &&) : o(o_), a(a_) {}
};
template <class O, class C> ctx<O, C> create(O o, args<ctx<O, C>> a, opt<loc> &&l)
{
    return ctx(o, a, static_cast<opt<loc> &&>(l));
}

int main()
{
    ctx<int, char> c = create<int, char>(3, args<ctx<int, char>>());
    return c.o + c.a.n - 7;
}
