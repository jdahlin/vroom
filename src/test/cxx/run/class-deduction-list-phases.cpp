/* cxx-run-flags: -std=c++20 */
// [over.match.list]/1: deduction from a braced-init-list first tries the
// initializer-list guides alone, and not for {} where a guide takes no
// argument.
namespace std
{
template <class E> class initializer_list
{
    const E *first;
    decltype(sizeof 0) count;
};
} // namespace std
template <class A, class B> inline constexpr bool same = false;
template <class A> inline constexpr bool same<A, A> = true;

template <class T> struct Made {
    constexpr Made(int = 0) {}
};
Made() -> Made<int>;
Made(int) -> Made<char>;

struct Two {
    int a, b;
};
template <class T> struct Pair {
    Pair(Two) {}
    Pair(int, int) {}
};
Pair(Two) -> Pair<char>;
Pair(int, int) -> Pair<int>;

template <class T> struct List {
    int from;
    List(std::initializer_list<T>) : from(1) {}
    List(T, T) : from(2) {}
    List() : from(3) {}
};
List() -> List<short>;

int main()
{
    Made none{}, also = {};
    static_assert(same<decltype(none), Made<int>>);
    static_assert(same<decltype(also), Made<int>>);
    Made one{1};
    static_assert(same<decltype(one), Made<char>>);
    Pair p{1, 2};
    static_assert(same<decltype(p), Pair<int>>);
    Pair q{Two{1, 2}};
    static_assert(same<decltype(q), Pair<char>>);

    List l{1L, 2L}, m(1L, 2L);
    static_assert(same<decltype(l), List<long>>);
    List n{};
    static_assert(same<decltype(n), List<short>>);
    return l.from != 1 || m.from != 2 || n.from != 3;
}
