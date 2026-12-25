/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.over.link]/5, /6: a decltype of a trailing return type that names a
// parameter is equivalent to another declaration's by the parameter's
// position, not its name: a definition with other names defines the template
// declared before, and one naming another parameter is an overload
struct Pair {
    int first, second;
};
struct Table {
    Pair pairs[2];
    const Pair *begin() const { return pairs; }
};
namespace n
{
template <class C> auto begin(const C &c) -> decltype(c.begin())
{
    return c.begin();
}
} // namespace n
template <class C, class K>
static auto find(const C &sorted, const K &)
    -> decltype(n::begin(sorted)->second);
int early(const Table &t) { return find(t, 1); }
template <class C, class K>
static auto find(const C &table, const K &key)
    -> decltype(n::begin(table)->second)
{
    return n::begin(table)->second + key;
}
template <class T> auto cast(T a) -> decltype(static_cast<T>(a).first);
template <class U> auto cast(U b) -> decltype(static_cast<U>(b).first)
{
    return b.first;
}
template <class A, class B> auto pick(A a, B b) -> decltype(a.first)
{
    return 1;
}
template <class A, class B> auto pick(A b, B a) -> decltype(a.first)
{
    return 2;
}
int main()
{
    Table t{{{1, 2}, {3, 4}}};
    if (find(t, 40) != 42 || early(t) != 3)
        return 1;
    if (cast(Pair{7, 8}) != 7)
        return 2;
    return pick(Pair{}, 0) != 1 || pick(0, Pair{}) != 2;
}
