// [temp.explicit], [namespace.memdef]/2: a function template of a namespace
// defined outside it by a qualified declarator-id (LLVM's
// template bool ISD::matchUnaryPredicateImpl<...>), then explicitly
// instantiated; names after the declarator-id are the namespace's.
namespace N {
struct Box {
    int v;
};
inline int bias() { return 10; }
template <typename T> int f(Box b, T t, int d = 1);
namespace M {
template <typename T> T g(T t);
}
} // namespace N

template <typename U> int N::f(Box b, U t, int d)
{
    return b.v + int(t) + d + bias();
}
template <typename V> V N::M::g(V t)
{
    return t + N::bias();
}

template int N::f<char>(N::Box, char, int);
template long N::M::g<long>(long);

int main()
{
    N::Box b = {100};
    if (N::f<char>(b, 2) != 113)
        return 1;
    if (N::f(b, 2.0, 5) != 117)
        return 2;
    if (N::M::g<long>(1) != 11)
        return 3;
    return 0;
}
