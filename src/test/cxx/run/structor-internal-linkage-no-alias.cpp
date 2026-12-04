/* [impl.clang] (-mconstructor-aliases): the complete object constructor or
   destructor of a class with internal linkage is the base object one, no
   C1/D1 alias of a static symbol that the emitter would drop (Stockfish's
   TBTable<DTZ>::TBTable(const TBTable<WDL>&), an explicit specialization in
   an unnamed namespace) */
namespace {
int destroyed = 0;
struct S {
    int v;
    S(int x);
    ~S();
};
S::S(int x) : v(x) {}
S::~S() { destroyed++; }

enum Kind { A, B };
template <Kind K> struct T {
    int v;
    int w;
    T() : v(0), w(0) {}
    explicit T(int x);
    explicit T(const T<A> &o);
};
template <> T<A>::T(int x) : T()
{
    v = x;
}
template <> T<B>::T(const T<A> &o) : T()
{
    v = o.v + 1;
}
} // namespace

int main()
{
    {
        S s(1);
        if (s.v != 1)
            return 1;
    }
    if (destroyed != 1)
        return 2;
    T<A> a(1);
    T<B> b(a);
    return b.v == 2 && b.w == 0 ? 0 : 3;
}
