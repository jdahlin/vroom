/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.expr]/3.1: a call of one of several members whose parameters are
// dependent is chosen at instantiation, with its default arguments;
// [class.mem]/6: a member class template's default arguments; [stmt.return]:
// `return;` where the return type is dependent; [class.local]/1: a local class
// has its function's access; [class.protected]: a protected name through a
// dependent base
template <class T> struct A {
    typedef T I;
    I add() { return fetch_add(1); }
    I add_volatile() volatile { return fetch_add(1); }
    I fetch_add(I i, int order = 5) { return i + order; }
    I fetch_add(I i, int order = 7) volatile { return i + order; }
};
template <class T> struct D {
    T v;
    D() : D(0) {}
    explicit D(const D *other) : v(other->v) {}
    explicit D(T a, T b = 7) : v(a + b) {}
};
template <class T> struct H {
    T total = 0;
    void use() { rehash(3); this->rehash(4); }
    void rehash(T n) { total += n; }
    void rehash(T n, T state) { total += n + state; }
};
template <bool B, class T> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <class T> typename enable_if<(sizeof(T) > 0), void>::type zero(T *p)
{
    if (!p)
        return;
    *p = 0;
}
template <class K> struct Sub {
    template <bool B, class T> struct Size { constexpr Size(T = {}) {} };
    template <class T> struct Size<true, T> {
        constexpr Size(T given = {}) : n(given) {}
        T n;
    };
    Size<true, int> kept;
    Size<false, int> dropped;
};
template <class X> struct Traits { typedef unsigned long size_type; };
template <class C> class String {
    typedef typename Traits<C>::size_type size_type;
    void set_length(size_type n) { length = n; }
    size_type length = 0;

  public:
    template <class Op> void resize(size_type n, Op op);
    size_type size() const { return length; }
};
template <class C> template <class Op>
void String<C>::resize(size_type n, Op op)
{
    struct Terminator {
        ~Terminator() { string->set_length(result); }
        String *string;
        size_type result;
    };
    Terminator term{this, 0};
    term.result = op(n);
}
struct Facet {
  protected:
    static int c_name() { return 3; }
};
template <class C> struct Messages : Facet {};
template <class C> struct ByName : Messages<C> {
    int v;
    ByName() : v(Facet::c_name()) {}
    int w() { return Facet::c_name() + v; }
};
int main()
{
    A<int> a;
    if (a.add() != 6 || a.add_volatile() != 8)
        return 1;
    D<int> d;
    if (d.v != 7)
        return 2;
    H<long> h;
    h.use();
    if (h.total != 7)
        return 3;
    int x = 9;
    zero(&x);
    zero(static_cast<int *>(0));
    if (x != 0)
        return 4;
    Sub<int> sub;
    if (sub.kept.n != 0)
        return 5;
    String<char> s;
    s.resize(4, [](unsigned long n) { return n + 1; });
    if (s.size() != 5)
        return 6;
    ByName<char> named;
    return named.v == 3 && named.w() == 6 ? 0 : 7;
}
