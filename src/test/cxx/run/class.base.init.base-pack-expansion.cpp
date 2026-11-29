/* [class.base.init]/15, [temp.variadic]/5.3: T(x)... initializes the bases
   a template parameter pack names, with closure types as bases
   (absl::Overload) */
extern "C" int printf(const char *, ...);

template <class T> T &&move_(T &t) { return static_cast<T &&>(t); }

template <class... T> struct Overload final : T... {
    using T::operator()...;
    constexpr explicit Overload(T... ts) : T(move_(ts))... {}
};
template <class... T> Overload(T...) -> Overload<T...>;

struct A {
    A(int v) : a(v) {}
    int a;
};
struct B {
    B(int v) : b(v * 2) {}
    int b;
};
template <class... T> struct Both : T... {
    Both(int v) : T(v)... {}
};

struct Empty {
};
template <class... T> struct Value : T... {
    Value();
    int made = 1;
};
template <class... T> Value<T...>::Value() : T()...
{
}

int main()
{
    Value<Empty> value;
    int k = 10;
    auto o = Overload{[k](int x) { return x + k; },
                      [](long x) { return static_cast<int>(x) * 3; }};
    Both<A, B> both(21);
    Both<A> one(5);
    printf("%d %d %d %d %d %d\n", o(1), o(2L), both.a, both.b, one.a,
           value.made);
    return 0;
}
