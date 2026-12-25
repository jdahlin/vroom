/* cxx-run-flags: -std=c++20 */
/* [class.qual]/2, [temp.expl.spec]: CH::PH( names the constructor of the specialization that CH names */
static int calls;
template <class V> struct Handle {
    V v;
    Handle(int);
    Handle(const Handle &);
    ~Handle();
    int get() const;
};
using Ints = Handle<int>;
template <> Ints::Handle(int c) : v(c + 1)
{
}
template <> Ints::Handle(const Handle &o) : v(o.v + 1)
{
}
template <> Ints::~Handle()
{
    calls++;
}
template <> int Ints::get() const
{
    return v;
}
typedef Handle<long> Longs;
template <> Longs::Handle(int c) : v(c + 5)
{
}
template <> Longs::~Handle()
{
}
int main()
{
    {
        Ints a(1);
        Ints b(a);
        Longs c(1);
        if (a.get() != 2 || b.get() != 3 || c.v != 6)
            return 1;
    }
    return calls != 2;
}
