// [class.copy.ctor]/10, [class.copy.assign]/7, /13: a member moved only by a
// constructor template and a template operator= (base::UniqueArray) does not
// delete the enclosing class's implicit move.
template <class A, class B> concept conv = __is_convertible(A *, B *);
template <class T> struct Arr {
    T *p = nullptr;
    int n = 0;
    Arr() = default;
    ~Arr() {} // not trivially copyable, as with a unique_ptr member
    Arr(T *q, int m) : p(q), n(m) {}
    Arr(const Arr &) = delete;
    Arr &operator=(const Arr &) = delete;
    template <class U> requires conv<U, T> Arr(Arr<U> &&o) { *this = static_cast<Arr<U> &&>(o); }
    template <class U> requires conv<U, T> Arr &operator=(Arr<U> &&o) { p = o.p; n = o.n; o.p = nullptr; o.n = 0; return *this; }
};
struct Holder { Arr<int> a; int tag; };
static int x[3] = {1, 2, 3};
Holder make() { Holder h; h.a = Arr<int>(x, 3); h.tag = 4; return h; }
int main()
{
    Holder h = make();
    Holder g = static_cast<Holder &&>(h);
    if (h.a.p || g.a.n != 3 || g.tag != 4) return 1;
    Holder k;
    k = static_cast<Holder &&>(g);
    if (g.a.p || k.a.p != x) return 2;
    if (__is_constructible(Holder, const Holder &) || !__is_constructible(Holder, Holder &&)) return 3;
    return 0;
}
