/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
template <typename T> struct A {
    enum class E;
    template <class U> requires(sizeof(U) > 1) static int f();
};
template <> enum class A<int>::E;
template <> enum class A<int>::E { one };
template enum class A<unsigned>::E;
template <> template <class U> requires(sizeof(U) > 1) int A<int>::f()
{
    return 1;
}
struct Bits {
    const unsigned : 3;
};
void not_converted() noexcept(nullptr);

template <class T> struct Known {};
template <class T> void members()
{
    Known<int> k;
    k.missing();
}
struct Wide {
    int a;
    mutable int b;
};
void local()
{
    constexpr Wide w = {1, 2};
    int n = 0;
    int &r = n;
    struct Inner {
        int f() { return r; }
        int g() { return w.a; }
    };
}
extern const int size;
static_assert(__builtin_structured_binding_size(int[size]) == 1);
