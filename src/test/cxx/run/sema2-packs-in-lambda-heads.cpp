/* cxx-run-flags: -fsema2 */
/* [temp.variadic]/5: a lambda-expression in the pattern of an expansion may
   name the packs in its template-head, its constraints and its default
   arguments; [namespace.udecl]/14: call operators of one signature, each
   constrained for its own element, all stay; [dcl.type.class.deduct]/1: a
   variable template's class deduced for each specialization; a function
   declared after a function template's explicit specialization of the same
   parameters */
extern "C" int printf(const char *, ...);

template <class A, class B>
concept same = __is_same(A, B);

template <class... T> struct Overloaded : T... {
    using T::operator()...;
};
template <class... T> Overloaded(T...) -> Overloaded<T...>;

template <class... T> constexpr auto sizes()
{
    return Overloaded{
        [](same<T> auto v) { return static_cast<int>(sizeof(T) * 100 + v); }...};
}

template <class... T> int defaults(T... t)
{
    return ([]<class U = T>(U u) { return static_cast<int>(sizeof(u)); }(t) +
            ...);
}

template <int... V> int values()
{
    return ([]<int W = V>() { return W; }() + ...);
}

template <class... T, T... v> int typed(T...)
{
    return (static_cast<int>(v) + ... + 0);
}

template <class T> struct Tuple {
    T first;
};
template <int... V> constexpr Tuple made{[](int x) { return x + (V + ...); }};
template <class T> Tuple listed = {T(3)};
template <> Tuple listed<char> = {4LL};

template <class> void f()
{
    printf("template\n");
}
template <> void f<int>()
{
    printf("specialized\n");
}
template void f<char>();
void f()
{
    printf("function\n");
}

template <class T> struct Sized {
    template <class U>
    int which(U) requires(sizeof(U) == sizeof(T))
    {
        return static_cast<int>(sizeof(T));
    }
};
struct Both : Sized<char>, Sized<double> {
    using Sized<char>::which;
    using Sized<double>::which;
};

struct Pair {
    int a, b;
};
template <class T> struct Holder {
    Pair pairs[2];
    int rest[3];
    constexpr Holder(T v) : pairs({v, 1}, {v, 2}), rest(v, v) {}
};

int main()
{
    printf("%d %d\n", sizes<int, char>()(7), sizes<int, char>()('\2'));
    printf("%d\n", defaults(1, 'a', 2.0));
    printf("%d\n", values<1, 2, 3>());
    printf("%d\n", made<1, 2, 3>.first(10));
    printf("%d %d %d\n", static_cast<int>(sizeof(listed<short>)),
           static_cast<int>(sizeof(listed<char>)), listed<short>.first);
    f<int>();
    f<char>();
    f();
    Both both;
    printf("%d %d\n", both.which('a'), both.which(1.0));
    Holder<int> held(5);
    printf("%d %d %d %d\n", held.pairs[1].a, held.pairs[1].b, held.rest[1],
           held.rest[2]);
    int(&&array)[2] = static_cast<int[2]>(8);
    printf("%d %d\n", array[0], array[1]);
}
