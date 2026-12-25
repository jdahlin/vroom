/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.mem]/7, [basic.scope.pdecl]/1: the default arguments of a class and
   of those nested in it are analysed in the order they are written, where
   the parameters before and their own are declared and the later ones are
   not; a friend template's too, and a lambda-expression's in a member's
   type or initializer where it is */
struct Outer {
    int f(int a = x1, int b = later) { return a + b; }
    struct Inner {
        int g(int a = y1, int b = sizeof(Outer)) { return a + b; }
        template <class T> int t(T v, int k = y2) { return k; }
        struct Deep { int h(int = z1); };
    };
    template <class T> struct Tm { int i(int = w1); T j(T = T()); };
    template <class T> struct Tm<T *> { int i(int = w2); };
    template <class T, int N = 3> int m(T a, int b = N, int c = w3) { return b; }
    friend int fr(Outer *, int a = v1, int b = later) { return a; }
    template <class T> friend int frt(T, int a = v2) { return a; }
    int after(int a = u1);
    int self(int a, int b = a);
    int self2(int a, int b = sizeof(a), int c = sizeof(b), int d = d);
    int self3(int a = sizeof(b2), int b2 = 1);
    static constexpr int lam = [](int q = 4) { return q; }();
    decltype([](int q = 5) { return q; }) lm;
    int dl(int k = decltype([](int q = 6) { return q; }){}());
    static const int later = 3;
    int fp(int (*p)(int) = nullptr, int = l3);
};
static_assert(Outer::lam == 4);
int use = Outer().lm() + Outer().dl();
template <class U> struct TO { int f(U a = U(), int b = q1); struct In { int g(U = U(), int = q2); }; template <class V> int h(U u, V v = V(), int = N); static const int N = 4; };
int u2 = TO<int>().f(1, 2) + TO<int>::In().g(1, 2) + TO<int>().h(1, 2);
