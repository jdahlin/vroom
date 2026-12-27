/* [temp.variadic]/5, [temp.alias]/3: what an alias template requires of an
   argument written in the pattern of an expansion is required of each
   element: in a requires-clause (libc++'s common_type of tuples), a
   requires-expression and a template's body.  [temp.deduct]/7: a signature's
   substitution ends at the first element that fails. */
template <class...> struct tuple {
};
template <class A, class B> struct first {
    using type = A;
};
template <class A, class B> using first_t = typename first<A, B>::type;
template <class...> using void_t = void;
template <class T> struct wrap {
    using type = T;
};
struct none {};

template <class, class, template <class> class> struct reference {
    static constexpr int value = 0;
};
template <class... T, class... U, template <class> class Q>
    requires requires { typename tuple<first_t<Q<T>, Q<U>>...>; }
struct reference<tuple<T...>, tuple<U...>, Q> {
    static constexpr int value = 1;
};
static_assert(reference<tuple<int, char>, tuple<long, int>, wrap>::value == 1);
static_assert(reference<tuple<>, tuple<>, wrap>::value == 1);
static_assert(reference<tuple<int>, tuple<>, wrap>::value == 0);

template <class... T>
concept all = requires { typename tuple<void_t<typename T::type>...>; };
static_assert(all<wrap<int>, wrap<long>> && all<>);
static_assert(!all<wrap<int>, none> && !all<none, wrap<int>>);

/* (an expansion around the requires-expression: of its element alone) */
template <class... T>
concept each = (requires { typename void_t<typename T::type>; } && ...);
static_assert(each<wrap<int>, wrap<long>> && !each<wrap<int>, none>);

template <class T> struct never {
    static_assert(sizeof(T) > 100);
    static constexpr bool value = true;
};
struct no {
    static constexpr bool value = false;
};
template <bool, class T = int> struct enable_if {
};
template <class T> struct enable_if<true, T> {
    using type = T;
};
template <bool B> using enable_if_t = typename enable_if<B>::type;
template <class... P> tuple<enable_if_t<P::value>...> *lazy(int);
template <class...> char lazy(...);
static_assert(sizeof(lazy<no, never<int>>(0)) == 1);

template <class... T> int body()
{
    tuple<first_t<wrap<T>, T>...> made;
    (void)made;
    if constexpr (requires { typename tuple<void_t<typename T::type>...>; })
        return 1;
    return 0;
}

int main()
{
    if (body<wrap<int>, wrap<char>>() != 1)
        return 1;
    if (body<wrap<int>, long>() != 0)
        return 2;
    return 0;
}
