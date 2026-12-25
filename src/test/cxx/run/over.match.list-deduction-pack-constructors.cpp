/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.match.list]/1, [over.match.class.deduct]/1.3: only guides from
// initializer-list constructors take the whole list; the copy deduction
// candidate does not, and Tuple<>, whose two constructors would be the same,
// is not completed for it
namespace std {
template <class T> class initializer_list {
    const T *first;
    decltype(sizeof 0) count;

  public:
    constexpr decltype(sizeof 0) size() const { return count; }
};
} // namespace std
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;
template <class... Ts> struct Tuple {
    int from;
    constexpr Tuple(Ts &&...) : from(1) {}
    constexpr Tuple(const Ts &...) : from(2) {}
};
template <class T> struct List {
    int count;
    List(std::initializer_list<T> l) : count(static_cast<int>(l.size())) {}
    List(const T &, const T &) : count(-1) {}
};
struct A {
};
struct B {
};
int main()
{
    const A a;
    const B b;
    Tuple moved{A{}, B{}};
    Tuple copied{a, b};
    Tuple one{A{}};
    List list{1, 2, 3};
    static_assert(same<decltype(moved), Tuple<A, B>>);
    static_assert(same<decltype(copied), Tuple<A, B>>);
    static_assert(same<decltype(one), Tuple<A>>);
    static_assert(same<decltype(list), List<int>>);
    return moved.from != 1 || copied.from != 2 || one.from != 1 ||
           list.count != 3;
}
