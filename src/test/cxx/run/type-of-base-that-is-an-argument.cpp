/* cxx-run-flags: -std=c++20 */
/* [temp.res]/4: outside a template no name is dependent: a member of X's base, which is a template's argument, is a type
   without typename, in template arguments, declarations and parameters */
template <class P> struct Table {
    using value_type = int;
    struct iterator {
        int *at;
        int &operator*() { return *at; }
    };
    iterator begin() { return {&first}; }
    static int count;
    static int twice(int n) { return 2 * n; }
    int first = 7;
};
template <class P> int Table<P>::count = 3;
template <class T> struct Select {
    using type = T;
};
template <class P> struct Made {
    using type = typename Select<Table<P>>::type;
};
template <class P> struct Map : Made<P>::type {
};
template <class A, class B> struct Pair {
    A a;
    B b;
};
template <class T> struct Holder {
    T held;
};
struct Tag {
};
class Index
{
  public:
    using Entries = Map<Tag>;
    int sum();
    int advance(Entries::iterator *it, Pair<int, int> by);
    int plain(Entries::value_type, Entries::value_type &r);

  private:
    Entries entries;
};
int Index::sum()
{
    Holder<Pair<int, const Entries::value_type *>> held{{1, &entries.first}};
    Entries::iterator it = entries.begin();
    Entries::iterator &same = it;
    Entries::value_type *pointer = &*same;
    const Entries::value_type copy = *pointer;
    return *held.held.b + copy + held.held.a;
}
int Index::advance(Entries::iterator *it, Pair<int, int> by)
{
    return **it + by.a * by.b;
}
int Index::plain(Entries::value_type, Entries::value_type &r)
{
    return r;
}
int after(Index::Entries::value_type *v, Pair<int, int> p)
{
    return *v + p.a;
}
int product(Index::Entries::count *Index::Entries::count); /* (a variable) */
int called = Index::Entries::twice(4);
int main()
{
    Index index;
    Index::Entries entries;
    Index::Entries::iterator it = entries.begin();
    int one = 1, z = 5;
    Index::Entries::twice(3);
    Index::Entries::count = 4;
    if (index.sum() != 15 || index.advance(&it, {2, 3}) != 13 || index.plain(0, one) != 1)
        return 1;
    if (after(&one, {2, 0}) != 3 || product != 9 || called != 8)
        return 2;
    return Index::Entries::count * z != 20;
}
