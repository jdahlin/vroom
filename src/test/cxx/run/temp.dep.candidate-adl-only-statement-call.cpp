// [temp.dep]/2, [basic.lookup.argdep]: in a template, a statement
// "name(arg);" of a name declared nowhere at the definition is a call that
// argument-dependent lookup binds at the instantiation.
namespace N {
struct S {
    int v;
};
} // namespace N

template <class T> T get(int v)
{
    T r{v};
    if (v)
        swap_struct(r);
    return r;
}

template <class T> T get_always(int v)
{
    T r{v};
    swap_struct(r);
    return r;
}

namespace N {
inline void swap_struct(S &s)
{
    s.v += 100;
}
} // namespace N

int main()
{
    if (get<N::S>(0).v != 0)
        return 1;
    if (get<N::S>(5).v != 105)
        return 2;
    if (get_always<N::S>(1).v != 101)
        return 3;
    return 0;
}
