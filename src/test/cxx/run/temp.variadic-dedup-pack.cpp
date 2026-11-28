/* [temp.variadic]/5: clang's __builtin_dedup_pack<T...>... expands to the
   types of T, each once in the order first written, in a template argument
   list or a base-specifier list (V8's UnionOf) */
extern "C" int printf(const char *, ...);

template <class A, class B> constexpr bool same = false;
template <class A> constexpr bool same<A, A> = true;
template <class... T> struct List {
    static constexpr int size = sizeof...(T);
};

template <class... T> struct Normal {
    using type = List<__builtin_dedup_pack<T...>...>;
};
static_assert(same<Normal<int, char, int, const int, char &, char>::type,
                   List<int, char, const int, char &>>);
static_assert(same<Normal<>::type, List<>>);

/* V8's DedupAndFinalize: in a partial specialization */
template <class T> struct Finalize;
template <class... Ts> struct Finalize<List<Ts...>> {
    static constexpr bool has_char = (same<char, Ts> || ...);
    template <bool, class A, class B> struct Pick {
        using type = B;
    };
    template <class A, class B> struct Pick<true, A, B> {
        using type = A;
    };
    using type =
        typename Pick<has_char, List<__builtin_dedup_pack<char, Ts...>...>,
                      List<__builtin_dedup_pack<Ts...>...>>::type;
};
static_assert(
    same<Finalize<List<int, char, int>>::type, List<char, int>>);
static_assert(
    same<Finalize<List<int, long, int>>::type, List<int, long>>);

/* a member alias template, as Union<...>::Without */
template <class... T> struct Union {
    static_assert(sizeof...(T) ==
                  List<__builtin_dedup_pack<T...>...>::size);
    template <class V> using With = Union<__builtin_dedup_pack<V, T...>...>;
};
static_assert(same<Union<int, char>::With<char>, Union<char, int>>);

template <class... T>
using Twice = List<__builtin_dedup_pack<T..., T...>...>;
static_assert(same<Twice<int, char, int>, List<int, char>>);

template <class First, class... Rest> struct HeadAndRest {
};
template <class... T> struct Split {
    using type = HeadAndRest<__builtin_dedup_pack<T...>...>;
};
static_assert(same<Split<int, int, long>::type, HeadAndRest<int, long>>);

struct X {
    int x = 1;
};
struct Y {
    int y = 2;
};
template <class... T> struct Mixed : __builtin_dedup_pack<T...>... {
};

template <class... T> int count()
{
    return List<__builtin_dedup_pack<T...>...>::size;
}

int main()
{
    Mixed<X, Y, X> m;
    printf("%d %d %d\n", m.x, m.y, static_cast<int>(sizeof m));
    printf("%d\n", count<int, long, int, long, char>());
}
