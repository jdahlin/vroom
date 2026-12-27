//% flags -std=c++20
/* [basic.scope.pdecl]/12: a template parameter is declared after its complete
   template-parameter, so its default argument that has its name names what is
   outside (Skia's GrUserStencilSettings) */
struct S {
    template <int, int B> struct Attrs;
    template <int R, int T> struct Init {};
    template <int R, int T, typename Attrs = Attrs<R, T>>
    constexpr explicit S(const Init<R, T> &) : v(Attrs::flag())
    {
    }
    int v;
};
template <int A, int B> struct S::Attrs {
    static constexpr int flag() { return A * 10 + B; }
};

constexpr int N = 7;
template <class T, int N = N + 1> int value(T) { return N; }

int main()
{
    S s{S::Init<1, 2>()};
    if (s.v != 12)
        return 1;
    if (value(0) != 8)
        return 2;
    return 0;
}
