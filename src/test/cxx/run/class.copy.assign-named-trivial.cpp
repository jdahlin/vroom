/* [class.copy.assign]/2, /9, /12: an implicitly-declared assignment
   operator is a member lookup finds where operator= is named; a call of a
   trivial one copies the object, and leaves a derived class's members in a
   base's tail padding */
extern "C" int printf(const char *, ...);

struct Plain {
    int x, y;
};
struct Base {
    int y;
};
struct Derived : Base {
    int z;
    void take(const Base &b) { Base::operator=(b); }
    void through_this(const Base &b) { this->Base::operator=(b); }
};
/* not standard-layout for layout: Tail's tail padding holds Reuse::c */
struct Tail {
    Tail() = default;
    int i;
    char a;
};
struct Reuse : Tail {
    char c;
};
struct Empty {
};
struct HoldsInt : Empty {
    int n;
    void clear() { Empty::operator=(Empty()); }
};
struct Mixed {
    int v;
    Mixed &operator=(int n)
    {
        v = n;
        return *this;
    }
};
class Restricted {
protected:
    Restricted &operator=(const Restricted &) = default;

public:
    int v = 0;
};
struct Reaches : Restricted {
    void set(const Restricted &o) { Restricted::operator=(o); }
};
template <class T> struct Box {
    T t;
};
template <class T> int assign_box(T value)
{
    Box<T> a{}, b{value};
    a.operator=(b);
    return a.t;
}

/* no implicit move assignment ([class.copy.assign]/3): one function to
   take the address of */
struct CopyOnly {
    CopyOnly() = default;
    CopyOnly(const CopyOnly &) = default;
    int x = 0;
};

constexpr int copied()
{
    Plain a{1, 2}, b{3, 4};
    a.operator=(b);
    return a.x * 10 + a.y;
}
static_assert(copied() == 34);

static int calls = 0;
static Plain &counted(Plain &p)
{
    calls++;
    return p;
}

int main()
{
    Plain a{1, 2}, b{3, 4};
    a.operator=(b);
    printf("%d %d\n", a.x, a.y);
    Plain *p = &a;
    p->operator=(Plain{5, 6});
    printf("%d %d\n", a.x, a.y);
    Plain &back = counted(a).operator=(b);
    printf("%d %d %d\n", back.x, &back == &a, calls);
    a.operator=({7, 8}).operator=(a);
    printf("%d %d\n", a.x, a.y);

    Derived d{{1}, 2};
    d.take(Base{9});
    printf("%d %d\n", d.y, d.z);
    d.through_this(Base{10});
    d.Base::operator=(Base{d.y + 1});
    printf("%d %d\n", d.y, d.z);

    Reuse r;
    r.i = 1;
    r.a = 2;
    r.c = 3;
    Tail t;
    t.i = 4;
    t.a = 5;
    r.Tail::operator=(t);
    printf("%d %d %d\n", r.i, r.a, r.c);

    HoldsInt h;
    h.n = 11;
    h.clear();
    printf("%d\n", h.n);

    Mixed m{1}, n{2};
    m.operator=(n);
    printf("%d\n", m.v);
    m.operator=(3);
    printf("%d\n", m.v);

    Reaches q, s;
    s.v = 12;
    q.set(s);
    printf("%d %d\n", q.v, assign_box(13));

    CopyOnly u, w;
    w.x = 14;
    auto f = &CopyOnly::operator=;
    (u.*f)(w);
    printf("%d\n", u.x);
}
