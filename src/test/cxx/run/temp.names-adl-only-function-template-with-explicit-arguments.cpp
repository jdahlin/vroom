/* cxx-run-flags: -std=c++20 */
/* [temp.names]/2 (P0846R0): an unqualified name followed by < that lookup
   found nothing for names the function templates argument-dependent lookup
   finds: get<int>(o), cast<Derived>(p) with o of a class of namespace ns
   (V8's direct_handle<T>(x), Cast<T>(x), UncheckedCast<T>(x)). */
namespace ns {
struct Obj {
    int v;
};
struct Base {};
struct Derived : Base {
    int tag = 5;
};
template <class T> T get(const Obj &o)
{
    return static_cast<T>(o.v);
}
template <class T, class U> T *cast(U *p)
{
    return static_cast<T *>(p);
}
} // namespace ns

int use_get(ns::Obj o)
{
    return get<int>(o) + get<long>(o);
}

int use_cast(ns::Derived *d)
{
    ns::Base *b = d;
    return cast<ns::Derived>(b)->tag;
}

int main()
{
    ns::Obj o{3};
    ns::Derived d;
    if (use_get(o) != 6)
        return 1;
    if (use_cast(&d) != 5)
        return 2;
    return 0;
}
