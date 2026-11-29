/* [class.copy.ctor]: X(const X &) = default declared after a move
   constructor, deleted or user-provided */
/* cxx-run-symbols-differ: vcc emits the trivial P(const P &) = default beside
   a user-provided move constructor, in either declaration order */
static int moves, member_copies;
struct M {
    int v;
    M(int x) : v(x) {}
    M(const M &o) : v(o.v)
    {
        member_copies++;
    }
};
class K
{
  public:
    M m;
    int a;
    K(int x) : m(x), a(x + 1) {}
    K(K &&) = delete;
    K Clone() const
    {
        return K(*this);
    }

  private:
    K(const K &) = default;
};
struct P {
    int a, b;
    P(int x) : a(x), b(x) {}
    P(P &&o) : a(o.a), b(0)
    {
        moves++;
    }
    P(const P &) = default;
};
struct W {
    P p;
    W() : p(5) {}
};
int main()
{
    K k(3);
    K j = k.Clone();
    if (j.m.v != 3 || j.a != 4 || member_copies != 1)
        return 1;
    P p(7);
    P q = p;
    P r = static_cast<P &&>(p);
    if (q.a != 7 || q.b != 7 || r.a != 7 || r.b != 0 || moves != 1)
        return 2;
    W w;
    W x = w;
    W y = static_cast<W &&>(w);
    if (x.p.b != 5 || y.p.b != 0 || moves != 2)
        return 3;
    static_assert(__is_constructible(P, const P &), "");
    static_assert(!__is_constructible(K, K &&), "");
    return 0;
}
