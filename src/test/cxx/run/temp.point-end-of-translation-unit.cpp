// [temp.point]/7: a function template specialization is also instantiated at the end of
// the translation unit: its template defined after the use, and a function declared
// after the use found by argument-dependent lookup.
namespace n {
struct S {
    int v;
};
} // namespace n
template <class T> int later(T t);
template <class T> int named(T t)
{
    return get(t) + 1;
}
template <class T> struct Box {
    int f(T t);
};
int use()
{
    Box<int> b;
    return later(3) * 100 + named(n::S{4}) * 10 + b.f(2);
}
namespace n {
int get(S s)
{
    return s.v;
}
} // namespace n
template <class T> int later(T t)
{
    return t + 1;
}
template <class T> int Box<T>::f(T t)
{
    return t * 2;
}
int main()
{
    return use() == 454 ? 0 : 1;
}
